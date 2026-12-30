/* Favorites, play history and audiobook bookmarks, kept in sorane.state. */
#include "mpdc.h"
#include "ui.h"
#include "lang.h"

#include <disc/paths.h>
#include <disc/settings.h>
#include <errno.h>
#include <sorane/store.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#define TICK_MS 500
#define SAVE_MS 10000
#define COUNT_MS 30000
#define BOOK_MS (20u * 60 * 1000)
#define BOOK_SKIP_MS 5000

static sor_store *store;
static unsigned gen;
static int64_t saved_at, last_stamp;

static struct {
	char uri[1024];
	int id;
	unsigned total, pos, heard;
	int64_t at;
	bool playing, counted, asking;
} now_playing;

static char ask_uri[1024], no_ask[1024];
static uint32_t ask_pos;

/* The device clock may be unset, so never let a newer entry sort before an older one. */
static int64_t stamp(void)
{
	int64_t t = time(NULL);

	last_stamp = t > last_stamp ? t : last_stamp + 1;
	return last_stamp;
}

static bool in_library(const char *uri)
{
	return uri[0] && uri[0] != '/' && !strstr(uri, "://");
}

void favs_save(void)
{
	int rc;

	if (!store || !sor_store_is_dirty(store))
		return;
	saved_at = mono_ms();
	rc = sor_store_save(store, disc_data_path("sorane.state"));
	if (rc)
		fprintf(stderr, "discui: could not save sorane.state (%d: %s)\n", rc, strerror(errno));
}

static void backup_aside(const char *path, const char *tag)
{
	char dst[300];
	int n = snprintf(dst, sizeof(dst), "%s.%s", path, tag);

	if (n < 0 || (size_t)n >= sizeof(dst))
		return;
	for (int i = 1; i < 1000 && !access(dst, F_OK); i++) {
		n = snprintf(dst, sizeof(dst), "%s.%s.%d", path, tag, i);
		if (n < 0 || (size_t)n >= sizeof(dst))
			return;
	}
	if (!access(dst, F_OK)) {
		fprintf(stderr, "discui: backup slots full for %s\n", path);
		return;
	}
	fprintf(stderr, "discui: keeping %s as %s\n", path, dst);
	if (rename(path, dst))
		perror(dst);
}

static void load(void)
{
	char path[256], tag[32];
	struct sor_store_parse_stats st = { 0 };
	const struct sor_hist_entry *h;
	int rc;

	snprintf(path, sizeof(path), "%s", disc_data_path("sorane.state"));
	rc = sor_store_load(store, path, &st);
	if (rc == -SOR_ERR_NOT_FOUND)
		return;
	if (rc == -SOR_ERR_IO || rc == -SOR_ERR_NO_MEMORY) {
		fprintf(stderr, "discui: could not load %s (%d)\n", path, rc);
		return;
	}
	if (rc == -SOR_ERR_STALE_VERSION) {
		snprintf(tag, sizeof(tag), "v%u", st.version);
		backup_aside(path, tag);
		return;
	}
	if (rc || !st.header_found || st.malformed_lines) {
		backup_aside(path, "bad");
		if (!rc && st.loaded_records) {
			int wrc = sor_store_save(store, path);
			if (wrc)
				fprintf(stderr, "discui: could not rewrite %s (%d)\n", path, wrc);
		}
	}
	if (sor_store_hist_recent(store, &h, 1))
		last_stamp = h->last_played;
	for (size_t i = 0; i < sor_store_fav_count(store); i++)
		if (sor_store_fav_at(store, i)->added_at > last_stamp)
			last_stamp = sor_store_fav_at(store, i)->added_at;
	for (size_t i = 0; i < sor_store_bookmark_count(store); i++)
		if (sor_store_bookmark_at(store, i)->updated_at > last_stamp)
			last_stamp = sor_store_bookmark_at(store, i)->updated_at;
}

unsigned favs_gen(void)
{
	return gen;
}

bool favs_has(const char *uri)
{
	return sor_store_fav_has(store, uri);
}

const char *favs_label(const char *uri)
{
	return favs_has(uri) ? "Remove from favorites" : "Add to favorites";
}

void favs_toggle(const char *uri)
{
	bool on = false;

	if (!in_library(uri) && !favs_has(uri)) {
		ui_toast("Song not in library yet");
		return;
	}
	if (sor_store_fav_toggle(store, uri, stamp(), &on)) {
		ui_toast("Favorites are full");
		return;
	}
	gen++;
	ui_toast(on ? "Added to favorites" : "Removed from favorites");
}

static int cmp_bookmark(const void *a, const void *b)
{
	const struct sor_bookmark_entry *x = *(const struct sor_bookmark_entry *const *)a,
					*y = *(const struct sor_bookmark_entry *const *)b;

	return x->updated_at > y->updated_at ? -1 : x->updated_at < y->updated_at ? 1 : strcmp(x->uri, y->uri);
}

int favs_books(void)
{
	return (int)sor_store_bookmark_count(store);
}

/* The returned strings are borrowed from the store and last until it next changes. */
int favs_uris(enum favs_list list, const char ***out)
{
	size_t n = list == FAVS_FAVORITES ? sor_store_fav_count(store) : list == FAVS_BOOKS ? sor_store_bookmark_count(store) :
											     sor_store_hist_count(store);
	const char **v = calloc(n + 1, sizeof(*v));
	const void **e = calloc(n + 1, sizeof(*e));

	*out = v;
	if (!v || !e) {
		free(e);
		return 0;
	}
	if (list == FAVS_FAVORITES) {
		for (size_t i = 0; i < n; i++)
			v[i] = sor_store_fav_at(store, n - 1 - i)->uri;
	} else if (list == FAVS_BOOKS) {
		const struct sor_bookmark_entry **b = (const struct sor_bookmark_entry **)e;
		for (size_t i = 0; i < n; i++)
			b[i] = sor_store_bookmark_at(store, i);
		qsort(b, n, sizeof(*b), cmp_bookmark);
		for (size_t i = 0; i < n; i++)
			v[i] = b[i]->uri;
	} else {
		const struct sor_hist_entry **h = (const struct sor_hist_entry **)e;
		n = list == FAVS_RECENT ? sor_store_hist_recent(store, h, n) : sor_store_hist_most_played(store, h, n);
		for (size_t i = 0; i < n; i++)
			v[i] = h[i]->uri;
	}
	free(e);
	return (int)n;
}

uint32_t favs_position(const char *uri)
{
	uint32_t pos = 0;

	sor_store_bookmark_get(store, uri, &pos, NULL);
	return pos;
}

void favs_forget(const char *uri)
{
	if (sor_store_bookmark_clear(store, uri))
		gen++;
}

/* The caller seeks to the bookmark itself, so don't ask when uri starts. */
void favs_resuming(const char *uri)
{
	snprintf(no_ask, sizeof(no_ask), "%s", uri);
}

void favs_history_clear(void)
{
	sor_store_hist_clear(store);
	gen++;
}

static bool is_book(const char *uri, unsigned total)
{
	const char *p = uri, *slash;

	if (!in_library(uri))
		return false;
	for (; (slash = strchr(p, '/')); p = slash + 1)
		if (slash - p == 10 && !strncasecmp(p, "audiobooks", 10))
			return true;
	return total > BOOK_MS;
}

static unsigned end_margin(unsigned total)
{
	unsigned m = total / 10;

	return m < 1500 ? 1500 : m > 10000 ? 10000 : m;
}

static void bookmark(unsigned pos)
{
	const char *uri = now_playing.uri;
	unsigned total = now_playing.total, skip = total / 10 < BOOK_SKIP_MS ? total / 10 : BOOK_SKIP_MS;
	uint32_t old = 0;
	bool have;

	if (now_playing.asking || !total || !is_book(uri, total) || pos < skip || pos + end_margin(total) >= total)
		return;
	have = sor_store_bookmark_get(store, uri, &old, NULL);
	if (have && old == pos)
		return;
	if (!sor_store_bookmark_set(store, uri, pos, stamp()) && !have)
		gen++;
}

static void answered(int idx, void *ctx)
{
	(void)ctx;
	if (strcmp(ask_uri, now_playing.uri))
		return;
	now_playing.asking = false;
	if (idx)
		mpdc_seek_ms(ask_pos);
	else
		favs_forget(ask_uri);
}

void ui_play_next(const char *uri)
{
	ui_toast(mpdc_play_next(uri) ? "Playing next" : "Could not add to queue");
}

static void start(unsigned pos)
{
	char text[64], t[16];

	snprintf(now_playing.uri, sizeof(now_playing.uri), "%s", app.mpd.cur.uri);
	now_playing.id = app.mpd.song_id;
	now_playing.heard = 0;
	now_playing.counted = now_playing.asking = false;
	if (strcmp(no_ask, now_playing.uri) && pos < BOOK_SKIP_MS && sor_store_bookmark_get(store, now_playing.uri, &ask_pos, NULL)) {
		now_playing.asking = true;
		snprintf(ask_uri, sizeof(ask_uri), "%s", now_playing.uri);
		snprintf(text, sizeof(text), tr("Resume from %s?"), fmt_time(t, sizeof(t), ask_pos));
		ui_choice(text, "Start over", "Resume", answered, NULL);
	}
	no_ask[0] = 0;
}

static void tick(void)
{
	int64_t now = mono_ms();
	unsigned dt = now - now_playing.at > 10000 ? 10000 : (unsigned)(now - now_playing.at);
	bool active = app.mpd.connected && (app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE) && app.mpd.cur.uri[0];
	unsigned pos = active ? mpd_elapsed_now() : 0, reached, total = now_playing.total;
	bool same, looped;

	now_playing.at = now;
	reached = now_playing.pos + (now_playing.playing ? dt : 0);
	if (total && reached > total)
		reached = total;
	if (now_playing.uri[0]) {
		if (now_playing.playing)
			now_playing.heard += dt;
		if (!now_playing.counted && now_playing.heard >= (total && total / 2 < COUNT_MS ? total / 2 : COUNT_MS)) {
			now_playing.counted = true;
			if (set_get_bool("lib.history") && in_library(now_playing.uri) &&
			    !sor_store_hist_record(store, now_playing.uri, stamp()))
				gen++;
		}
		/* Ignoring the resume question and listening on counts as starting over. */
		if (now_playing.heard >= COUNT_MS)
			now_playing.asking = false;
	}
	same = active && app.mpd.song_id == now_playing.id && !strcmp(app.mpd.cur.uri, now_playing.uri);
	/* Repeating one song keeps its id: it wrapped if the old position was about to end. */
	looped = same && total && pos < now_playing.pos && pos < 3000 && reached + 1500 >= total;
	if (now_playing.uri[0] && (!same || looped)) {
		if (total && reached + end_margin(total) >= total && is_book(now_playing.uri, total))
			favs_forget(now_playing.uri);
		now_playing.uri[0] = 0;
	}
	now_playing.playing = active && app.mpd.state == PS_PLAY;
	if (!active)
		return;
	now_playing.total = app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;
	if (!now_playing.uri[0])
		start(pos);
	now_playing.pos = pos;
	bookmark(pos);
}

static void tick_cb(lv_timer_t *t)
{
	(void)t;
	tick();
	if (mono_ms() - saved_at >= SAVE_MS)
		favs_save();
}

static void on_event(uint32_t evs, void *ctx)
{
	(void)evs;
	(void)ctx;
	tick();
}

void favs_init(void)
{
	store = sor_store_new(NULL);
	if (!store)
		exit(1);
	load();
	saved_at = now_playing.at = mono_ms();
	lv_timer_create(tick_cb, TICK_MS, NULL);
	app_listen(lv_layer_top(), EV_SONG | EV_STATUS, on_event, NULL);
}
