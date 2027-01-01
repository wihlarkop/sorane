#include "cardio.h"
#include "dtsguard.h"
#include "mpdc.h"
#include "ui.h"
#include "lang.h"
#include "radio.h"

#include <disc/conn.h>
#include <disc/m3u.h>
#include <disc/mpddb.h>
#include <disc/paths.h>
#include <disc/strpool.h>
#include <disc/text.h>
#include <errno.h>
#include <poll.h>
#include <sorane/types.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define TIMEOUT_MS 3000
#define LOAD_TIMEOUT_MS 30000
#define LOAD_QUICK_MS 300
#define STALL_MS 2000
#define CONNECT_MS 200
#define BATCH 500
#define PAGE 1000
#define IDLE_MASK (MPD_IDLE_PLAYER | MPD_IDLE_MIXER | MPD_IDLE_OPTIONS | MPD_IDLE_QUEUE | MPD_IDLE_STORED_PLAYLIST | MPD_IDLE_DATABASE | MPD_IDLE_UPDATE)

static struct mpd_connection *cmd, *idle;
static lv_timer_t *retry;
static unsigned expected_queue_version;
static int next_pos = -1;
static char origin[1100];
static char radio_url[RADIO_URL_SIZE];
static enum sor_status last_status;
static int64_t stalled_until;

static struct {
	struct mpd_connection *c;
	lv_timer_t *timer, *dots;
	lv_obj_t *spin;
	const struct screen_ops *from;
	char name[512], order[16];
	int pos;
	bool show_np;
} load;

static char *xstrdup(const char *s)
{
	return strdup(s ? s : "");
}

static char *item_str(struct items *it, const char *s)
{
	return it->pool ? strpool_add(it->pool, s) : xstrdup(s);
}

static char *item_shared(struct items *it, const char *s)
{
	return it->pool ? strpool_intern(it->pool, s) : xstrdup(s);
}

static void item_free(const struct items *it, struct item *x)
{
	if (it->pool)
		return;
	free(x->uri);
	free(x->title);
	free(x->artist);
	free(x->album);
	free(x->albumartist);
}

static bool items_pooled(struct items *it)
{
	memset(it, 0, sizeof(*it));
	it->pool = strpool_new();
	return it->pool != NULL;
}

void items_free(struct items *it)
{
	for (int i = 0; i < it->n; i++)
		item_free(it, &it->v[i]);
	free(it->v);
	strpool_free(it->pool);
	memset(it, 0, sizeof(*it));
}

static struct item *items_grow(struct items *it)
{
	if (it->n == it->cap) {
		int ncap = it->cap ? it->cap * 2 : 64;
		struct item *nv = realloc(it->v, (size_t)ncap * sizeof(*nv));
		if (!nv)
			return NULL;
		it->v = nv;
		it->cap = ncap;
	}
	return &it->v[it->n++];
}

static bool items_add(struct items *it, const struct mpd_song *s)
{
	struct item *x = items_grow(it);
	const char *t;

	if (!x)
		return false;
	memset(x, 0, sizeof(*x));
	x->uri = item_str(it, mpd_song_get_uri(s));
	t = mpd_song_get_tag(s, MPD_TAG_TITLE, 0);
	if (t) {
		x->title = item_str(it, t);
		if (!x->title) {
			item_free(it, x);
			it->n--;
			return false;
		}
	}
	x->artist = item_shared(it, mpd_song_get_tag(s, MPD_TAG_ARTIST, 0));
	x->album = item_shared(it, mpd_song_get_tag(s, MPD_TAG_ALBUM, 0));
	x->albumartist = item_shared(it, mpd_song_get_tag(s, MPD_TAG_ALBUM_ARTIST, 0));
	if (!x->uri || !x->artist || !x->album || !x->albumartist) {
		item_free(it, x);
		it->n--;
		return false;
	}
	t = mpd_song_get_tag(s, MPD_TAG_DATE, 0);
	x->year = t ? year_of(t) : 0;
	x->dur_ms = mpd_song_get_duration_ms(s);
	x->id = mpd_song_get_id(s);
	x->added = (long)mpd_song_get_added(s);
	t = mpd_song_get_tag(s, MPD_TAG_DISC, 0);
	x->disc = t ? atoi(t) : 0;
	t = mpd_song_get_tag(s, MPD_TAG_TRACK, 0);
	x->track = t ? atoi(t) : 0;
	return true;
}

static const char *label_of(const struct item *it)
{
	const char *slash = strrchr(it->uri, '/');

	if (it->title && it->title[0])
		return it->title;
	return slash ? slash + 1 : it->uri;
}

const char *song_label(const struct item *it, char *buf, size_t len)
{
	snprintf(buf, len, "%s", label_of(it));
	return buf;
}

static void copy_tag(char *dst, size_t len, const struct mpd_song *s, enum mpd_tag_type t)
{
	const char *v = mpd_song_get_tag(s, t, 0);
	snprintf(dst, len, "%s", v ? v : "");
}

void song_fill(struct song *dst, const struct mpd_song *s)
{
	snprintf(dst->uri, sizeof(dst->uri), "%s", mpd_song_get_uri(s));
	copy_tag(dst->title, sizeof(dst->title), s, MPD_TAG_TITLE);
	copy_tag(dst->name, sizeof(dst->name), s, MPD_TAG_NAME);
	copy_tag(dst->artist, sizeof(dst->artist), s, MPD_TAG_ARTIST);
	copy_tag(dst->album, sizeof(dst->album), s, MPD_TAG_ALBUM);
	copy_tag(dst->albumartist, sizeof(dst->albumartist), s, MPD_TAG_ALBUM_ARTIST);
	copy_tag(dst->date, sizeof(dst->date), s, MPD_TAG_DATE);
	copy_tag(dst->genre, sizeof(dst->genre), s, MPD_TAG_GENRE);
	copy_tag(dst->track, sizeof(dst->track), s, MPD_TAG_TRACK);
	copy_tag(dst->disc, sizeof(dst->disc), s, MPD_TAG_DISC);
	dst->duration_ms = mpd_song_get_duration_ms(s);
	dst->pos = mpd_song_get_pos(s);
	dst->id = mpd_song_get_id(s);
	if (!dst->title[0]) {
		if (!strncmp(dst->uri, "http://", 7) || !strncmp(dst->uri, "https://", 8))
			snprintf(dst->title, sizeof(dst->title), "%s", dst->name);
		else {
			const char *slash = strrchr(dst->uri, '/');
			snprintf(dst->title, sizeof(dst->title), "%.*s", (int)sizeof(dst->title) - 1, slash ? slash + 1 : dst->uri);
		}
	}
}

#define IDLE_PING_MS 20000

static int64_t cmd_used;

struct mpd_connection *mpdc(void)
{
	int64_t now = mono_ms();

	if (!idle || now < stalled_until) {
		last_status = SOR_UNAVAILABLE;
		return NULL;
	}
	if (cmd && mpd_connection_get_error(cmd) == MPD_ERROR_SUCCESS && now - cmd_used > IDLE_PING_MS && !(mpd_send_command(cmd, "ping", NULL) && mpd_response_finish(cmd))) {
		if (mpd_connection_get_error(cmd) == MPD_ERROR_TIMEOUT) {
			stalled_until = mono_ms() + STALL_MS;
			mpd_connection_free(cmd);
			cmd = NULL;
			last_status = SOR_UNAVAILABLE;
			return NULL;
		}
		mpd_connection_free(cmd);
		cmd = NULL;
	}
	cmd_used = now;
	if (cmd && mpd_connection_get_error(cmd) == MPD_ERROR_SUCCESS)
		return cmd;
	if (cmd && mpd_connection_clear_error(cmd))
		return cmd;
	if (cmd)
		mpd_connection_free(cmd);
	cmd = mpd_connection_new(MPD_SOCK, 0, TIMEOUT_MS);
	if (cmd && mpd_connection_get_error(cmd) != MPD_ERROR_SUCCESS) {
		if (mpd_connection_get_error(cmd) == MPD_ERROR_TIMEOUT)
			stalled_until = mono_ms() + STALL_MS;
		mpd_connection_free(cmd);
		cmd = NULL;
	}
	if (cmd)
		mpd_connection_set_keepalive(cmd, true);
	else
		last_status = SOR_UNAVAILABLE;
	return cmd;
}

static enum sor_status status_of(struct mpd_connection *c)
{
	enum mpd_error e = mpd_connection_get_error(c);

	if (e == MPD_ERROR_SERVER)
		return SOR_REJECTED;
	if (e == MPD_ERROR_TIMEOUT)
		stalled_until = mono_ms() + STALL_MS;
	return e == MPD_ERROR_TIMEOUT || e == MPD_ERROR_CLOSED || e == MPD_ERROR_SYSTEM ? SOR_UNKNOWN : SOR_FAILED;
}

bool mpdc_check(const char *what)
{
	if (!cmd)
		return false;
	if (mpd_connection_get_error(cmd) == MPD_ERROR_SUCCESS)
		return true;
	last_status = status_of(cmd);
	fprintf(stderr, "mpd %s: %s\n", what, mpd_connection_get_error_message(cmd));
	snprintf(app.mpd.error, sizeof(app.mpd.error), "%s", mpd_connection_get_error_message(cmd));
	if (!mpd_connection_clear_error(cmd)) {
		mpd_connection_free(cmd);
		cmd = NULL;
	}
	return false;
}

static void toast_failure(const char *doing)
{
	char msg[160];

	if (last_status == SOR_UNKNOWN)
		snprintf(msg, sizeof(msg), "No reply: result unknown");
	else if (last_status == SOR_UNAVAILABLE)
		snprintf(msg, sizeof(msg), idle ? "Music service not responding" : "Music service not running");
	else
		snprintf(msg, sizeof(msg), tr("Could not %s"), tr(doing));
	ui_toast(msg);
}

/* Outcome of a command the user asked for: true, or one toast saying why not. */
static bool done(const char *what, const char *doing)
{
	if (mpdc_check(what))
		return true;
	toast_failure(doing);
	return false;
}

/* Every start of playback goes through the DTS guard, which has already run mpdc_check when it fails. */
static bool start_play(int pos, const char *doing)
{
	if (dtsguard_play(pos))
		return true;
	toast_failure(doing);
	return false;
}

static bool radio_has_wifi(void)
{
	if (app.sys.connected && app.sys.wifi_connected)
		return true;
	ui_toast("Connect to Wi-Fi to play radio");
	return false;
}

static enum ps map_state(enum mpd_state s)
{
	return s == MPD_STATE_PLAY ? PS_PLAY : s == MPD_STATE_PAUSE ? PS_PAUSE : s == MPD_STATE_STOP ? PS_STOP : PS_UNKNOWN;
}

static void refresh(bool player_event)
{
	struct mpd_connection *c = mpdc();
	struct mpd_status *s;
	struct mpd_song *song;
	const struct mpd_audio_format *af;
	uint32_t ev = EV_STATUS;
	int prev_id = app.mpd.song_id;
	bool prev_updating = app.mpd.updating;
	unsigned prev_qv = app.mpd.queue_version;
	bool prev_opts[4] = { app.mpd.repeat, app.mpd.random, app.mpd.single, app.mpd.consume };

	if (!c)
		return;
	s = mpd_run_status(c);
	if (!s) {
		mpdc_check("status");
		return;
	}
	app.mpd.connected = true;
	app.mpd.state = map_state(mpd_status_get_state(s));
	app.mpd.elapsed_ms = mpd_status_get_elapsed_ms(s);
	app.mpd.elapsed_at = mono_ms();
	app.mpd.total_ms = mpd_status_get_total_time(s) * 1000;
	app.mpd.song_pos = mpd_status_get_song_pos(s);
	app.mpd.song_id = mpd_status_get_song_id(s);
	int prev_next = next_pos;
	next_pos = mpd_status_get_next_song_pos(s);
	app.mpd.queue_len = mpd_status_get_queue_length(s);
	app.mpd.queue_version = mpd_status_get_queue_version(s);
	app.mpd.repeat = mpd_status_get_repeat(s);
	app.mpd.random = mpd_status_get_random(s);
	app.mpd.single = mpd_status_get_single_state(s) != MPD_SINGLE_OFF;
	app.mpd.consume = mpd_status_get_consume(s);
	app.mpd.kbps = mpd_status_get_kbit_rate(s);
	app.mpd.update_id = mpd_status_get_update_id(s);
	app.mpd.updating = app.mpd.update_id != 0;
	af = mpd_status_get_audio_format(s);
	app.mpd.rate = af ? af->sample_rate : 0;
	app.mpd.bits = af ? af->bits : 0;
	app.mpd.channels = af ? af->channels : 0;
	snprintf(app.mpd.error, sizeof(app.mpd.error), "%s", mpd_status_get_error(s) ? mpd_status_get_error(s) : "");
	mpd_status_free(s);
	bool identity_changed = app.mpd.song_id != prev_id || app.mpd.queue_version != prev_qv;
	if (identity_changed || (player_event && !strcmp(origin, "radio"))) {
		song = app.mpd.song_id >= 0 ? mpd_run_current_song(c) : NULL;
		char prev_uri[sizeof(app.mpd.cur.uri)];
		snprintf(prev_uri, sizeof(prev_uri), "%s", app.mpd.cur.uri);
		if (song) {
			song_fill(&app.mpd.cur, song);
			mpd_song_free(song);
			if (!strcmp(origin, "radio") && !radio_url[0] && app.mpd.queue_len == 1 &&
			    radio_url_valid(app.mpd.cur.uri))
				snprintf(radio_url, sizeof(radio_url), "%s", app.mpd.cur.uri);
		} else {
			mpdc_check("currentsong");
			memset(&app.mpd.cur, 0, sizeof(app.mpd.cur));
			app.mpd.cur.pos = app.mpd.cur.id = -1;
		}
		if (app.mpd.song_id != prev_id || strcmp(prev_uri, app.mpd.cur.uri)) {
			ev |= EV_SONG;
			cover_request(app.mpd.cur.uri);
			lyrics_request(&app.mpd.cur);
		}
	}
	if (app.mpd.cur.duration_ms && !app.mpd.total_ms)
		app.mpd.total_ms = app.mpd.cur.duration_ms;
	if (app.mpd.queue_version != prev_qv) {
		ev |= EV_QUEUE;
		/* MPD also bumps queue version when ICY tags change. Keep radio
		 * ownership while its single explicit station is still current. */
		bool same_radio = !strcmp(origin, "radio") && app.mpd.queue_len == 1 &&
				  radio_url[0] && !strcmp(radio_url, app.mpd.cur.uri);
		if (expected_queue_version && app.mpd.queue_version != expected_queue_version && origin[0] && !same_radio) {
			origin[0] = 0;
			state_set("queue.origin", "");
		}
		expected_queue_version = 0;
	}
	if (prev_updating != app.mpd.updating)
		ev |= EV_UPDATE;
	if (prev_opts[0] != app.mpd.repeat || prev_opts[1] != app.mpd.random || prev_opts[2] != app.mpd.single ||
	    prev_opts[3] != app.mpd.consume)
		ev |= EV_OPTIONS;
	app_notify(ev);
	sysc_sleep_fade_sync_playback();
	if (app.mpd.song_id != prev_id || app.mpd.queue_version != prev_qv || next_pos != prev_next)
		dtsguard_watch(app.mpd.song_pos, next_pos);
}

void mpdc_refresh(void)
{
	refresh(false);
}

static void idle_lost(void);

static void on_idle(int fd, short revents, void *ctx)
{
	enum mpd_idle ev;
	uint32_t out = 0;

	(void)fd;
	(void)ctx;
	if (revents & (POLLERR | POLLHUP)) {
		idle_lost();
		return;
	}
	ev = mpd_recv_idle(idle, false);
	if (!ev && mpd_connection_get_error(idle) != MPD_ERROR_SUCCESS) {
		idle_lost();
		return;
	}
	if (ev & MPD_IDLE_STORED_PLAYLIST)
		out |= EV_PLAYLISTS;
	if (ev & MPD_IDLE_DATABASE) {
		out |= EV_DB;
		dtsguard_flush();
	}
	if (out)
		app_notify(out);
	if (ev & (MPD_IDLE_PLAYER | MPD_IDLE_MIXER | MPD_IDLE_OPTIONS | MPD_IDLE_QUEUE | MPD_IDLE_UPDATE))
		refresh((ev & MPD_IDLE_PLAYER) != 0);
	/* A short scan can end before the status is read; whoever waits for it still has to hear. */
	if (ev & MPD_IDLE_UPDATE)
		app_notify(EV_UPDATE);
	if (!mpd_send_idle_mask(idle, IDLE_MASK))
		idle_lost();
}

static void idle_lost(void)
{
	if (idle) {
		loop_unwatch(mpd_connection_get_fd(idle));
		mpd_connection_free(idle);
	}
	idle = NULL;
	if (cmd)
		mpd_connection_free(cmd);
	cmd = NULL;
	app.mpd.connected = false;
	app.mpd.state = PS_UNKNOWN;
	app_notify(EV_STATUS);
	lv_timer_resume(retry);
}

static void try_connect(lv_timer_t *t)
{
	(void)t;
	idle = mpd_connection_new(MPD_SOCK, 0, CONNECT_MS);
	if (idle && mpd_connection_get_error(idle) == MPD_ERROR_SUCCESS)
		mpd_connection_set_timeout(idle, TIMEOUT_MS);
	if (!idle || mpd_connection_get_error(idle) != MPD_ERROR_SUCCESS || !mpdc() || !mpd_send_idle_mask(idle, IDLE_MASK)) {
		if (idle)
			mpd_connection_free(idle);
		idle = NULL;
		return;
	}
	loop_watch(mpd_connection_get_fd(idle), POLLIN, on_idle, NULL);
	lv_timer_pause(retry);
	app.mpd.song_id = -2;
	mpdc_refresh();
	app_notify(EV_QUEUE | EV_PLAYLISTS | EV_DB);
}

static void radio_wifi_changed(uint32_t evs, void *ctx)
{
	(void)evs;
	(void)ctx;
	if ((!app.sys.connected || !app.sys.wifi_connected) &&
	    (app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE) &&
	    mpdc_stop_radio())
		mpdc_refresh();
}

static void cover_availability_changed(uint32_t evs, void *ctx)
{
	(void)ctx;
	if ((evs & EV_MOUNT) || ((evs & EV_UPDATE) && !app.mpd.updating)) {
		cover_thumbs_retry();
		if (!cover_current() && app.mpd.cur.uri[0])
			cover_request(app.mpd.cur.uri);
	}
}

void mpdc_init(void)
{
	const char *link = disc_run_path("sdfile");
	const char *o = state_get("queue.origin");

	if (access(link, F_OK) && symlink(disc_music_root(), link))
		perror(link);
	snprintf(origin, sizeof(origin), "%s", o ? o : "");
	app.mpd.song_id = -2;
	dtsguard_init();
	app_listen(lv_layer_top(), EV_SYS, radio_wifi_changed, NULL);
	app_listen(lv_layer_top(), EV_MOUNT | EV_UPDATE, cover_availability_changed, NULL);
	retry = lv_timer_create(try_connect, 1000, NULL);
	try_connect(NULL);
}

static bool need_card(void)
{
	if (card_present())
		return true;
	ui_toast("No SD card inserted");
	return false;
}

static bool is_local_origin(const char *o)
{
	return !o || strcmp(o, "radio") != 0;
}

static bool is_local_cur(void)
{
	const char *uri = app.mpd.cur.uri;

	if (!is_local_origin(origin))
		return false;
	if (!strncmp(uri, "http://", 7) || !strncmp(uri, "https://", 8))
		return false;
	if (strstr(uri, "sanctuary.wav"))
		return false;
	return true;
}

bool mpdc_toggle(void)
{
	if (!strcmp(origin, "radio") && app.mpd.state != PS_PLAY && !radio_has_wifi())
		return false;
	if (app.mpd.state != PS_PLAY && is_local_cur() && !need_card())
		return false;
	struct mpd_connection *c = mpdc();

	if (c) {
		dtsguard_cancel();
		if (app.mpd.state == PS_PLAY)
			mpd_run_pause(c, true);
		else if (app.mpd.state == PS_PAUSE)
			mpd_run_pause(c, false);
		else
			return start_play(-1, "play");
	}
	return done("toggle", app.mpd.state == PS_PLAY ? "pause" : "play");
}

bool mpdc_next(void)
{
	if (mpdc() && !dtsguard_takes(next_pos))
		mpd_run_next(cmd);
	return done("next", "skip");
}

bool mpdc_prev(void)
{
	if (mpdc() && !(!app.mpd.random && app.mpd.song_pos > 0 && dtsguard_takes(app.mpd.song_pos - 1)))
		mpd_run_previous(cmd);
	return done("previous", "skip");
}

bool mpdc_play_pos(int pos)
{
	if (!strcmp(origin, "radio") && !radio_has_wifi())
		return false;
	if (is_local_origin(origin) && !need_card())
		return false;
	return start_play(pos, "play");
}

bool mpdc_seek_ms(unsigned ms)
{
	if (mpdc())
		mpd_run_seek_current(cmd, ms / 1000.0f, false);
	if (!done("seek", "seek"))
		return false;
	app.mpd.elapsed_ms = ms;
	app.mpd.elapsed_at = mono_ms();
	return true;
}

const char *mpdc_order(void)
{
	if (app.mpd.single)
		return app.mpd.repeat ? "single" : "once";
	if (app.mpd.random)
		return "random";
	return app.mpd.repeat ? "seq" : "noloop";
}

bool mpdc_set_order(const char *o)
{
	struct mpd_connection *c = mpdc();

	if (!c)
		return done("order", "change the play order");
	mpd_command_list_begin(c, false);
	mpd_send_repeat(c, !strcmp(o, "seq") || !strcmp(o, "random") || !strcmp(o, "single"));
	mpd_send_random(c, !strcmp(o, "random"));
	mpd_send_single(c, !strcmp(o, "single") || !strcmp(o, "once"));
	mpd_command_list_end(c);
	mpd_response_finish(c);
	return done("order", "change the play order");
}

char *mpdc_uri_for_path(const char *abs)
{
	const char *root = disc_music_root();
	size_t n = strlen(root);

	if (!strncmp(abs, root, n) && (abs[n] == '/' || !abs[n]))
		return strdup(abs[n] ? abs + n + 1 : "");
	return NULL;
}

char *mpdc_path_for_uri(const char *uri)
{
	const char *link = disc_run_path("sdfile");
	char buf[2048];

	if (!strncmp(uri, "file://", 7) || uri[0] == '/') {
		if (uri[0] != '/')
			uri += 7;
		size_t n = strlen(link);
		if (!strncmp(uri, link, n) && uri[n] == '/')
			snprintf(buf, sizeof(buf), "%s%s", disc_music_root(), uri + n);
		else
			snprintf(buf, sizeof(buf), "%s", uri);
		return strdup(buf);
	}
	if (strstr(uri, "://"))
		return NULL;
	snprintf(buf, sizeof(buf), "%s/%s", disc_music_root(), uri);
	return strdup(buf);
}

static int cmp_str(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

static int db_songs_in(const char *reldir, char ***out)
{
	struct mpd_connection *c = mpdc();
	struct mpd_entity *e;
	char **v = NULL;
	int n = 0, cap = 0;
	bool ok = true;

	*out = NULL;
	if (!c || !mpd_send_list_meta(c, reldir))
		return -1;
	while ((e = mpd_recv_entity(c))) {
		if (ok && mpd_entity_get_type(e) == MPD_ENTITY_TYPE_SONG) {
			if (n == cap) {
				int ncap = cap ? cap * 2 : 64;
				char **nv = realloc(v, (size_t)ncap * sizeof(char *));
				if (!nv)
					ok = false;
				else {
					v = nv;
					cap = ncap;
				}
			}
			if (ok) {
				char *dup = strdup(mpd_song_get_uri(mpd_entity_get_song(e)));
				if (!dup)
					ok = false;
				else
					v[n++] = dup;
			}
		}
		mpd_entity_free(e);
	}
	if (!mpdc_check("lsinfo") || !ok) {
		for (int i = 0; i < n; i++)
			free(v[i]);
		free(v);
		return -1;
	}
	if (n > 1)
		qsort(v, n, sizeof(char *), cmp_str);
	*out = v;
	return n;
}

int mpdc_listall(const char *rel, char ***paths, bool **is_dir)
{
	struct mpd_connection *c = mpdc();
	struct mpd_pair *p;
	char **pv = NULL;
	bool *dv = NULL, ok = true;
	int n = 0, cap = 0;

	*paths = NULL;
	*is_dir = NULL;
	if (!c || !mpd_send_list_all(c, rel))
		return mpdc_check("listall"), -1;
	while ((p = mpd_recv_pair(c))) {
		bool d = !strcmp(p->name, "directory");
		if (ok && (d || !strcmp(p->name, "file"))) {
			if (n == cap) {
				int ncap = cap ? cap * 2 : 256;
				char **np = realloc(pv, (size_t)ncap * sizeof(char *));
				if (!np) {
					ok = false;
				} else {
					bool *nd;
					pv = np;
					nd = realloc(dv, (size_t)ncap * sizeof(bool));
					if (!nd)
						ok = false;
					else {
						dv = nd;
						cap = ncap;
					}
				}
			}
			if (ok) {
				char *dup = strdup(p->value);
				if (!dup)
					ok = false;
				else {
					pv[n] = dup;
					dv[n++] = d;
				}
			}
		}
		mpd_return_pair(c, p);
	}
	if (!mpdc_check("listall") || !ok) {
		for (int i = 0; i < n; i++)
			free(pv[i]);
		free(pv);
		free(dv);
		return -1;
	}
	*paths = pv;
	*is_dir = dv;
	return n;
}

bool mpdc_folder_scanned(const char *abs_dir)
{
	char *rel = mpdc_uri_for_path(abs_dir), **songs;
	int n;

	if (!rel)
		return false;
	n = db_songs_in(rel, &songs);
	free(rel);
	for (int i = 0; i < n; i++)
		free(songs[i]);
	free(songs);
	return n >= 0;
}

int mpdc_resolve(const char *dir, char *const *names, int n, char ***uris_out)
{
	char *rel = mpdc_uri_for_path(dir), **db, **uris, buf[2048];
	int ndb, missing = 0;

	*uris_out = NULL;
	uris = calloc((size_t)n + 1, sizeof(char *));
	if (!uris) {
		free(rel);
		return -1;
	}
	ndb = rel ? db_songs_in(rel, &db) : -1;
	for (int i = 0; i < n; i++) {
		if (rel && rel[0])
			snprintf(buf, sizeof(buf), "%s/%s", rel, names[i]);
		else
			snprintf(buf, sizeof(buf), "%s", names[i]);
		const char *key = buf;
		if (ndb > 0 && bsearch(&key, db, ndb, sizeof(char *), cmp_str)) {
			uris[i] = strdup(buf);
		} else {
			missing++;
			char full[2200];
			if (rel)
				snprintf(full, sizeof(full), "file://%s/%s%s%s", disc_run_path("sdfile"), rel, rel[0] ? "/" : "", names[i]);
			else
				snprintf(full, sizeof(full), "file://%s/%s", dir, names[i]);
			uris[i] = strdup(full);
		}
		if (!uris[i]) {
			for (int j = 0; j < i; j++)
				free(uris[j]);
			free(uris);
			for (int j = 0; j < ndb; j++)
				free(db[j]);
			if (ndb > 0)
				free(db);
			free(rel);
			return -1;
		}
	}
	for (int i = 0; i < ndb; i++)
		free(db[i]);
	if (ndb > 0)
		free(db);
	free(rel);
	*uris_out = uris;
	return missing;
}

static int recv_values(struct mpd_connection *c, const char *key, const char *what, char ***out)
{
	struct mpd_pair *p;
	char **v = NULL;
	int n = 0, cap = 0;
	bool ok = true;

	while ((p = mpd_recv_pair_named(c, key))) {
		if (ok) {
			if (n == cap) {
				int ncap = cap ? cap * 2 : 16;
				char **nv = realloc(v, (size_t)ncap * sizeof(char *));
				if (!nv)
					ok = false;
				else {
					v = nv;
					cap = ncap;
				}
			}
			if (ok) {
				char *dup = strdup(p->value);
				if (!dup)
					ok = false;
				else
					v[n++] = dup;
			}
		}
		mpd_return_pair(c, p);
	}
	if (!mpdc_check(what) || !ok) {
		for (int i = 0; i < n; i++)
			free(v[i]);
		free(v);
		*out = NULL;
		return -1;
	}
	*out = v;
	return n;
}

int mpdc_subdirs(const char *rel, char ***names)
{
	struct mpd_connection *c = app.mpd.connected ? mpdc() : NULL;
	int n;

	*names = NULL;
	if (!c || !mpd_send_command(c, "lsinfo", rel, NULL))
		return -1;
	n = recv_values(c, "directory", "lsinfo", names);
	for (int i = 0; i < n; i++) {
		const char *slash = strrchr((*names)[i], '/');
		if (slash)
			memmove((*names)[i], slash + 1, strlen(slash));
	}
	return n;
}

int mpdc_playlist_files(const char *uri, char ***uris)
{
	struct mpd_connection *c = app.mpd.connected ? mpdc() : NULL;

	*uris = NULL;
	if (!c || !mpd_send_command(c, "listplaylist", uri, NULL))
		return -1;
	return recv_values(c, "file", "listplaylist", uris);
}

int mpdc_dir_tracks(const char *rel, char ***names, char ***labels)
{
	struct mpd_connection *c = app.mpd.connected ? mpdc() : NULL;
	struct mpd_song *s;
	char **nv_names = NULL, **nv_labels = NULL;
	int n = 0, cap = 0;
	bool ok = true;

	*names = *labels = NULL;
	if (!c || !mpd_send_list_meta(c, rel))
		return -1;
	while ((s = mpd_recv_song(c))) {
		if (ok) {
			const char *uri = mpd_song_get_uri(s), *slash = strrchr(uri, '/');
			const char *title = mpd_song_get_tag(s, MPD_TAG_TITLE, 0), *track = mpd_song_get_tag(s, MPD_TAG_TRACK, 0);
			char label[600];
			int nr = track ? atoi(track) : 0;

			if (nr > 0)
				snprintf(label, sizeof(label), "%02d. %s", nr, title ? title : "");
			else
				snprintf(label, sizeof(label), "%s", title ? title : slash ? slash + 1 : uri);
			if (n == cap) {
				int ncap = cap ? cap * 2 : 16;
				char **nn = realloc(nv_names, (size_t)ncap * sizeof(char *));
				if (!nn) {
					ok = false;
				} else {
					char **nl;
					nv_names = nn;
					nl = realloc(nv_labels, (size_t)ncap * sizeof(char *));
					if (!nl)
						ok = false;
					else {
						nv_labels = nl;
						cap = ncap;
					}
				}
			}
			if (ok) {
				char *dn = strdup(slash ? slash + 1 : uri);
				char *dl = dn ? strdup(label) : NULL;
				if (!dn || !dl) {
					free(dn);
					free(dl);
					ok = false;
				} else {
					nv_names[n] = dn;
					nv_labels[n++] = dl;
				}
			}
		}
		mpd_song_free(s);
	}
	if (!mpdc_check("lsinfo") || !ok) {
		for (int i = 0; i < n; i++) {
			free(nv_names[i]);
			free(nv_labels[i]);
		}
		free(nv_names);
		free(nv_labels);
		return -1;
	}
	*names = nv_names;
	*labels = nv_labels;
	return n;
}

bool mpdc_update(const char *abs_dir)
{
	char *rel = mpdc_uri_for_path(abs_dir);
	bool ok;

	if (!rel)
		return false;
	if (mpdc())
		mpd_run_update(cmd, rel[0] ? rel : NULL);
	ok = done("update", "start the scan");
	free(rel);
	return ok;
}

static int add_batch(struct mpd_connection *c, char *const *uris, int n, bool *ok)
{
	int added = 0, i = 0;

	while (i < n) {
		int m = n - i < BATCH ? n - i : BATCH, done = m;
		mpd_command_list_begin(c, false);
		for (int j = 0; j < m; j++)
			mpd_send_add(c, uris[i + j]);
		mpd_command_list_end(c);
		sysc_alive();
		if (!mpd_response_finish(c)) {
			if (mpd_connection_get_error(c) != MPD_ERROR_SERVER) {
				mpdc_check("add");
				break;
			}
			done = (int)mpd_connection_get_server_error_location(c);
			if (done >= m)
				done = m - 1;
			mpdc_check("add");
		}
		for (int j = 0; j < done; j++)
			ok[i + j] = true;
		added += done;
		i += done < m ? done + 1 : m;
	}
	return added;
}

unsigned mpdc_set_origin(const char *o)
{
	struct mpd_connection *c = mpdc();
	struct mpd_status *s;

	snprintf(origin, sizeof(origin), "%s", o ? o : "");
	state_set("queue.origin", origin);
	if (c && (s = mpd_run_status(c))) {
		expected_queue_version = mpd_status_get_queue_version(s);
		mpd_status_free(s);
	}
	return expected_queue_version;
}

void mpdc_append_report(int added, int requested)
{
	char msg[96];

	if (added >= 0 && added >= requested)
		snprintf(msg, sizeof(msg), tr("Added %d to queue"), added);
	else if (last_status == SOR_UNKNOWN && added >= 0)
		snprintf(msg, sizeof(msg), tr("No reply: %d of %d added, rest unknown"), added, requested);
	else if (added > 0)
		snprintf(msg, sizeof(msg), tr("Added %d of %d to queue"), added, requested);
	else {
		toast_failure("add to the queue");
		return;
	}
	ui_toast(msg);
}

int mpdc_play_uris(char *const *uris, int n, int start, const char *o)
{
	struct mpd_connection *c;
	bool *ok;
	int pos = 0, added;

	if (is_local_origin(o) && !need_card())
		return -1;
	c = mpdc();

	if (!c)
		return toast_failure("start playback"), -1;
	ok = calloc(n ? n : 1, sizeof(bool));
	if (!ok)
		return ui_toast("Out of memory"), -1;
	mpd_run_clear(c);
	if (!done("clear", "start playback")) {
		free(ok);
		return -1;
	}
	added = add_batch(c, uris, n, ok);
	for (int i = 0; i < start && i < n; i++)
		pos += ok[i];
	free(ok);
	if (!added && n) {
		toast_failure("start playback");
		return -1;
	}
	if (o && !strcmp(o, "radio") && n == 1)
		snprintf(radio_url, sizeof(radio_url), "%s", uris[0]);
	mpdc_set_origin(o);
	if (!start_play(start < 0 ? -1 : pos, "start playback"))
		return -1;
	if (added < n) {
		char msg[64];
		snprintf(msg, sizeof(msg), tr("Only %d of %d songs added"), added, n);
		ui_toast(msg);
	}
	return 0;
}

static bool radio_scheme_available(const char *url)
{
	struct mpd_connection *c = mpdc();
	struct mpd_pair *pair;
	const char *scheme = !strncmp(url, "https://", 8) ? "https://" : "http://";
	bool supported = false;

	if (!c || !mpd_send_command(c, "urlhandlers", NULL)) {
		done("urlhandlers", "start playback");
		return false;
	}
	while ((pair = mpd_recv_pair_named(c, "handler"))) {
		supported |= !strcmp(pair->value, scheme);
		mpd_return_pair(c, pair);
	}
	if (!mpd_response_finish(c)) {
		done("urlhandlers", "start playback");
		return false;
	}
	if (!supported)
		ui_toast("Music service does not support radio streams");
	return supported;
}

bool mpdc_play_radio(const char *url)
{
	struct mpd_connection *c;

	if (!radio_has_wifi())
		return false;
	if (!radio_url_valid(url)) {
		ui_toast("Invalid radio station URL");
		return false;
	}
	if (!radio_scheme_available(url))
		return false;
	/* A single-station queue must stop at EOF even if music used repeat. */
	c = mpdc();
	if (!c || !mpd_run_repeat(c, false)) {
		done("repeat", "start playback");
		return false;
	}
	char *uris[] = { (char *)url };

	return mpdc_play_uris(uris, 1, 0, "radio") == 0;
}

bool mpdc_stop_radio(void)
{
	struct mpd_connection *c;
	struct mpd_song *s;
	bool matches;

	if (strcmp(origin, "radio") || !radio_url[0] || !(c = mpdc()))
		return false;
	s = mpd_run_current_song(c);
	if (!s) {
		mpdc_check("currentsong");
		return false;
	}
	matches = !strcmp(radio_url, mpd_song_get_uri(s));
	mpd_song_free(s);
	if (!matches)
		return false;
	mpd_run_stop(c);
	return done("stop", "stop the radio");
}

int mpdc_append_uris(char *const *uris, int n)
{
	struct mpd_connection *c = mpdc();
	bool *ok;
	int added;

	if (!c)
		return -1;
	ok = calloc(n ? n : 1, sizeof(bool));
	if (!ok)
		return -1;
	last_status = SOR_DONE;
	added = add_batch(c, uris, n, ok);
	free(ok);
	return added;
}

bool mpdc_play_next(const char *uri)
{
	struct mpd_connection *c = mpdc();
	int pos = app.mpd.song_pos, id;

	if (!c)
		return false;
	id = pos >= 0 && pos < app.mpd.queue_len ? mpd_run_add_id_to(c, uri, pos + 1) : mpd_run_add_id(c, uri);
	if (id < 0)
		return mpdc_check("addid");
	/* In shuffle order the queue position means nothing, priority does. */
	if (app.mpd.random && !mpd_run_prio_id(c, 255, id))
		mpdc_check("prioid");
	return true;
}

static bool playlist_write(const char *name, char *const *uris, int n, enum m3u_mode mode)
{
	bool ok = m3u_write(disc_data_path("mpd/playlists"), name, uris, n, mode);

	if (ok)
		app_notify(EV_PLAYLISTS);
	else
		ui_toast(mode == M3U_CREATE && errno == EEXIST ? "A playlist with this name exists" : "Could not save the playlist");
	return ok;
}

static bool playlist_rewrite(const char *name, const struct items *it)
{
	char **uris = malloc((it->n ? it->n : 1) * sizeof(*uris));
	bool ok;

	if (!uris)
		return false;
	for (int i = 0; i < it->n; i++)
		uris[i] = it->v[i].uri;
	ok = playlist_write(name, uris, it->n, M3U_REPLACE);
	free(uris);
	return ok;
}

static bool queue_reorder(const struct items *it)
{
	struct mpd_connection *c = mpdc();

	if (!c)
		return false;
	for (int i = 0; i < it->n; i += BATCH) {
		mpd_command_list_begin(c, false);
		for (int j = i; j < it->n && j < i + BATCH; j++)
			mpd_send_move_id(c, it->v[j].id, j);
		mpd_command_list_end(c);
		sysc_alive();
		if (!mpd_response_finish(c))
			return mpdc_check("moveid");
	}
	return true;
}

bool mpdc_sort_queue(const char *criteria)
{
	struct items q;
	char loaded[1100], o[1100];
	bool ok;

	if (mpdc_queue(&q) < 0)
		return toast_failure("sort"), false;
	items_sort(&q, criteria);
	snprintf(loaded, sizeof(loaded), "%s", app_loaded_playlist());
	snprintf(o, sizeof(o), "%s", origin);
	ok = queue_reorder(&q);
	if (ok && loaded[0])
		ok = playlist_rewrite(loaded, &q);
	if (!ok)
		toast_failure("sort");
	mpdc_set_origin(o);
	items_free(&q);
	return ok;
}

bool mpdc_sort_playlist(const char *name, const char *criteria)
{
	struct items it;
	bool ok;

	if (!strcmp(name, app_loaded_playlist()))
		return mpdc_sort_queue(criteria);
	if (mpdc_playlist_songs(name, &it) < 0)
		return toast_failure("sort"), false;
	items_sort(&it, criteria);
	ok = playlist_rewrite(name, &it);
	items_free(&it);
	return ok;
}

const char *mpdc_queue_origin(void)
{
	return origin;
}

const char *app_loaded_playlist(void)
{
	return strncmp(origin, "playlist:", 9) ? "" : origin + 9;
}

static void remember_queue_name(const char *name)
{
	snprintf(origin, sizeof(origin), "playlist:%s", name);
	state_set("queue.origin", origin);
}

int mpdc_list_len(const char *playlist)
{
	struct mpd_connection *c;
	struct mpd_pair *p;
	char path[1200];
	int n = 0;

	if (!playlist)
		return mpdc_queue_len();
	snprintf(path, sizeof(path), "%s/%s.m3u", disc_data_path("mpd/playlists"), playlist);
	if ((n = m3u_count(path)) >= 0)
		return n;
	n = 0;
	if (!(c = mpdc()) || !mpd_send_playlistlength(c, playlist))
		return mpdc_check("playlistlength"), -1;
	if ((p = mpd_recv_pair_named(c, "songs"))) {
		n = atoi(p->value);
		mpd_return_pair(c, p);
	}
	mpd_response_finish(c);
	return mpdc_check("playlistlength") ? n : -1;
}

static bool range_into(const char *playlist, unsigned start, unsigned end, struct items *out)
{
	struct mpd_connection *c = mpdc();
	const char *what = playlist ? "listplaylistinfo" : "playlistinfo";
	struct mpd_song *s;
	bool ok = true;

	if (!c || !(playlist ? mpd_send_list_playlist_range_meta(c, playlist, start, end) : mpd_send_list_queue_range_meta(c, start, end)))
		return mpdc_check(what);
	while ((s = mpd_recv_song(c))) {
		if (ok)
			ok = items_add(out, s);
		mpd_song_free(s);
	}
	return mpdc_check(what) && ok;
}

int mpdc_list_range(const char *playlist, unsigned start, unsigned end, struct items *out)
{
	memset(out, 0, sizeof(*out));
	if (!range_into(playlist, start, end, out)) {
		items_free(out);
		return -1;
	}
	return out->n;
}

static int list_all(const char *playlist, struct items *out)
{
	int n = mpdc_list_len(playlist);

	if (!items_pooled(out))
		return -1;
	for (int i = 0; i < n; i += PAGE, sysc_alive())
		if (!range_into(playlist, i, i + PAGE < n ? i + PAGE : n, out)) {
			items_free(out);
			return -1;
		}
	return n < 0 ? -1 : out->n;
}

int mpdc_queue(struct items *out)
{
	return list_all(NULL, out);
}

bool mpdc_queue_delete(int pos)
{
	if (mpdc())
		mpd_run_delete(cmd, pos);
	return done("delete", "remove from the queue");
}

bool mpdc_queue_delete_range(int start, int end)
{
	if (mpdc())
		mpd_run_delete_range(cmd, start, end);
	return done("delete", "remove from the queue");
}

bool mpdc_queue_move(int from, int to)
{
	if (mpdc())
		mpd_run_move(cmd, from, to);
	return done("move", "move the song");
}

bool mpdc_queue_clear(void)
{
	dtsguard_cancel();
	if (mpdc())
		mpd_run_clear(cmd);
	if (!done("clear", "clear the queue"))
		return false;
	mpdc_set_origin("");
	return true;
}

bool mpdc_queue_shuffle(void)
{
	if (mpdc())
		mpd_run_shuffle(cmd);
	return done("shuffle", "shuffle the queue");
}

static int pl_rank(const char *name, char **order, int n)
{
	for (int i = 0; i < n; i++)
		if (!strcmp(order[i], name))
			return i;
	return n;
}

static char **pl_order;
static int pl_order_n;

static int cmp_pl(const void *a, const void *b)
{
	const char *x = *(char *const *)a, *y = *(char *const *)b;
	int rx = pl_rank(x, pl_order, pl_order_n), ry = pl_rank(y, pl_order, pl_order_n);

	if (rx != ry)
		return rx < ry ? -1 : 1;
	return nat_cmp(x, y);
}

static int hex_val(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static void unescape_order(char *s)
{
	char *o = s;

	for (; *s; s++) {
		if (*s == '%' && hex_val(s[1]) >= 0 && hex_val(s[2]) >= 0) {
			int b = hex_val(s[1]) << 4 | hex_val(s[2]);
			*o++ = b ? (char)b : '%';
			s += 2;
		} else {
			*o++ = *s;
		}
	}
	*o = 0;
}

static int split_tabs(const char *s, char ***out)
{
	bool escaped = s && s[0] == '\t';
	char **v = NULL, *dup = strdup(s ? (escaped ? s + 1 : s) : ""), *save = NULL, *tok;
	int n = 0;

	*out = NULL;
	if (!dup)
		return 0;
	for (tok = strtok_r(dup, "\t", &save); tok; tok = strtok_r(NULL, "\t", &save)) {
		char **nv = realloc(v, (size_t)(n + 1) * sizeof(char *));
		char *t;
		if (!nv) {
			for (int i = 0; i < n; i++)
				free(v[i]);
			free(v);
			free(dup);
			return 0;
		}
		v = nv;
		t = strdup(tok);
		if (!t) {
			for (int i = 0; i < n; i++)
				free(v[i]);
			free(v);
			free(dup);
			return 0;
		}
		if (escaped)
			unescape_order(t);
		v[n++] = t;
	}
	free(dup);
	*out = v;
	return n;
}

int mpdc_playlists(char ***names)
{
	struct mpd_connection *c = mpdc();
	struct mpd_playlist *p;
	char **v = NULL;
	int n = 0;
	bool ok = true;

	*names = NULL;
	if (!c || !mpd_send_list_playlists(c))
		return mpdc_check("listplaylists"), -1;
	while ((p = mpd_recv_playlist(c))) {
		if (ok) {
			char **nv = realloc(v, (size_t)(n + 1) * sizeof(char *));
			if (!nv) {
				ok = false;
			} else {
				char *dup;
				v = nv;
				dup = strdup(mpd_playlist_get_path(p));
				if (!dup)
					ok = false;
				else
					v[n++] = dup;
			}
		}
		mpd_playlist_free(p);
	}
	if (!mpdc_check("listplaylists") || !ok) {
		for (int i = 0; i < n; i++)
			free(v[i]);
		free(v);
		return -1;
	}
	pl_order_n = split_tabs(state_get("pl.order"), &pl_order);
	if (n > 1)
		qsort(v, n, sizeof(char *), cmp_pl);
	for (int i = 0; i < pl_order_n; i++)
		free(pl_order[i]);
	free(pl_order);
	pl_order = NULL;
	*names = v;
	return n;
}

void mpdc_playlist_order_set(char **names, int n)
{
	static const char hex[] = "0123456789ABCDEF";
	size_t len = 2, o = 0;
	char *s;

	if (n <= 0) {
		state_set("pl.order", "");
		return;
	}
	for (int i = 0; i < n; i++) {
		for (const char *p = names[i]; *p; p++)
			len += (*p == '%' || *p == '\t' || *p == '\n' || *p == '\r') ? 3 : 1;
		len++;
	}
	s = malloc(len);
	if (!s)
		return;
	s[o++] = '\t';
	for (int i = 0; i < n; i++) {
		for (const char *p = names[i]; *p; p++) {
			unsigned char c = (unsigned char)*p;
			if (c == '%' || c == '\t' || c == '\n' || c == '\r') {
				s[o++] = '%';
				s[o++] = hex[c >> 4];
				s[o++] = hex[c & 15];
			} else {
				s[o++] = (char)c;
			}
		}
		if (i + 1 < n)
			s[o++] = '\t';
	}
	s[o] = 0;
	state_set("pl.order", s);
	free(s);
}

int mpdc_playlist_songs(const char *name, struct items *out)
{
	return list_all(name, out);
}

int mpdc_playlist_append(const char *name, char *const *uris, int n, int requested)
{
	char msg[700];
	bool queued = true;

	if (!playlist_write(name, uris, n, M3U_APPEND))
		return -1;
	if (!strcmp(name, app_loaded_playlist()))
		queued = mpdc_append_uris(uris, n) == n;
	if (n < requested)
		snprintf(msg, sizeof(msg), tr("Added %d of %d to \"%s\" (rest not in library)"), n, requested, name);
	else
		snprintf(msg, sizeof(msg), tr("Added %d to \"%s\"%s"), n, name, queued ? "" : tr(", queue not updated"));
	ui_toast(msg);
	return n;
}

int mpdc_playlist_create(const char *name, char *const *uris, int n)
{
	return playlist_write(name, uris, n, M3U_CREATE) ? n : -1;
}

bool mpdc_playlist_rename(const char *from, const char *to)
{
	if (mpdc())
		mpd_run_rename(cmd, from, to);
	if (!done("rename", "rename the playlist"))
		return false;
	if (!strcmp(app_loaded_playlist(), from))
		remember_queue_name(to);
	return true;
}

bool mpdc_playlist_delete(const char *name)
{
	if (mpdc())
		mpd_run_rm(cmd, name);
	return done("rm", "delete the playlist");
}

bool mpdc_playlist_remove(const char *name, int pos)
{
	if (mpdc())
		mpd_run_playlist_delete(cmd, name, pos);
	if (!done("playlistdelete", "remove the song"))
		return false;
	return strcmp(name, app_loaded_playlist()) || mpdc_queue_delete(pos);
}

bool mpdc_playlist_move(const char *name, int from, int to)
{
	if (mpdc())
		mpd_run_playlist_move(cmd, name, from, to);
	if (!done("playlistmove", "move the song"))
		return false;
	return strcmp(name, app_loaded_playlist()) || mpdc_queue_move(from, to);
}

static void load_ui_end(void)
{
	if (load.timer)
		lv_timer_delete(load.timer);
	if (load.dots)
		lv_timer_delete(load.dots);
	if (load.spin)
		lv_obj_delete(load.spin);
	load.timer = load.dots = NULL;
	load.spin = NULL;
}

static void load_loaded(void)
{
	char key[600], buf[1100];
	const char *mode = load.order;

	snprintf(buf, sizeof(buf), "playlist:%s", load.name);
	mpdc_set_origin(buf);
	if (!mode[0]) {
		snprintf(key, sizeof(key), "pl.mode.%s", load.name);
		mode = state_get(key);
	}
	if (mode && *mode)
		mpdc_set_order(mode);
	if (start_play(load.pos, "start playback") && load.show_np && nav_top() == load.from)
		nav_push(&scr_np, NULL);
}

static void load_reply(void)
{
	struct mpd_connection *c = load.c;
	bool ok;

	loop_unwatch(mpd_connection_get_fd(c));
	load_ui_end();
	ok = mpd_response_finish(c);
	if (!ok) {
		last_status = status_of(c);
		fprintf(stderr, "mpd load: %s\n", mpd_connection_get_error_message(c));
	}
	load.c = NULL;
	if (!cmd && (ok || mpd_connection_clear_error(c)))
		cmd = c;
	else
		mpd_connection_free(c);
	if (ok) {
		load_loaded();
	} else {
		if (last_status == SOR_REJECTED)
			mpdc_set_origin("");
		toast_failure("load the playlist");
	}
}

static void on_load(int fd, short revents, void *ctx)
{
	(void)fd;
	(void)revents;
	(void)ctx;
	load_reply();
}

static void load_timed_out(lv_timer_t *t)
{
	(void)t;
	loop_unwatch(mpd_connection_get_fd(load.c));
	load_ui_end();
	mpd_connection_free(load.c);
	load.c = NULL;
	stalled_until = mono_ms() + STALL_MS;
	ui_toast("No reply: playlist load result unknown");
}

static void load_dots(lv_timer_t *t)
{
	static int i;
	static const char *const text[] = { "Loading playlist", "Loading playlist.", "Loading playlist..", "Loading playlist..." };

	(void)t;
	ui_toast(text[i++ % 4]);
}

/* Clear and load on a connection of its own, so a slow MPD never stops the UI from answering discsys. */
void mpdc_playlist_play(const char *name, int pos, const char *order, bool show_np)
{
	struct mpd_connection *c;
	struct pollfd pfd;

	if (load.c) {
		ui_toast("Still loading a playlist");
		return;
	}
	if (!need_card())
		return;
	if (!(c = mpdc()) || !mpd_command_list_begin(c, false) || !mpd_send_clear(c) || !mpd_send_load(c, name) ||
	    !mpd_command_list_end(c)) {
		done("load", "load the playlist");
		return;
	}
	dtsguard_cancel();
	snprintf(load.name, sizeof(load.name), "%s", name);
	snprintf(load.order, sizeof(load.order), "%s", order ? order : "");
	load.pos = pos < 0 ? 0 : pos;
	load.show_np = show_np;
	load.from = nav_top();
	load.c = c;
	cmd = NULL;
	expected_queue_version = 0;
	pfd = (struct pollfd){ mpd_connection_get_fd(c), POLLIN, 0 };
	if (poll(&pfd, 1, LOAD_QUICK_MS) > 0) {
		loop_watch(pfd.fd, POLLIN, on_load, NULL);
		load_reply();
		return;
	}
	load.spin = lv_spinner_create(lv_layer_top());
	lv_obj_set_size(load.spin, 72, 72);
	lv_obj_center(load.spin);
	lv_obj_set_clickable(load.spin, false);
	load.dots = lv_timer_create(load_dots, 500, NULL);
	load_dots(NULL);
	load.timer = lv_timer_create(load_timed_out, LOAD_TIMEOUT_MS, NULL);
	lv_timer_set_repeat_count(load.timer, 1);
	lv_timer_set_auto_delete(load.timer, false);
	loop_watch(pfd.fd, POLLIN, on_load, NULL);
}

bool mpdc_playlist_save_queue(const char *name)
{
	struct mpd_connection *c = mpdc();

	if (c && mpd_run_save_queue(c, name, MPD_QUEUE_SAVE_MODE_CREATE))
		return true;
	if (c && mpd_connection_get_server_error(c) == MPD_SERVER_ERROR_EXIST) {
		mpdc_check("save");
		if ((c = mpdc()))
			mpd_run_save_queue(c, name, MPD_QUEUE_SAVE_MODE_REPLACE);
	}
	return done("save", "save the playlist");
}

void mpdc_playlist_name_for(char *out, size_t len, const char *rel)
{
	char base[512];
	char **names;
	size_t o = 0;
	int n, suffix = 1;

	for (const char *p = rel; *p && o + 4 < sizeof(base); p++) {
		if (*p == '/') {
			memcpy(base + o, "∕", 3);
			o += 3;
		} else {
			base[o++] = *p;
		}
	}
	base[o] = 0;
	if (!base[0])
		snprintf(base, sizeof(base), "SD card");
	n = mpdc_playlists(&names);
	snprintf(out, len, "%s", base);
	for (bool clash = true; clash; suffix++) {
		clash = false;
		for (int i = 0; i < n; i++)
			if (!strcmp(names[i], out))
				clash = true;
		if (clash)
			snprintf(out, len, "%s (%d)", base, suffix + 1);
	}
	for (int i = 0; i < n; i++)
		free(names[i]);
	free(names);
}

void names_free(struct names *nm)
{
	for (int i = 0; i < nm->n; i++) {
		free(nm->v[i]);
		free(nm->key[i]);
	}
	free(nm->v);
	free(nm->key);
	memset(nm, 0, sizeof(*nm));
}

static const struct names *sort_names;

static int cmp_name_key(const void *a, const void *b)
{
	int x = *(const int *)a, y = *(const int *)b, c = strcmp(sort_names->v[x], sort_names->v[y]);
	return c ? c : nat_cmp(sort_names->key[x], sort_names->key[y]);
}

static int cmp_key(const void *a, const void *b)
{
	int x = *(const int *)a, y = *(const int *)b, c = nat_cmp(sort_names->key[x], sort_names->key[y]);
	return c ? c : nat_cmp(sort_names->v[x], sort_names->v[y]);
}

static void names_order(struct names *nm)
{
	int *idx = malloc((size_t)(nm->n + 1) * sizeof(int)), k = 0;
	char **v = malloc((size_t)(nm->n + 1) * sizeof(char *));
	char **key = malloc((size_t)(nm->n + 1) * sizeof(char *));

	if (!idx || !v || !key) {
		free(idx);
		free(v);
		free(key);
		return;
	}
	for (int i = 0; i < nm->n; i++)
		idx[i] = i;
	sort_names = nm;
	qsort(idx, nm->n, sizeof(int), cmp_name_key);
	for (int i = 0; i < nm->n; i++) {
		if (k && !strcmp(nm->v[idx[i]], nm->v[idx[k - 1]])) {
			free(nm->v[idx[i]]);
			free(nm->key[idx[i]]);
			continue;
		}
		idx[k++] = idx[i];
	}
	qsort(idx, k, sizeof(int), cmp_key);
	for (int i = 0; i < k; i++) {
		v[i] = nm->v[idx[i]];
		key[i] = nm->key[idx[i]];
	}
	free(nm->v);
	free(nm->key);
	free(idx);
	nm->v = v;
	nm->key = key;
	nm->n = k;
}

int mpdc_list_tag(enum mpd_tag_type tag, enum mpd_tag_type sort_tag, const char *expr, struct names *out)
{
	struct mpd_connection *c = mpdc();
	struct mpd_pair *p;
	const char *name = mpd_tag_name(tag);
	char key[512] = "";
	int cap = 0;
	bool ok = true;

	memset(out, 0, sizeof(*out));
	if (!c || !mpd_search_db_tags(c, tag))
		return mpdc_check("list"), -1;
	if (expr)
		mpd_search_add_expression(c, expr);
	if (sort_tag != MPD_TAG_UNKNOWN)
		mpd_search_add_group_tag(c, sort_tag);
	if (!mpd_search_commit(c))
		return mpdc_check("list"), -1;
	while ((p = mpd_recv_pair(c))) {
		if (ok) {
			if (strcasecmp(p->name, name)) {
				snprintf(key, sizeof(key), "%s", p->value);
			} else if (p->value[0]) {
				if (out->n == cap) {
					int ncap = cap ? cap * 2 : 64;
					char **nv = realloc(out->v, (size_t)ncap * sizeof(char *));
					if (!nv) {
						ok = false;
					} else {
						char **nk;
						out->v = nv;
						nk = realloc(out->key, (size_t)ncap * sizeof(char *));
						if (!nk)
							ok = false;
						else {
							out->key = nk;
							cap = ncap;
						}
					}
				}
				if (ok) {
					char *dv = strdup(p->value);
					char *dk = dv ? strdup(key[0] ? key : p->value) : NULL;
					if (!dv || !dk) {
						free(dv);
						free(dk);
						ok = false;
					} else {
						out->v[out->n] = dv;
						out->key[out->n++] = dk;
					}
				}
			}
		}
		mpd_return_pair(c, p);
	}
	if (!mpdc_check("list") || !ok) {
		names_free(out);
		return -1;
	}
	if (out->n)
		names_order(out);
	return out->n;
}

void albums_free(struct albums *a)
{
	for (int i = 0; i < a->n; i++) {
		free(a->v[i].name);
		free(a->v[i].artist);
	}
	free(a->v);
	memset(a, 0, sizeof(*a));
}

static int cmp_album_id(const void *a, const void *b)
{
	const struct album *x = a, *y = b;
	int c = strcmp(x->name, y->name);
	return c ? c : strcmp(x->artist, y->artist);
}

static bool list_albums(struct mpd_connection *c, const char *expr, struct albums *out)
{
	struct mpd_pair *p;
	char artist[512] = "";
	int year = 0;
	bool ok = true;

	if (!mpd_search_db_tags(c, MPD_TAG_ALBUM))
		return false;
	if (expr)
		mpd_search_add_expression(c, expr);
	mpd_search_add_group_tag(c, MPD_TAG_DATE);
	mpd_search_add_group_tag(c, MPD_TAG_ALBUM_ARTIST);
	if (!mpd_search_commit(c))
		return false;
	while ((p = mpd_recv_pair(c))) {
		if (ok) {
			if (!strcasecmp(p->name, "AlbumArtist")) {
				snprintf(artist, sizeof(artist), "%s", p->value);
			} else if (!strcasecmp(p->name, "Date")) {
				year = year_of(p->value);
			} else if (!strcasecmp(p->name, "Album") && p->value[0]) {
				if (out->n == out->cap) {
					int ncap = out->cap ? out->cap * 2 : 64;
					struct album *nv = realloc(out->v, (size_t)ncap * sizeof(*out->v));
					if (!nv)
						ok = false;
					else {
						out->v = nv;
						out->cap = ncap;
					}
				}
				if (ok) {
					char *dn = strdup(p->value);
					char *da = dn ? strdup(artist) : NULL;
					if (!dn || !da) {
						free(dn);
						free(da);
						ok = false;
					} else {
						out->v[out->n++] = (struct album){ dn, da, year };
					}
				}
			}
		}
		mpd_return_pair(c, p);
	}
	return mpd_connection_get_error(c) == MPD_ERROR_SUCCESS && ok;
}

int mpdc_albums(const char *const *exprs, int n_exprs, struct albums *out)
{
	struct mpd_connection *c = mpdc();
	int k = 0;

	memset(out, 0, sizeof(*out));
	for (int i = 0; i < n_exprs; i++)
		if (!c || !list_albums(c, exprs[i], out)) {
			mpdc_check("list");
			albums_free(out);
			return -1;
		}
	if (out->n > 1)
		qsort(out->v, out->n, sizeof(*out->v), cmp_album_id);
	for (int i = 0; i < out->n; i++) {
		struct album *a = &out->v[i];
		if (k && !cmp_album_id(a, &out->v[k - 1])) {
			struct album *keep = &out->v[k - 1];
			if (a->year && (!keep->year || a->year < keep->year))
				keep->year = a->year;
			free(a->name);
			free(a->artist);
			continue;
		}
		out->v[k++] = *a;
	}
	out->n = k;
	return k;
}

const char *item_album_artist(const struct item *it)
{
	return it->albumartist[0] ? it->albumartist : it->artist;
}

static int uri_cmp(const struct item *x, const struct item *y)
{
	int c = nat_cmp(x->uri, y->uri);
	return c ? c : strcmp(x->uri, y->uri);
}

static int cmp_album_order(const void *a, const void *b)
{
	const struct item *x = a, *y = b;
	int c = nat_cmp(item_album_artist(x), item_album_artist(y));

	if (c)
		return c;
	if (x->year != y->year)
		return x->year < y->year ? -1 : 1;
	if ((c = nat_cmp(x->album, y->album)))
		return c;
	if (x->disc != y->disc)
		return x->disc < y->disc ? -1 : 1;
	if (x->track != y->track)
		return x->track < y->track ? -1 : 1;
	return uri_cmp(x, y);
}

static int cmp_title_order(const void *a, const void *b)
{
	const struct item *x = a, *y = b;
	int c = nat_cmp(label_of(x), label_of(y));

	if (c || (c = nat_cmp(x->artist, y->artist)) || (c = nat_cmp(x->album, y->album)))
		return c;
	return uri_cmp(x, y);
}

static bool fetch(struct mpd_connection *c, const char *expr, unsigned window, struct items *out)
{
	struct mpd_song *s;
	unsigned start = 0;

	for (;;) {
		unsigned end = window ? window : start + PAGE, got = 0;
		bool ok = true;
		if (!mpd_search_db_songs(c, true))
			return false;
		mpd_search_add_expression(c, expr);
		mpd_search_add_window(c, start, end);
		if (!mpd_search_commit(c))
			return false;
		while ((s = mpd_recv_song(c))) {
			if (ok)
				ok = items_add(out, s);
			mpd_song_free(s);
			got++;
		}
		if (mpd_connection_get_error(c) != MPD_ERROR_SUCCESS || !ok)
			return false;
		if (window || got < end - start)
			return true;
		start = end;
	}
}

static int songs_of(const char *const *exprs, int n_exprs, unsigned window, struct items *out,
		    int (*cmp)(const void *, const void *))
{
	struct mpd_connection *c = mpdc();
	int k = 0;

	if (!items_pooled(out))
		return -1;
	for (int i = 0; i < n_exprs; i++)
		if (!c || !fetch(c, exprs[i], window, out)) {
			mpdc_check("find");
			items_free(out);
			return -1;
		}
	if (out->n > 1)
		qsort(out->v, out->n, sizeof(struct item), cmp);
	for (int i = 0; i < out->n; i++) {
		if (k && !strcmp(out->v[i].uri, out->v[k - 1].uri)) {
			item_free(out, &out->v[i]);
			continue;
		}
		out->v[k++] = out->v[i];
	}
	out->n = k;
	return k;
}

int mpdc_songs(const char *expr, unsigned window, struct items *out)
{
	return songs_of(&expr, 1, window, out, cmp_album_order);
}

int mpdc_songs_any(const char *const *exprs, int n_exprs, struct items *out)
{
	return songs_of(exprs, n_exprs, 0, out, cmp_album_order);
}

static bool item_from_db(struct items *it, struct item *x, const struct mpddb_song *s)
{
	memset(x, 0, sizeof(*x));
	x->uri = item_str(it, s->uri);
	if (s->title) {
		x->title = item_str(it, s->title);
		if (!x->title) {
			item_free(it, x);
			memset(x, 0, sizeof(*x));
			return false;
		}
	}
	x->artist = item_shared(it, s->artist);
	x->album = item_shared(it, s->album);
	x->albumartist = item_shared(it, s->albumartist);
	if (!x->uri || !x->artist || !x->album || !x->albumartist) {
		item_free(it, x);
		memset(x, 0, sizeof(*x));
		return false;
	}
	x->year = s->date ? year_of(s->date) : 0;
	x->dur_ms = s->dur_ms;
	x->added = s->added;
	x->id = 0;
	x->disc = s->disc ? atoi(s->disc) : 0;
	x->track = s->track ? atoi(s->track) : 0;
	return true;
}

static void item_swap(struct item *a, struct item *b)
{
	struct item t = *a;

	*a = *b;
	*b = t;
}

static void heap_up(struct item *v, int i)
{
	for (; i && v[(i - 1) / 2].added > v[i].added; i = (i - 1) / 2)
		item_swap(&v[(i - 1) / 2], &v[i]);
}

static void heap_down(struct item *v, int n, int i)
{
	for (;;) {
		int m = i, l = 2 * i + 1, r = l + 1;
		if (l < n && v[l].added < v[m].added)
			m = l;
		if (r < n && v[r].added < v[m].added)
			m = r;
		if (m == i)
			return;
		item_swap(&v[m], &v[i]);
		i = m;
	}
}

struct scan {
	struct items *out;
	bool (*keep)(const struct mpddb_song *s);
	int newest;
	bool oom;
};

static void scan_song(void *ctx, const struct mpddb_song *s)
{
	struct scan *sc = ctx;
	struct items *it = sc->out;

	if (sc->oom || (sc->keep && !sc->keep(s)))
		return;
	if (!sc->newest || it->n < sc->newest) {
		struct item *x = items_grow(it);
		if (!x) {
			sc->oom = true;
			return;
		}
		if (!item_from_db(it, x, s)) {
			it->n--;
			sc->oom = true;
			return;
		}
		if (sc->newest)
			heap_up(it->v, it->n - 1);
	} else if (s->added > it->v[0].added) {
		struct item tmp;
		if (!item_from_db(it, &tmp, s)) {
			sc->oom = true;
			return;
		}
		item_free(it, &it->v[0]);
		it->v[0] = tmp;
		heap_down(it->v, it->n, 0);
	}
}

static int scan_db(bool (*keep)(const struct mpddb_song *), int newest, struct items *out)
{
	struct scan sc = { out, keep, newest, false };
	FILE *f = fopen(disc_data_path("mpd/database"), "r");
	int n = -1;

	if (newest) {
		memset(out, 0, sizeof(*out));
	} else if (!items_pooled(out)) {
		if (f)
			fclose(f);
		return -1;
	}
	if (f) {
		n = mpddb_read(f, scan_song, &sc);
		fclose(f);
	}
	if (n < 0 || sc.oom) {
		items_free(out);
		return -1;
	}
	return out->n;
}

int mpdc_db_songs(bool (*keep)(const struct mpddb_song *s), struct items *out)
{
	int n = scan_db(keep, 0, out);

	if (n > 1)
		qsort(out->v, n, sizeof(struct item), cmp_album_order);
	return n;
}

static int cmp_added_desc(const void *a, const void *b)
{
	const struct item *x = a, *y = b;

	if (x->added != y->added)
		return x->added > y->added ? -1 : 1;
	return uri_cmp(x, y);
}

static int recent_from_mpd(int newest, struct items *out)
{
	struct mpd_connection *c = mpdc();
	struct mpd_song *s;
	unsigned start = 0;

	memset(out, 0, sizeof(*out));
	if (!c)
		return -1;
	for (;;) {
		unsigned end = start + PAGE, got = 0;
		bool ok = true;
		if (!mpd_search_db_songs(c, true))
			break;
		mpd_search_add_expression(c, "(added-since \"1\")");
		mpd_search_add_window(c, start, end);
		if (!mpd_search_commit(c))
			break;
		while ((s = mpd_recv_song(c))) {
			if (ok) {
				long added = (long)mpd_song_get_added(s);
				if (newest <= 0 || out->n < newest) {
					ok = items_add(out, s);
					if (ok && newest > 0)
						heap_up(out->v, out->n - 1);
				} else if (added > out->v[0].added) {
					if ((ok = items_add(out, s))) {
						item_free(out, &out->v[0]);
						out->v[0] = out->v[--out->n];
						heap_down(out->v, out->n, 0);
					}
				}
			}
			mpd_song_free(s);
			got++;
		}
		if (mpd_connection_get_error(c) != MPD_ERROR_SUCCESS || !ok) {
			mpdc_check("find");
			items_free(out);
			return -1;
		}
		if (got < end - start)
			return out->n;
		start = end;
	}
	mpdc_check("find");
	items_free(out);
	return -1;
}

int mpdc_recent_songs(int newest, struct items *out)
{
	int n = scan_db(NULL, newest, out);

	if (n < 0)
		n = recent_from_mpd(newest, out);
	if (n > 1)
		qsort(out->v, n, sizeof(struct item), cmp_added_desc);
	return n;
}

int mpdc_all_songs(struct items *out)
{
	int n = scan_db(NULL, 0, out);

	if (n < 0)
		return songs_of((const char *const[]){ "(base \"\")" }, 1, 0, out, cmp_title_order);
	if (n > 1)
		qsort(out->v, n, sizeof(struct item), cmp_title_order);
	return n;
}

#define FIND_MAX 64

struct wanted {
	const char *uri;
	int i;
};

static struct wanted *wanted;
static int n_wanted;

static int cmp_wanted(const void *a, const void *b)
{
	return strcmp(((const struct wanted *)a)->uri, ((const struct wanted *)b)->uri);
}

static bool is_wanted(const struct mpddb_song *s)
{
	const struct wanted key = { s->uri, 0 };

	return bsearch(&key, wanted, n_wanted, sizeof(*wanted), cmp_wanted) != NULL;
}

/* One pass over the database file instead of a lookup per song. */
static int scan_uris(const char *const *uris, int n, struct items *out)
{
	struct item *v = calloc((size_t)n, sizeof(*v));
	int k = 0, found = -1;

	wanted = malloc((size_t)n * sizeof(*wanted));
	if (v && wanted) {
		for (int i = 0; i < n; i++)
			wanted[i] = (struct wanted){ uris[i], i };
		n_wanted = n;
		qsort(wanted, n, sizeof(*wanted), cmp_wanted);
		found = scan_db(is_wanted, 0, out);
	}
	if (found >= 0) {
		for (int i = 0; i < out->n; i++) {
			const struct wanted key = { out->v[i].uri, 0 };
			const struct wanted *w = bsearch(&key, wanted, n_wanted, sizeof(*wanted), cmp_wanted);
			v[w->i] = out->v[i];
		}
		for (int i = 0; i < n; i++)
			if (v[i].uri)
				out->v[k++] = v[i];
		out->n = found = k;
	}
	free(wanted);
	wanted = NULL;
	free(v);
	return found;
}

static int find_uris(const char *const *uris, int n, struct items *out)
{
	struct mpd_connection *c = mpdc();
	struct mpd_song *s;
	bool ok = true;

	if (!items_pooled(out))
		return -1;
	for (int i = 0; c && ok && i < n; i += BATCH) {
		mpd_command_list_begin(c, false);
		for (int j = i; j < n && j < i + BATCH; j++) {
			char q[2100], expr[2120];
			if (!filter_quote(q, sizeof(q), uris[j]))
				continue;
			snprintf(expr, sizeof(expr), "(file == %s)", q);
			mpd_search_db_songs(c, true);
			mpd_search_add_expression(c, expr);
			mpd_search_commit(c);
		}
		mpd_command_list_end(c);
		while ((s = mpd_recv_song(c))) {
			if (ok)
				ok = items_add(out, s);
			mpd_song_free(s);
		}
		if (!mpd_response_finish(c))
			ok = false;
	}
	if (!c || !mpdc_check("find") || !ok) {
		items_free(out);
		return -1;
	}
	return out->n;
}

/* The songs for uris, in that order; ones the database does not have are left out. */
int mpdc_songs_by_uri(const char *const *uris, int n, struct items *out)
{
	int found;

	memset(out, 0, sizeof(*out));
	if (!n)
		return 0;
	if (n > FIND_MAX && (found = scan_uris(uris, n, out)) >= 0)
		return found;
	return find_uris(uris, n, out);
}

int mpdc_queue_len(void)
{
	struct mpd_connection *c = mpdc();
	struct mpd_status *s;
	int n;

	if (!c || !(s = mpd_run_status(c)))
		return mpdc_check("status"), -1;
	n = (int)mpd_status_get_queue_length(s);
	mpd_status_free(s);
	return n;
}

static bool add_all(void)
{
	if (mpdc())
		mpd_run_add(cmd, "");
	return done("add", "add the songs");
}

int mpdc_append_all(void)
{
	int before = mpdc_queue_len(), after;

	if (before < 0)
		return toast_failure("add to the queue"), -1;
	if (!add_all())
		return -1;
	after = mpdc_queue_len();
	if (after < 0)
		return toast_failure("add to the queue"), -1;
	return after - before;
}

int mpdc_play_all(const char *o)
{
	int n;

	if (is_local_origin(o) && !need_card())
		return -1;
	if (!mpdc_queue_clear() || !add_all())
		return -1;
	if ((n = mpdc_queue_len()) <= 0) {
		if (n < 0)
			toast_failure("start playback");
		return n;
	}
	mpdc_set_origin(o);
	return start_play(-1, "start playback") ? n : -1;
}

bool mpdc_stats(unsigned *songs, unsigned *albums, unsigned *artists, unsigned long *db_update, unsigned long *play_time)
{
	struct mpd_connection *c = mpdc();
	struct mpd_stats *s;

	if (!c || !(s = mpd_run_stats(c)))
		return mpdc_check("stats");
	*songs = mpd_stats_get_number_of_songs(s);
	*albums = mpd_stats_get_number_of_albums(s);
	*artists = mpd_stats_get_number_of_artists(s);
	*db_update = mpd_stats_get_db_update_time(s);
	*play_time = mpd_stats_get_db_play_time(s);
	mpd_stats_free(s);
	return true;
}

#define STREAM_HT_BITS 14
#define STREAM_HT_CAP (1u << STREAM_HT_BITS)
#define STREAM_HT_MASK (STREAM_HT_CAP - 1u)

struct stream_ht_slot {
	uint64_t hash;
	uint16_t count;
	int16_t year;
	uint8_t used;
};

struct stream_db_ctx {
	struct stream_ht_slot *ht;
	mpdc_album_cb cb;
	void *ctx;
	int min_tracks;
	int emitted;
	unsigned seen;
	bool cancelled;
};

static uint64_t fnv1a_album_key(const char *album, const char *artist)
{
	uint64_t h = 14695981039346656037ULL;

	for (const unsigned char *p = (const unsigned char *)album; *p; p++)
		h = (h ^ *p) * 1099511628211ULL;
	h = (h ^ 0xffU) * 1099511628211ULL;
	for (const unsigned char *p = (const unsigned char *)artist; *p; p++)
		h = (h ^ *p) * 1099511628211ULL;
	return h ? h : 1ULL;
}

static void stream_db_song(void *vctx, const struct mpddb_song *s)
{
	struct stream_db_ctx *sc = vctx;
	const char *aa;
	uint64_t h;
	uint32_t idx;
	int y;

	if (sc->cancelled || !s->album || !s->album[0])
		return;
	if ((++sc->seen & 511u) == 0)
		sysc_alive();
	aa = s->albumartist ? s->albumartist : "";
	h = fnv1a_album_key(s->album, aa);
	idx = (uint32_t)h & STREAM_HT_MASK;
	for (uint32_t probe = 0; probe < STREAM_HT_CAP; probe++) {
		struct stream_ht_slot *slot = &sc->ht[(idx + probe) & STREAM_HT_MASK];
		if (!slot->used) {
			slot->used = 1;
			slot->hash = h;
			slot->count = 1;
			y = s->date ? year_of(s->date) : 0;
			slot->year = (y > 0 && y < 32767) ? (int16_t)y : 0;
			if (sc->min_tracks <= 1) {
				struct mpdc_album_entry e = { s->album, aa, slot->year, 1, s->uri };
				sc->emitted++;
				if (!sc->cb(&e, sc->ctx))
					sc->cancelled = true;
			}
			return;
		}
		if (slot->hash == h) {
			if (!slot->year && s->date) {
				y = year_of(s->date);
				if (y > 0 && y < 32767)
					slot->year = (int16_t)y;
			}
			if (slot->count < UINT16_MAX)
				slot->count++;
			if ((int)slot->count == sc->min_tracks) {
				struct mpdc_album_entry e = { s->album, aa, slot->year, slot->count, s->uri };
				sc->emitted++;
				if (!sc->cb(&e, sc->ctx))
					sc->cancelled = true;
			}
			return;
		}
	}
}

static int stream_albums_from_db(int min_tracks, mpdc_album_cb cb, void *ctx)
{
	FILE *f = fopen(disc_data_path("mpd/database"), "r");
	struct stream_ht_slot *ht;
	struct stream_db_ctx sc;
	int n;

	if (!f)
		return -1;
	ht = calloc(STREAM_HT_CAP, sizeof(*ht));
	if (!ht) {
		fclose(f);
		return -1;
	}
	sc = (struct stream_db_ctx){ .ht = ht, .cb = cb, .ctx = ctx, .min_tracks = min_tracks > 0 ? min_tracks : 1 };
	n = mpddb_read(f, stream_db_song, &sc);
	fclose(f);
	free(ht);
	return n < 0 ? -1 : sc.emitted;
}

int mpdc_stream_albums(const char *expr, int min_tracks, mpdc_album_cb cb, void *ctx)
{
	struct mpd_connection *c;
	struct mpd_pair *p;
	char artist[512] = "", prev_album[512] = "", prev_artist[512] = "";
	int year = 0, emitted = 0;
	unsigned pairs = 0;

	if (!cb)
		return -1;
	if (!expr && min_tracks > 1) {
		int r = stream_albums_from_db(min_tracks, cb, ctx);
		if (r >= 0)
			return r;
	}
	c = mpdc();
	if (!c || !mpd_search_db_tags(c, MPD_TAG_ALBUM)) {
		mpdc_check("list");
		return -1;
	}
	if (expr && expr[0])
		mpd_search_add_expression(c, expr);
	mpd_search_add_group_tag(c, MPD_TAG_DATE);
	mpd_search_add_group_tag(c, MPD_TAG_ALBUM_ARTIST);
	if (!mpd_search_commit(c)) {
		mpdc_check("list");
		return -1;
	}
	while ((p = mpd_recv_pair(c))) {
		if ((++pairs & 511u) == 0)
			sysc_alive();
		if (!strcasecmp(p->name, "AlbumArtist")) {
			snprintf(artist, sizeof(artist), "%s", p->value);
			year = 0;
		} else if (!strcasecmp(p->name, "Date")) {
			year = year_of(p->value);
		} else if (!strcasecmp(p->name, "Album") && p->value[0]) {
			if (strcmp(p->value, prev_album) || strcmp(artist, prev_artist)) {
				struct mpdc_album_entry e = { p->value, artist, year, 0, NULL };
				snprintf(prev_album, sizeof(prev_album), "%s", p->value);
				snprintf(prev_artist, sizeof(prev_artist), "%s", artist);
				emitted++;
				if (!cb(&e, ctx)) {
					mpd_return_pair(c, p);
					/* Abort cleanly on early exit so we do not block draining a huge response. */
					mpd_connection_free(c);
					cmd = NULL;
					return emitted;
				}
			}
		}
		mpd_return_pair(c, p);
	}
	if (mpd_connection_get_error(c) != MPD_ERROR_SUCCESS) {
		mpdc_check("list");
		return -1;
	}
	return emitted;
}
