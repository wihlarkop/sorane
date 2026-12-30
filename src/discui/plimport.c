#include "mpdc.h"
#include "ui.h"
#include "lang.h"

#include <dirent.h>
#include <disc/m3u.h>
#include <disc/paths.h>
#include <disc/text.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK_DELAY_MS 3000

enum mode { MODE_NEW, MODE_REPLACE, MODE_MERGE };

struct job {
	struct job *next;
	char *path, *name;
	enum mode mode;
	bool open, automatic;
	int status, n, missing;
	bool queue_failed;
	struct m3u_result added;
};

enum { ST_OK, ST_READ, ST_EMPTY, ST_EXISTS, ST_WRITE };

struct failed {
	char *path;
	time_t mtime, db_mtime;
};

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static struct job *queue, *done;
static char *root, *sdfile, *db_path, *pl_dir;
static int busy, auto_busy, auto_done, auto_missing;
static char auto_first[512];
static bool recheck;
static lv_timer_t *timer;
static struct failed *failed;
static int n_failed, cap_failed;

static struct {
	char path[2048], name[512];
	bool open;
} ask;

static void job_free(struct job *j)
{
	free(j->path);
	free(j->name);
	m3u_result_free(&j->added);
	free(j);
}

static void run(struct job *j, struct m3u_index *ix)
{
	struct m3u_result r, have;
	char path[2600];

	if (m3u_import(ix, root, sdfile, j->path, &r) < 0) {
		j->status = ST_READ;
		return;
	}
	j->missing = r.missing;
	snprintf(path, sizeof(path), "%s/%s.m3u", pl_dir, j->name);
	if (!r.n) {
		j->status = ST_EMPTY;
	} else if (j->mode == MODE_MERGE) {
		int rc = m3u_read_entries(path, &have);
		if ((rc < 0 && errno != ENOENT) || have.missing) {
			m3u_result_free(&have);
			j->status = rc < 0 ? ST_READ : ST_WRITE;
		} else {
			j->n = m3u_merge_new(have.uris, have.n, r.uris, r.n, sdfile, &j->added);
			m3u_result_free(&have);
			if (j->n < 0 || j->added.missing) {
				m3u_result_free(&j->added);
				j->n = 0;
				j->status = ST_WRITE;
			} else {
				j->status = !j->n || m3u_write(pl_dir, j->name, j->added.uris, j->n, M3U_APPEND) ? ST_OK : ST_WRITE;
			}
		}
	} else if (m3u_write(pl_dir, j->name, r.uris, r.n, j->mode == MODE_NEW ? M3U_CREATE : M3U_REPLACE)) {
		j->n = r.n;
		j->status = ST_OK;
	} else {
		j->status = j->mode == MODE_NEW && !access(path, F_OK) ? ST_EXISTS : ST_WRITE;
	}
	m3u_result_free(&r);
}

static void *worker(void *arg)
{
	(void)arg;
	for (;;) {
		struct job *batch, **tail;
		struct m3u_index *ix;

		pthread_mutex_lock(&mu);
		while (!queue)
			pthread_cond_wait(&cv, &mu);
		batch = queue;
		queue = NULL;
		pthread_mutex_unlock(&mu);
		ix = m3u_index_load(db_path);
		for (struct job *j = batch; j; j = j->next) {
			if (ix)
				run(j, ix);
			else
				j->status = ST_READ;
		}
		m3u_index_free(ix);
		pthread_mutex_lock(&mu);
		for (tail = &done; *tail; tail = &(*tail)->next)
			;
		*tail = batch;
		pthread_mutex_unlock(&mu);
		loop_wake();
	}
	return NULL;
}

static struct job *job_new(const char *path, const char *name, enum mode mode, bool open, bool automatic)
{
	struct job *j = calloc(1, sizeof(*j));

	if (!j)
		return NULL;
	j->path = strdup(path);
	j->name = strdup(name);
	if (!j->path || !j->name) {
		job_free(j);
		return NULL;
	}
	j->mode = mode;
	j->open = open;
	j->automatic = automatic;
	return j;
}

static void submit(struct job *list)
{
	struct job **tail;

	if (!list)
		return;
	for (struct job *j = list; j; j = j->next) {
		busy++;
		auto_busy += j->automatic;
	}
	pthread_mutex_lock(&mu);
	for (tail = &queue; *tail; tail = &(*tail)->next)
		;
	*tail = list;
	pthread_cond_signal(&cv);
	pthread_mutex_unlock(&mu);
}

static void enqueue(const char *path, const char *name, enum mode mode, bool open)
{
	submit(job_new(path, name, mode, open, false));
}

static const char *songs(int n)
{
	return tr(n == 1 ? "song" : "songs");
}

static void manual_result(struct job *j)
{
	char msg[700], miss[48] = "";

	if (j->missing)
		snprintf(miss, sizeof(miss), tr(", %d not found"), j->missing);
	switch (j->status) {
	case ST_OK:
		if (j->mode == MODE_MERGE && !j->n)
			snprintf(msg, sizeof(msg), tr("No new songs for \"%s\"%s"), j->name, j->missing ? miss : "");
		else if (j->mode == MODE_MERGE)
			snprintf(msg, sizeof(msg), tr("Added %d %s to \"%s\"%s"), j->n, songs(j->n), j->name, miss);
		else
			snprintf(msg, sizeof(msg), tr("Imported \"%s\" (%d %s%s)"), j->name, j->n, songs(j->n), miss);
		break;
	case ST_EMPTY:
		snprintf(msg, sizeof(msg), "No songs of this playlist are on the card");
		break;
	case ST_EXISTS:
		snprintf(msg, sizeof(msg), tr("\"%s\" already exists"), j->name);
		break;
	case ST_READ:
		snprintf(msg, sizeof(msg), "Could not read the playlist");
		break;
	default:
		snprintf(msg, sizeof(msg), "Could not save the playlist");
		break;
	}
	if (j->queue_failed)
		snprintf(msg + strlen(msg), sizeof(msg) - strlen(msg), "%s", tr(", queue not updated"));
	ui_toast(msg);
}

static time_t mtime_of(const char *path)
{
	struct stat st;

	return stat(path, &st) ? 0 : st.st_mtime;
}

static void remember_failed(const char *path)
{
	time_t mt = mtime_of(path), dbt = mtime_of(db_path);
	char *dup;

	for (int i = 0; i < n_failed; i++)
		if (!strcmp(failed[i].path, path)) {
			failed[i].mtime = mt;
			failed[i].db_mtime = dbt;
			return;
		}
	if (n_failed == cap_failed) {
		int cap = cap_failed ? cap_failed * 2 : 64;
		struct failed *nf = realloc(failed, (size_t)cap * sizeof(*nf));
		if (!nf)
			return;
		failed = nf;
		cap_failed = cap;
	}
	dup = strdup(path);
	if (!dup)
		return;
	failed[n_failed++] = (struct failed){ dup, mt, dbt };
}

static bool failed_before(const char *path)
{
	for (int i = 0; i < n_failed; i++)
		if (!strcmp(failed[i].path, path))
			return failed[i].mtime == mtime_of(path) && failed[i].db_mtime == mtime_of(db_path);
	return false;
}

static void forget_failed(void)
{
	for (int i = 0; i < n_failed; i++)
		free(failed[i].path);
	free(failed);
	failed = NULL;
	n_failed = cap_failed = 0;
}

static bool queue_append(const struct m3u_result *entries)
{
	struct m3u_result uris = { 0 };
	char buf[4200];

	for (int i = 0; i < entries->n; i++) {
		int len = snprintf(buf, sizeof(buf), "%s%s", entries->uris[i][0] == '/' ? "file://" : "", entries->uris[i]);
		if (len < 0 || (size_t)len >= sizeof(buf) || !m3u_result_add(&uris, buf)) {
			m3u_result_free(&uris);
			return false;
		}
	}
	bool ok = mpdc_append_uris(uris.uris, uris.n) == uris.n;

	m3u_result_free(&uris);
	return ok;
}

static void finish(struct job *j)
{
	if (j->status != ST_OK || !j->n)
		return;
	if (!strcmp(j->name, app_loaded_playlist())) {
		if (j->mode == MODE_MERGE)
			j->queue_failed = !queue_append(&j->added);
		else
			mpdc_set_origin("");
	}
	app_notify(EV_PLAYLISTS);
	if (j->open)
		nav_push(&scr_playlist, j->name);
}

void plimport_poll(void)
{
	struct job *list, *next;
	char msg[700];
	int o;

	pthread_mutex_lock(&mu);
	list = done;
	done = NULL;
	pthread_mutex_unlock(&mu);
	for (struct job *j = list; j; j = next) {
		next = j->next;
		busy--;
		auto_busy -= j->automatic;
		finish(j);
		if (!j->automatic) {
			manual_result(j);
		} else if (j->status == ST_OK) {
			if (!auto_done++)
				snprintf(auto_first, sizeof(auto_first), "%s", j->name);
			auto_missing += j->missing;
		} else if (j->status == ST_EMPTY || j->status == ST_READ) {
			remember_failed(j->path);
		}
		job_free(j);
	}
	if (auto_done && !auto_busy) {
		o = auto_done == 1 ? snprintf(msg, sizeof(msg), tr("Imported playlist \"%s\" from the card"), auto_first)
				   : snprintf(msg, sizeof(msg), tr("Imported %d playlists from the card"), auto_done);
		if (auto_missing && o > 0 && (size_t)o < sizeof(msg))
			snprintf(msg + o, sizeof(msg) - o, tr(" (%d %s not found)"), auto_missing, songs(auto_missing));
		ui_toast(msg);
		auto_done = auto_missing = 0;
	}
	if (list && !busy && recheck) {
		recheck = false;
		lv_timer_reset(timer);
		lv_timer_resume(timer);
	}
}

static bool find_dir(const char *parent, const char *name, char *out, size_t len)
{
	DIR *d = opendir(parent);
	struct dirent *e;
	bool found = false;

	while (d && !found && (e = readdir(d))) {
		struct stat st;
		if (strcasecmp(e->d_name, name))
			continue;
		snprintf(out, len, "%s/%s", parent, e->d_name);
		found = !stat(out, &st) && S_ISDIR(st.st_mode);
	}
	if (d)
		closedir(d);
	return found;
}

struct cand {
	char *file, name[512];
	bool m3u8;
};

static int cmp_cand(const void *a, const void *b)
{
	const struct cand *x = a, *y = b;
	int r = strcmp(x->name, y->name);

	return r ? r : (int)y->m3u8 - (int)x->m3u8;
}

static bool has(char **names, int n, const char *name)
{
	for (int i = 0; i < n; i++)
		if (!strcmp(names[i], name))
			return true;
	return false;
}

static void auto_check(lv_timer_t *t)
{
	char dir[2100], path[2400], **names = NULL;
	struct job *list = NULL, **tail = &list;
	struct cand *c = NULL;
	struct dirent *e;
	int n = 0, n_names;
	DIR *d;

	(void)t;
	lv_timer_pause(timer);
	if (app.safe_mode || !app.mpd.connected || app.mpd.updating)
		return;
	if (busy) {
		recheck = true;
		return;
	}
	if (!find_dir(root, "Playlists", dir, sizeof(dir)) || !(d = opendir(dir)))
		return;
	while ((e = readdir(d))) {
		struct stat st;
		if (e->d_name[0] == '.' || !m3u_is_playlist(e->d_name))
			continue;
		snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
		if (stat(path, &st) || !S_ISREG(st.st_mode))
			continue;
		struct cand *nc = realloc(c, (size_t)(n + 1) * sizeof(*c));
		char *dup = nc ? strdup(path) : NULL;
		if (!dup) {
			if (nc)
				c = nc;
			break;
		}
		c = nc;
		c[n].file = dup;
		m3u_name(c[n].name, sizeof(c[n].name), e->d_name);
		c[n++].m3u8 = has_suffix_ci(e->d_name, ".m3u8");
	}
	closedir(d);
	if (n > 1)
		qsort(c, n, sizeof(*c), cmp_cand);
	if (n && (n_names = mpdc_playlists(&names)) >= 0) {
		for (int i = 0; i < n; i++)
			if ((!i || strcmp(c[i].name, c[i - 1].name)) && c[i].name[0] && !strpbrk(c[i].name, "\r\n") &&
			    !has(names, n_names, c[i].name) && !failed_before(c[i].file)) {
				struct job *j = job_new(c[i].file, c[i].name, MODE_NEW, false, true);
				if (j)
					tail = &(*tail = j)->next;
			}
		for (int i = 0; i < n_names; i++)
			free(names[i]);
		free(names);
	}
	submit(list);
	for (int i = 0; i < n; i++)
		free(c[i].file);
	free(c);
}

static void on_event(uint32_t evs, void *ctx)
{
	(void)ctx;
	if (evs & EV_MOUNT)
		forget_failed();
	lv_timer_reset(timer);
	lv_timer_resume(timer);
}

static void exists_picked(int idx, void *ctx)
{
	(void)ctx;
	if (idx == 1)
		enqueue(ask.path, ask.name, MODE_MERGE, ask.open);
	else if (idx == 2)
		enqueue(ask.path, ask.name, MODE_REPLACE, ask.open);
}

static void start(bool open)
{
	char msg[600], **names;
	bool exists;
	int n;

	ask.open = open;
	if (!ask.name[0] || strpbrk(ask.name, "\r\n")) {
		ui_toast("Invalid name");
		return;
	}
	if ((n = mpdc_playlists(&names)) < 0) {
		ui_toast("Music service not running");
		return;
	}
	exists = has(names, n, ask.name);
	for (int i = 0; i < n; i++)
		free(names[i]);
	free(names);
	if (!exists) {
		enqueue(ask.path, ask.name, MODE_NEW, open);
		return;
	}
	snprintf(msg, sizeof(msg), tr("\"%s\" already exists"), ask.name);
	ui_confirm_more(msg, "Merge", "Replace", exists_picked, NULL);
}

static void set_ask(const char *path)
{
	snprintf(ask.path, sizeof(ask.path), "%s", path);
	m3u_name(ask.name, sizeof(ask.name), path);
}

void plimport_file(const char *path, bool open)
{
	set_ask(path);
	start(open);
}

static void import_picked(int idx, void *ctx)
{
	(void)ctx;
	if (idx == 1 || idx == 2)
		start(idx == 2);
}

void plimport_ask(const char *path)
{
	char msg[600];

	set_ask(path);
	snprintf(msg, sizeof(msg), tr("Import playlist \"%s\"?"), ask.name);
	ui_confirm_more(msg, "Import", "Import and open", import_picked, NULL);
}

int plimport_busy(void)
{
	return busy;
}

void plimport_init(void)
{
	pthread_t th;

	root = strdup(disc_music_root());
	sdfile = strdup(disc_run_path("sdfile"));
	db_path = strdup(disc_data_path("mpd/database"));
	pl_dir = strdup(disc_data_path("mpd/playlists"));
	timer = lv_timer_create(auto_check, CHECK_DELAY_MS, NULL);
	lv_timer_pause(timer);
	app_listen(lv_layer_top(), EV_DB | EV_UPDATE | EV_MOUNT, on_event, NULL);
	if (!pthread_create(&th, NULL, worker, NULL))
		pthread_detach(th);
}
