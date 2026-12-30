#include "mpdc.h"
#include "ui.h"
#include "lyrics_online.h"

#include <disc/charset.h>
#include <disc/conn.h>
#include <disc/lyrics.h>
#include <disc/paths.h>
#include <disc/settings.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define CACHE 4
#define SHUTDOWN_WAIT_MS 250

struct job {
	char *uri, *path, *resolved_path, *title, *artist, *albumartist, *album, *track, *root;
	int id, force, prior, cue_track;
	unsigned duration_ms, start_ms, end_ms, resolved_duration_ms;
	unsigned serial;
	int64_t t0;
	bool flush, online, image;
};

struct res {
	char *uri;
	unsigned ms;
	bool ok;
	struct lyr_found f;
	unsigned age;
	unsigned serial;
};

static pthread_t local_thread, online_thread;
static pthread_mutex_t local_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t local_cv = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t online_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t online_cv = PTHREAD_COND_INITIALIZER;
static pthread_cond_t online_done_cv;
static bool online_done_cv_init;

static struct job *local_job, *done_local_job, *online_job;
static struct res *done_local_res, *done_online_res;
static unsigned done_local_oom, done_online_oom;
static char *mpd_sock;
static bool flush_pending;
static bool stopping, local_started, online_started, online_exited, online_ready;

static struct res cache[CACHE];
static unsigned age;
static const struct res *current;
static char current_uri[1024];
static bool pending;
static unsigned serial;

static void job_free(struct job *j)
{
	if (!j)
		return;
	free(j->uri);
	free(j->path);
	free(j->resolved_path);
	free(j->title);
	free(j->artist);
	free(j->albumartist);
	free(j->album);
	free(j->track);
	free(j->root);
	free(j);
}

static void res_clear(struct res *r)
{
	if (r->ok)
		lyrics_found_free(&r->f);
	free(r->uri);
	memset(r, 0, sizeof(*r));
}

static void res_free(struct res *r)
{
	if (!r)
		return;
	res_clear(r);
	free(r);
}

static bool cue_track_of(const char *uri, char **parent, int *n)
{
	const char *slash = strrchr(uri, '/');
	char *end;

	if (!slash || strncmp(slash + 1, "track", 5) || strlen(slash + 6) != 4)
		return false;
	*n = (int)strtol(slash + 6, &end, 10);
	if (*end || *n <= 0)
		return false;
	*parent = strndup(uri, slash - uri);
	return *parent != NULL;
}

static bool parse_range(const char *v, unsigned *start, unsigned *end)
{
	char *e;
	double a = strtod(v, &e), b = 0;

	if (*e != '-')
		return false;
	if (e[1])
		b = strtod(e + 1, NULL);
	*start = (unsigned)(a * 1000 + 0.5);
	*end = b > 0 ? (unsigned)(b * 1000 + 0.5) : 0;
	return true;
}

static struct mpd_connection *conn(struct mpd_connection **c)
{
	if (*c && mpd_connection_get_error(*c) != MPD_ERROR_SUCCESS && !mpd_connection_clear_error(*c)) {
		mpd_connection_free(*c);
		*c = NULL;
	}
	if (!*c) {
		*c = mpd_connection_new(mpd_sock, 0, 5000);
		if (*c && mpd_connection_get_error(*c) != MPD_ERROR_SUCCESS) {
			mpd_connection_free(*c);
			*c = NULL;
		}
	}
	return *c;
}

static void song_range(struct mpd_connection **cp, int id, unsigned *start, unsigned *end)
{
	struct mpd_connection *c = conn(cp);
	struct mpd_pair *p;
	char ids[16];

	if (!c || id < 0)
		return;
	snprintf(ids, sizeof(ids), "%d", id);
	if (!mpd_send_command(c, "playlistid", ids, NULL))
		return;
	while ((p = mpd_recv_pair(c))) {
		if (!strcmp(p->name, "Range"))
			parse_range(p->value, start, end);
		mpd_return_pair(c, p);
	}
	mpd_response_finish(c);
}

static char *sheet_entry(struct mpd_connection **cp, const char *sheet, int n, unsigned *start, unsigned *end)
{
	struct mpd_connection *c = conn(cp);
	struct mpd_pair *p;
	char *file = NULL;
	int idx = 0;

	if (!c || !mpd_send_command(c, "listplaylistinfo", sheet, NULL))
		return NULL;
	while ((p = mpd_recv_pair(c))) {
		if (!strcmp(p->name, "file"))
			idx++;
		else if (idx == n && !strcmp(p->name, "Range"))
			parse_range(p->value, start, end);
		if (idx == n && !strcmp(p->name, "file") && !file)
			file = strdup(p->value);
		mpd_return_pair(c, p);
	}
	mpd_response_finish(c);
	return file;
}

static void run_local(struct job *j, struct lyr_ctx *cx, struct mpd_connection **c, struct res *r)
{
	struct lyr_query q = { .title = j->title, .artist = j->artist, .albumartist = j->albumartist, .album = j->album,
			       .track = j->track, .root = j->root, .force = j->force, .prior = j->prior, .prefer_file = true };
	char *parent = NULL, buf[2048];
	struct stat st;
	int n;

	q.path = j->path;
	if (j->path && cue_track_of(j->uri, &parent, &n)) {
		snprintf(buf, sizeof(buf), "%s/%s", j->root, parent);
		q.image = true;
		q.cue_track = n;
		if (!stat(buf, &st) && S_ISREG(st.st_mode)) {
			char *f = sheet_entry(c, parent, n, &q.start_ms, &q.end_ms);
			if (f) {
				snprintf(buf, sizeof(buf), "%s/%s", j->root, f);
				free(f);
			}
		} else {
			song_range(c, j->id, &q.start_ms, &q.end_ms);
			if (strlen(buf) > 4 && !strcmp(buf + strlen(buf) - 4, ".cue"))
				buf[strlen(buf) - 4] = 0;
		}
		j->resolved_path = strdup(buf);
		q.path = j->resolved_path;
	}
	q.duration_ms = q.image ? (q.end_ms > q.start_ms ? q.end_ms - q.start_ms : 0) : j->duration_ms;
	j->image = q.image;
	j->cue_track = q.cue_track;
	j->start_ms = q.start_ms;
	j->end_ms = q.end_ms;
	j->resolved_duration_ms = q.duration_ms;
	memset(r, 0, sizeof(*r));
	r->uri = strdup(j->uri);
	r->serial = j->serial;
	r->ok = q.path && lyrics_find(cx, &q, &r->f);
	r->ms = (unsigned)(mono_ms() - j->t0);
	if (r->ok)
		fprintf(stderr, "discui: lyrics %s %s %s %d lines %lld ms: %s\n", r->f.src, r->f.cs,
			r->f.l.synced ? "synced" : "", r->f.l.n, (long long)(mono_ms() - j->t0), j->uri);
	free(parent);
}

static void run_online(struct job *j, struct res *r)
{
	struct lyr_query q = { .path = j->resolved_path ? j->resolved_path : j->path, .title = j->title,
			       .artist = j->artist, .albumartist = j->albumartist, .album = j->album,
			       .track = j->track, .root = j->root, .force = j->force, .prior = j->prior,
			       .cue_track = j->cue_track, .start_ms = j->start_ms, .end_ms = j->end_ms,
			       .duration_ms = j->resolved_duration_ms, .image = j->image, .prefer_file = true };

	memset(r, 0, sizeof(*r));
	r->uri = strdup(j->uri);
	r->serial = j->serial;
	r->ok = lyrics_online(&q, &r->f, j->serial);
	r->ms = (unsigned)(mono_ms() - j->t0);
	fprintf(stderr, "discui: lyrics %s%s%s %s %d lines %lld ms: %s\n", r->ok ? r->f.src : "none",
		r->ok ? " " : "", r->ok ? r->f.cs : "", r->ok && r->f.l.synced ? "synced" : "", r->ok ? r->f.l.n : 0,
		(long long)(mono_ms() - j->t0), j->uri);
}

static void *local_worker(void *arg)
{
	struct lyr_ctx *cx = lyr_ctx_new();
	struct mpd_connection *c = NULL;

	(void)arg;
	for (;;) {
		struct job *j;
		struct res *r;

		pthread_mutex_lock(&local_mu);
		while (!local_job && !stopping)
			pthread_cond_wait(&local_cv, &local_mu);
		if (stopping) {
			pthread_mutex_unlock(&local_mu);
			break;
		}
		j = local_job;
		local_job = NULL;
		pthread_mutex_unlock(&local_mu);
		r = calloc(1, sizeof(*r));
		if (!r) {
			unsigned s = j->serial;
			job_free(j);
			pthread_mutex_lock(&local_mu);
			done_local_oom = s;
			pthread_mutex_unlock(&local_mu);
			loop_wake();
			continue;
		}
		if (j->flush)
			lyr_ctx_flush(cx);
		run_local(j, cx, &c, r);
		if (!r->uri) {
			unsigned s = j->serial;
			res_free(r);
			job_free(j);
			pthread_mutex_lock(&local_mu);
			done_local_oom = s;
			pthread_mutex_unlock(&local_mu);
			loop_wake();
			continue;
		}
		if (r->ok) {
			job_free(j);
			j = NULL;
		}
		pthread_mutex_lock(&local_mu);
		res_free(done_local_res);
		job_free(done_local_job);
		done_local_res = r;
		done_local_job = j;
		pthread_mutex_unlock(&local_mu);
		loop_wake();
	}
	if (c)
		mpd_connection_free(c);
	lyr_ctx_free(cx);
	return NULL;
}

static void *online_worker(void *arg)
{
	(void)arg;
	for (;;) {
		struct job *j;
		struct res *r;

		pthread_mutex_lock(&online_mu);
		while (!online_job && !stopping)
			pthread_cond_wait(&online_cv, &online_mu);
		if (stopping) {
			online_exited = true;
			pthread_cond_broadcast(&online_done_cv);
			pthread_mutex_unlock(&online_mu);
			break;
		}
		j = online_job;
		online_job = NULL;
		pthread_mutex_unlock(&online_mu);
		r = calloc(1, sizeof(*r));
		if (!r) {
			unsigned s = j->serial;
			job_free(j);
			pthread_mutex_lock(&online_mu);
			done_online_oom = s;
			pthread_mutex_unlock(&online_mu);
			loop_wake();
			continue;
		}
		run_online(j, r);
		job_free(j);
		if (!r->uri) {
			unsigned s = r->serial;
			res_free(r);
			pthread_mutex_lock(&online_mu);
			done_online_oom = s;
			pthread_mutex_unlock(&online_mu);
			loop_wake();
			continue;
		}
		pthread_mutex_lock(&online_mu);
		res_free(done_online_res);
		done_online_res = r;
		pthread_mutex_unlock(&online_mu);
		loop_wake();
	}
	return NULL;
}

static void set_current(const struct res *r)
{
	current = r && r->ok ? r : NULL;
	pending = false;
	app_notify(EV_LYRICS);
}

static void cache_insert(struct res *r)
{
	struct res *victim = NULL;

	for (int i = 0; i < CACHE; i++) {
		if (&cache[i] == current)
			continue;
		if (!victim || cache[i].age < victim->age)
			victim = &cache[i];
	}
	res_clear(victim);
	*victim = *r;
	victim->age = ++age;
	free(r);
	if (victim->serial == serial && !strcmp(victim->uri, current_uri))
		set_current(victim);
}

void lyrics_poll(void)
{
	struct res *lr, *or;
	struct job *lj;
	unsigned loom, ooom;

	pthread_mutex_lock(&local_mu);
	lr = done_local_res;
	done_local_res = NULL;
	lj = done_local_job;
	done_local_job = NULL;
	loom = done_local_oom;
	done_local_oom = 0;
	pthread_mutex_unlock(&local_mu);

	if (loom == serial && !lr)
		set_current(NULL);

	if (lr) {
		if (lr->serial != serial) {
			res_free(lr);
			job_free(lj);
		} else if (lr->ok) {
			job_free(lj);
			cache_insert(lr);
		} else if (lj && lj->online && online_ready && app.sys.wifi_connected &&
			   lj->artist[0] && lj->title[0]) {
			res_free(lr);
			pthread_mutex_lock(&online_mu);
			job_free(online_job);
			online_job = lj;
			pthread_cond_signal(&online_cv);
			pthread_mutex_unlock(&online_mu);
		} else {
			bool skipped_offline = lj && lj->online && !app.sys.wifi_connected && lj->artist[0] && lj->title[0];
			if (lj)
				fprintf(stderr, "discui: lyrics none %lld ms: %s\n",
					(long long)(mono_ms() - lj->t0), lj->uri);
			job_free(lj);
			if (skipped_offline) {
				res_free(lr);
				set_current(NULL);
			} else {
				cache_insert(lr);
			}
		}
	}

	pthread_mutex_lock(&online_mu);
	or = done_online_res;
	done_online_res = NULL;
	ooom = done_online_oom;
	done_online_oom = 0;
	pthread_mutex_unlock(&online_mu);

	if (ooom == serial && !or)
		set_current(NULL);

	if (or) {
		if (or->serial != serial)
			res_free(or);
		else
			cache_insert(or);
	}
}

static bool post_local(const struct song *s, bool flush)
{
	struct job *j = calloc(1, sizeof(*j));
	char hint[800], *path = mpdc_path_for_uri(s->uri);
	const char *cs = set_get("lyrics.charset");

	if (!j) {
		free(path);
		return false;
	}
	snprintf(hint, sizeof(hint), "%s %s %s", s->title, s->artist, s->album);
	j->uri = strdup(s->uri);
	j->path = path;
	j->title = strdup(s->title);
	j->artist = strdup(s->artist);
	j->albumartist = strdup(s->albumartist);
	j->album = strdup(s->album);
	j->track = strdup(s->track);
	j->root = strdup(disc_music_root());
	if (!j->uri || !j->title || !j->artist || !j->albumartist || !j->album || !j->track || !j->root) {
		job_free(j);
		return false;
	}
	j->id = s->id;
	j->duration_ms = s->duration_ms;
	j->force = cs && strcmp(cs, "auto") ? cs_by_name(cs) : CS_NONE;
	j->prior = cs_prior(hint);
	j->flush = flush;
	j->online = set_get_bool("lyrics.online");
	j->serial = serial;
	j->t0 = mono_ms();
	pthread_mutex_lock(&local_mu);
	if (local_job)
		j->flush |= local_job->flush;
	job_free(local_job);
	local_job = j;
	pthread_cond_signal(&local_cv);
	pthread_mutex_unlock(&local_mu);
	return true;
}

static void cancel_online(unsigned allow)
{
	lyrics_online_allow(allow);
	pthread_mutex_lock(&online_mu);
	job_free(online_job);
	online_job = NULL;
	pthread_mutex_unlock(&online_mu);
}

void lyrics_request(const struct song *s)
{
	bool flush = flush_pending;

	if (!s->uri[0] || app.safe_mode || (strstr(s->uri, "://") && strncmp(s->uri, "file://", 7))) {
		serial++;
		cancel_online(0);
		current_uri[0] = 0;
		if (current || pending)
			set_current(NULL);
		return;
	}
	if (!flush && !strcmp(s->uri, current_uri) && (current || pending))
		return;
	serial++;
	cancel_online(serial);
	snprintf(current_uri, sizeof(current_uri), "%s", s->uri);
	flush_pending = false;
	for (int i = 0; i < CACHE && !flush; i++)
		if (cache[i].uri && !strcmp(cache[i].uri, s->uri)) {
			cache[i].age = ++age;
			set_current(&cache[i]);
			return;
		}
	current = NULL;
	if (!post_local(s, flush)) {
		pending = false;
		app_notify(EV_LYRICS);
		return;
	}
	pending = true;
	app_notify(EV_LYRICS);
}

void lyrics_invalidate(void)
{
	serial++;
	cancel_online(0);
	lyrics_online_clear_misses();
	current = NULL;
	for (int i = 0; i < CACHE; i++)
		res_clear(&cache[i]);
	flush_pending = true;
	current_uri[0] = 0;
	pending = false;
	app_notify(EV_LYRICS);
	lyrics_request(&app.mpd.cur);
}

void lyrics_wifi_changed(bool connected)
{
	if (!connected) {
		cancel_online(0);
		if (pending) {
			bool local_busy;
			pthread_mutex_lock(&local_mu);
			local_busy = local_job != NULL || done_local_res != NULL;
			pthread_mutex_unlock(&local_mu);
			if (!local_busy) {
				serial++;
				set_current(NULL);
			}
		}
		return;
	}
	if (!current && !pending && app.mpd.cur.uri[0] && set_get_bool("lyrics.online"))
		lyrics_request(&app.mpd.cur);
}

const struct lyr_found *lyrics_current(void)
{
	return current ? &current->f : NULL;
}

bool lyrics_pending(void)
{
	return pending;
}

int lyrics_lookup_ms(void)
{
	return current ? (int)current->ms : -1;
}

static void lyrics_shutdown(void)
{
	struct timespec ts;
	bool joined_online = true;

	lyrics_online_allow(0);
	pthread_mutex_lock(&local_mu);
	stopping = true;
	pthread_cond_signal(&local_cv);
	pthread_mutex_unlock(&local_mu);
	pthread_mutex_lock(&online_mu);
	pthread_cond_signal(&online_cv);
	pthread_mutex_unlock(&online_mu);
	if (local_started)
		pthread_join(local_thread, NULL);
	if (online_started) {
		clock_gettime(online_done_cv_init ? CLOCK_MONOTONIC : CLOCK_REALTIME, &ts);
		ts.tv_nsec += SHUTDOWN_WAIT_MS * 1000000L;
		if (ts.tv_nsec >= 1000000000L) {
			ts.tv_sec++;
			ts.tv_nsec -= 1000000000L;
		}
		pthread_mutex_lock(&online_mu);
		while (!online_exited) {
			if (pthread_cond_timedwait(&online_done_cv, &online_mu, &ts) == ETIMEDOUT)
				break;
		}
		joined_online = online_exited;
		pthread_mutex_unlock(&online_mu);
		if (joined_online)
			pthread_join(online_thread, NULL);
		else
			pthread_detach(online_thread);
	}
	job_free(local_job);
	local_job = NULL;
	job_free(done_local_job);
	done_local_job = NULL;
	res_free(done_local_res);
	done_local_res = NULL;
	job_free(online_job);
	online_job = NULL;
	free(mpd_sock);
	mpd_sock = NULL;
	if (joined_online) {
		res_free(done_online_res);
		done_online_res = NULL;
		if (online_ready)
			lyrics_online_cleanup();
	}
}

void lyrics_init(void)
{
	pthread_condattr_t ca;

	mpd_sock = strdup(MPD_SOCK);
	online_ready = lyrics_online_init();
	if (!pthread_condattr_init(&ca)) {
		pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
		online_done_cv_init = pthread_cond_init(&online_done_cv, &ca) == 0;
		pthread_condattr_destroy(&ca);
	}
	if (!online_done_cv_init)
		pthread_cond_init(&online_done_cv, NULL);
	if (atexit(lyrics_shutdown)) {
		if (online_ready)
			lyrics_online_cleanup();
		online_ready = false;
		return;
	}
	local_started = pthread_create(&local_thread, NULL, local_worker, NULL) == 0;
	online_started = pthread_create(&online_thread, NULL, online_worker, NULL) == 0;
}
