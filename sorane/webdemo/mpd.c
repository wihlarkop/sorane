/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "mpdc.h"
#include "ui.h"
#include "webdemo.h"

#include <disc/mpddb.h>
#include <disc/paths.h>
#include <disc/settings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static const struct {
	const char *artist, *album, *genre, *date, *folder;
} releases[] = {
	{ "Aster of Tin", "Blueprint for Rain", "Ambient", "2024", "rain" },
	{ "Rivulet Atlas", "Paper Satellites", "Electronic", "2025", "satellites" },
	{ "The Silt Cartographers", "An Hour Inland", "Instrumental", "2026", "inland" },
};

static const struct {
	const char *uri, *title;
	int release, number;
	unsigned seconds;
} tracks[] = {
	{ "rain/01-window.flac", "A Window Made of Mist", 0, 1, 128 },
	{ "rain/02-lantern.flac", "Lanterns Under Glass", 0, 2, 151 },
	{ "satellites/01-orbit.flac", "A Borrowed Orbit", 1, 1, 132 },
	{ "satellites/02-static.flac", "Static in the Orchard", 1, 2, 163 },
	{ "inland/01-ford.flac", "Map of a Quiet Ford", 2, 1, 177 },
	{ "inland/02-silt.flac", "Silt Letters", 2, 2, 143 },
};

enum { N_TRACKS = sizeof(tracks) / sizeof(*tracks), N_RELEASES = sizeof(releases) / sizeof(*releases),
	MAX_QUEUE = 128, MAX_PLAYLISTS = 12 };

struct entry { int track, id; };
struct playlist {
	char name[128];
	int tracks[MAX_QUEUE], len;
};

static struct entry queue[MAX_QUEUE];
static struct playlist playlists[MAX_PLAYLISTS];
static int n_playlists, next_id, playing = -1;
static uint32_t pending;
static char origin[256], loaded[128];

int webdemo_track_index(const char *uri)
{
	for (int i = 0; uri && i < N_TRACKS; i++)
		if (!strcmp(uri, tracks[i].uri))
			return i;
	return -1;
}

static int by_id(int id)
{
	for (int i = 0; i < app.mpd.queue_len; i++)
		if (queue[i].id == id)
			return i;
	return -1;
}

static void choose(int pos, enum ps state)
{
	struct song *s = &app.mpd.cur;
	int track = pos < 0 ? -1 : queue[pos].track;

	playing = pos;
	app.mpd.song_pos = pos;
	app.mpd.song_id = pos < 0 ? -1 : queue[pos].id;
	app.mpd.state = state;
	app.mpd.total_ms = track < 0 ? 0 : tracks[track].seconds * 1000;
	app.mpd.elapsed_ms = 0;
	app.mpd.elapsed_at = mono_ms();
	memset(s, 0, sizeof(*s));
	s->pos = pos;
	s->id = app.mpd.song_id;
	s->duration_ms = app.mpd.total_ms;
	if (track >= 0) {
		int r = tracks[track].release;
		snprintf(s->uri, sizeof(s->uri), "%s", tracks[track].uri);
		snprintf(s->title, sizeof(s->title), "%s", tracks[track].title);
		snprintf(s->artist, sizeof(s->artist), "%s", releases[r].artist);
		snprintf(s->albumartist, sizeof(s->albumartist), "%s", releases[r].artist);
		snprintf(s->album, sizeof(s->album), "%s", releases[r].album);
		snprintf(s->genre, sizeof(s->genre), "%s", releases[r].genre);
		snprintf(s->date, sizeof(s->date), "%s", releases[r].date);
		snprintf(s->track, sizeof(s->track), "%d", tracks[track].number);
		strcpy(s->disc, "1");
		app.mpd.rate = r == 2 ? 96000 : 44100;
		app.mpd.bits = r == 2 ? 24 : 16;
		app.mpd.channels = 2;
	}
	pending |= EV_SONG | EV_STATUS;
}

static void queue_changed(void)
{
	app.mpd.queue_version++;
	pending |= EV_QUEUE;
}

static bool play_order(const char *value)
{
	return value && !strcmp(set_get("play.order"), value);
}

static void play_at_end(void)
{
	if (app.mpd.single && app.mpd.repeat) {
		choose(playing, PS_PLAY);
	} else if (app.mpd.single || (playing == app.mpd.queue_len - 1 && !app.mpd.repeat)) {
		app.mpd.state = PS_PAUSE;
		app.mpd.elapsed_ms = app.mpd.total_ms;
		pending |= EV_STATUS;
	} else {
		mpdc_next();
	}
}

void webdemo_mpd_tick(void)
{
	if (app.mpd.state == PS_PLAY && mpd_elapsed_now() >= app.mpd.total_ms)
		play_at_end();
	uint32_t events = pending;
	pending = 0;
	if (events & EV_SONG) {
		cover_request(app.mpd.cur.uri);
		lyrics_request(&app.mpd.cur);
	}
	if (events)
		app_notify(events);
}

void mpdc_init(void)
{
	char path[256];
	char *initial[N_TRACKS];

	for (int i = 0; i < N_RELEASES; i++) {
		snprintf(path, sizeof(path), "%s/%s", disc_music_root(), releases[i].folder);
		mkdir(path, 0755);
	}
	for (int i = 0; i < N_TRACKS; i++) {
		snprintf(path, sizeof(path), "%s/%s", disc_music_root(), tracks[i].uri);
		FILE *f = fopen(path, "wb");
		if (f)
			fclose(f); /* Folder entries only. The demo contains no audio data. */
		initial[i] = (char *)tracks[i].uri;
	}
	app.mpd.connected = true;
	mpdc_set_order(set_get("play.order"));
	mpdc_playlist_create("Window Seat", initial, 2);
	mpdc_play_uris(initial, N_TRACKS, 0, "library");
}

bool mpdc_toggle(void)
{
	if (playing < 0)
		return mpdc_play_pos(0);
	app.mpd.elapsed_ms = mpd_elapsed_now();
	app.mpd.elapsed_at = mono_ms();
	app.mpd.state = app.mpd.state == PS_PLAY ? PS_PAUSE : PS_PLAY;
	if (app.mpd.state == PS_PLAY && app.mpd.elapsed_ms == app.mpd.total_ms)
		app.mpd.elapsed_ms = 0;
	pending |= EV_STATUS;
	return true;
}

bool mpdc_play_pos(int pos)
{
	if (pos < 0 || pos >= app.mpd.queue_len)
		return false;
	choose(pos, PS_PLAY);
	return true;
}

bool mpdc_next(void)
{
	int n = app.mpd.queue_len;
	if (!n)
		return false;
	if (app.mpd.random && n > 1 && playing >= 0)
		return mpdc_play_pos((playing + 1 + rand() % (n - 1)) % n);
	return mpdc_play_pos((playing + 1) % n);
}

bool mpdc_prev(void)
{
	return mpdc_play_pos(playing > 0 ? playing - 1 : 0);
}

bool mpdc_seek_ms(unsigned ms)
{
	if (playing < 0)
		return false;
	app.mpd.elapsed_ms = ms < app.mpd.total_ms ? ms : app.mpd.total_ms;
	app.mpd.elapsed_at = mono_ms();
	pending |= EV_STATUS;
	return true;
}

bool mpdc_set_order(const char *order)
{
	if (set_put("play.order", order))
		return false;
	app.mpd.random = play_order("random");
	app.mpd.single = play_order("single") || play_order("once");
	app.mpd.repeat = play_order("seq") || app.mpd.random || play_order("single");
	webdemo_save_settings();
	pending |= EV_OPTIONS;
	return true;
}

const char *mpdc_order(void) { return set_get("play.order"); }
void mpdc_refresh(void) { pending |= EV_STATUS | EV_QUEUE | EV_OPTIONS; }

static int collect(int *dest, int cap, char *const *uris, int n)
{
	int count = 0;
	for (int i = 0; i < n && count < cap; i++) {
		int t = webdemo_track_index(uris[i]);
		if (t >= 0)
			dest[count++] = t;
	}
	return count;
}

int mpdc_append_uris(char *const *uris, int n)
{
	int ids[MAX_QUEUE], len = app.mpd.queue_len;
	int added = collect(ids, MAX_QUEUE - len, uris, n);
	for (int i = 0; i < added; i++)
		queue[len + i] = (struct entry){ ids[i], ++next_id };
	app.mpd.queue_len += added;
	if (added)
		queue_changed();
	return added;
}

unsigned mpdc_set_origin(const char *name)
{
	char copy[sizeof(origin)];
	snprintf(copy, sizeof(copy), "%s", name ? name : "");
	strcpy(origin, copy);
	return app.mpd.queue_version;
}

const char *mpdc_queue_origin(void) { return origin; }
const char *app_loaded_playlist(void) { return loaded; }

int mpdc_play_uris(char *const *uris, int n, int start, const char *name)
{
	int ids[MAX_QUEUE], count = collect(ids, MAX_QUEUE, uris, n);
	if (!count)
		return 0;
	for (int i = 0; i < count; i++)
		queue[i] = (struct entry){ ids[i], ++next_id };
	app.mpd.queue_len = count;
	loaded[0] = 0;
	queue_changed();
	mpdc_set_origin(name);
	mpdc_play_pos(start >= 0 && start < count ? start : 0);
	return count;
}

bool mpdc_play_next(const char *uri)
{
	int track = webdemo_track_index(uri), pos = playing + 1, len = app.mpd.queue_len;
	if (track < 0 || len == MAX_QUEUE)
		return false;
	memmove(queue + pos + 1, queue + pos, (size_t)(len - pos) * sizeof(*queue));
	queue[pos] = (struct entry){ track, ++next_id };
	app.mpd.queue_len++;
	queue_changed();
	return true;
}

bool mpdc_queue_delete_range(int start, int end)
{
	int len = app.mpd.queue_len;
	if (start < 0 || start >= end || end > len)
		return false;
	memmove(queue + start, queue + end, (size_t)(len - end) * sizeof(*queue));
	app.mpd.queue_len -= end - start;
	if (playing >= start && playing < end) {
		int next = start < app.mpd.queue_len ? start : app.mpd.queue_len - 1;
		choose(next, next < 0 ? PS_STOP : app.mpd.state);
	} else if (playing >= end) {
		playing -= end - start;
		app.mpd.cur.pos = app.mpd.song_pos = playing;
	}
	queue_changed();
	return true;
}

bool mpdc_queue_delete(int pos) { return mpdc_queue_delete_range(pos, pos + 1); }
bool mpdc_queue_clear(void)
{
	loaded[0] = origin[0] = 0;
	return !app.mpd.queue_len || mpdc_queue_delete_range(0, app.mpd.queue_len);
}

static void move(void *array, size_t width, int from, int to)
{
	unsigned char *bytes = array, item[sizeof(struct entry)];
	memcpy(item, bytes + from * width, width);
	if (from < to)
		memmove(bytes + from * width, bytes + (from + 1) * width, (size_t)(to - from) * width);
	else if (from > to)
		memmove(bytes + (to + 1) * width, bytes + to * width, (size_t)(from - to) * width);
	memcpy(bytes + to * width, item, width);
}

static bool in_range(int pos, int n) { return pos >= 0 && pos < n; }

static void queue_reordered(void)
{
	playing = by_id(app.mpd.song_id);
	app.mpd.cur.pos = app.mpd.song_pos = playing;
	queue_changed();
}

bool mpdc_queue_move(int from, int to)
{
	if (!in_range(from, app.mpd.queue_len) || !in_range(to, app.mpd.queue_len))
		return false;
	move(queue, sizeof(*queue), from, to);
	queue_reordered();
	return true;
}

bool mpdc_queue_shuffle(void)
{
	for (int i = app.mpd.queue_len - 1; i > 0; i--)
		move(queue, sizeof(*queue), rand() % (i + 1), i);
	queue_reordered();
	return true;
}

static void item_free(struct item *s)
{
	free(s->uri);
	free(s->title);
	free(s->artist);
	free(s->album);
	free(s->albumartist);
}

void items_free(struct items *out)
{
	for (int i = 0; i < out->n; i++)
		item_free(&out->v[i]);
	free(out->v);
	*out = (struct items){ 0 };
}

static bool item_add(struct items *out, int t, int id)
{
	int r = tracks[t].release;
	if (out->n == out->cap) {
		int cap = out->cap ? out->cap * 2 : 8;
		struct item *v = realloc(out->v, (size_t)cap * sizeof(*v));
		if (!v)
			return false;
		out->v = v;
		out->cap = cap;
	}
	struct item item = {
		.uri = strdup(tracks[t].uri), .title = strdup(tracks[t].title),
		.artist = strdup(releases[r].artist), .album = strdup(releases[r].album),
		.albumartist = strdup(releases[r].artist), .dur_ms = tracks[t].seconds * 1000,
		.id = id, .disc = 1, .track = tracks[t].number, .year = atoi(releases[r].date),
		.added = 1735689600L + t * 86400L,
	};
	if (!item.uri || !item.title || !item.artist || !item.album || !item.albumartist) {
		item_free(&item);
		return false;
	}
	out->v[out->n++] = item;
	return true;
}

const char *song_label(const struct item *it, char *buf, size_t len)
{
	snprintf(buf, len, "%s", it->title ? it->title : it->uri);
	return buf;
}

const char *item_album_artist(const struct item *it) { return it->albumartist; }

static struct playlist *playlist(const char *name)
{
	for (int i = 0; i < n_playlists; i++)
		if (!strcmp(name, playlists[i].name))
			return &playlists[i];
	return NULL;
}

int mpdc_queue_len(void) { return app.mpd.queue_len; }

int mpdc_list_len(const char *name)
{
	const struct playlist *p = name ? playlist(name) : NULL;
	return name ? (p ? p->len : -1) : app.mpd.queue_len;
}

int mpdc_list_range(const char *name, unsigned start, unsigned end, struct items *out)
{
	const struct playlist *p = name ? playlist(name) : NULL;
	*out = (struct items){ 0 };
	if (name && !p)
		return -1;
	unsigned len = p ? p->len : app.mpd.queue_len;
	for (unsigned i = start; i < end && i < len; i++) {
		if (!item_add(out, p ? p->tracks[i] : queue[i].track, p ? (int)i : queue[i].id)) {
			items_free(out);
			return -1;
		}
	}
	return out->n;
}

int mpdc_queue(struct items *out) { return mpdc_list_range(NULL, 0, MAX_QUEUE, out); }
int mpdc_playlist_songs(const char *name, struct items *out) { return mpdc_list_range(name, 0, MAX_QUEUE, out); }

static bool valid_playlist_name(const char *name)
{
	return name && *name && strlen(name) < sizeof(playlists[0].name) && !playlist(name);
}

int mpdc_playlist_create(const char *name, char *const *uris, int n)
{
	if (n_playlists == MAX_PLAYLISTS || !valid_playlist_name(name))
		return -1;
	struct playlist *p = &playlists[n_playlists++];
	strcpy(p->name, name);
	p->len = collect(p->tracks, MAX_QUEUE, uris, n);
	pending |= EV_PLAYLISTS;
	return p->len;
}

int mpdc_playlist_append(const char *name, char *const *uris, int n, int requested)
{
	struct playlist *p = playlist(name);
	if (!p)
		return -1;
	int count = collect(p->tracks + p->len, MAX_QUEUE - p->len, uris, n);
	p->len += count;
	pending |= EV_PLAYLISTS;
	mpdc_append_report(count, requested);
	return count;
}

bool mpdc_playlist_delete(const char *name)
{
	struct playlist *p = playlist(name);
	if (!p)
		return false;
	if (!strcmp(loaded, name))
		loaded[0] = 0;
	memmove(p, p + 1, (size_t)(&playlists[--n_playlists] - p) * sizeof(*p));
	pending |= EV_PLAYLISTS;
	return true;
}

bool mpdc_playlist_rename(const char *from, const char *to)
{
	struct playlist *p = playlist(from);
	if (!p || !valid_playlist_name(to))
		return false;
	if (!strcmp(loaded, from))
		strcpy(loaded, to);
	strcpy(p->name, to);
	pending |= EV_PLAYLISTS;
	return true;
}

bool mpdc_playlist_remove(const char *name, int pos)
{
	struct playlist *p = playlist(name);
	if (!p || !in_range(pos, p->len))
		return false;
	memmove(p->tracks + pos, p->tracks + pos + 1, (size_t)(--p->len - pos) * sizeof(*p->tracks));
	pending |= EV_PLAYLISTS;
	return true;
}

bool mpdc_playlist_move(const char *name, int from, int to)
{
	struct playlist *p = playlist(name);
	if (!p || !in_range(from, p->len) || !in_range(to, p->len))
		return false;
	move(p->tracks, sizeof(*p->tracks), from, to);
	pending |= EV_PLAYLISTS;
	return true;
}

void mpdc_playlist_play(const char *name, int pos, const char *order, bool show_np)
{
	struct playlist *p = playlist(name);
	char *uris[MAX_QUEUE];
	if (!p || !p->len)
		return;
	for (int i = 0; i < p->len; i++)
		uris[i] = (char *)tracks[p->tracks[i]].uri;
	if (order)
		mpdc_set_order(order);
	mpdc_play_uris(uris, p->len, pos, name);
	strcpy(loaded, p->name);
	if (show_np)
		nav_open(&scr_np, NULL);
}

bool mpdc_playlist_save_queue(const char *name)
{
	char *uris[MAX_QUEUE];
	for (int i = 0; i < app.mpd.queue_len; i++)
		uris[i] = (char *)tracks[queue[i].track].uri;
	return mpdc_playlist_create(name, uris, app.mpd.queue_len) >= 0;
}

void mpdc_playlist_name_for(char *out, size_t len, const char *path)
{
	const char *base = strrchr(path, '/');
	snprintf(out, len, "%s", base ? base + 1 : path);
	char *dot = strrchr(out, '.');
	if (dot && dot != out)
		*dot = 0;
}

void mpdc_playlist_order_set(char **names, int n)
{
	int dest = 0;
	for (int i = 0; i < n && dest < n_playlists; i++) {
		struct playlist *p = playlist(names[i]);
		if (!p || p < playlists + dest)
			continue;
		struct playlist selected = *p;
		memmove(playlists + dest + 1, playlists + dest, (size_t)(p - playlists - dest) * sizeof(*p));
		playlists[dest++] = selected;
	}
	pending |= EV_PLAYLISTS;
}

static int copy_strings(char ***out, const char *const *src, int n)
{
	*out = NULL;
	if (!n)
		return 0;
	char **v = calloc((size_t)n, sizeof(*v));
	if (!v)
		return -1;
	for (int i = 0; i < n; i++) {
		v[i] = strdup(src[i]);
		if (!v[i]) {
			while (i > 0)
				free(v[--i]);
			free(v);
			return -1;
		}
	}
	*out = v;
	return n;
}

int mpdc_playlists(char ***names)
{
	const char *src[MAX_PLAYLISTS];
	for (int i = 0; i < n_playlists; i++)
		src[i] = playlists[i].name;
	return copy_strings(names, src, n_playlists);
}

bool mpdc_sort_playlist(const char *name, const char *criteria)
{
	struct playlist *p = playlist(name);
	struct items it;
	if (!p || mpdc_playlist_songs(name, &it) < 0)
		return false;
	items_sort(&it, criteria);
	for (int i = 0; i < it.n; i++)
		p->tracks[i] = webdemo_track_index(it.v[i].uri);
	items_free(&it);
	pending |= EV_PLAYLISTS;
	return true;
}

bool mpdc_sort_queue(const char *criteria)
{
	struct items it;
	if (mpdc_queue(&it) < 0)
		return false;
	items_sort(&it, criteria);
	for (int i = 0; i < it.n; i++)
		queue[i] = (struct entry){ webdemo_track_index(it.v[i].uri), it.v[i].id };
	items_free(&it);
	queue_reordered();
	return true;
}

static const char *const tag_names[] = {
	"Artist", "ArtistSort", "AlbumArtist", "AlbumArtistSort", "Composer", "ComposerSort", "Genre"
};

const char *mpd_tag_name(enum mpd_tag_type tag)
{
	return in_range(tag, sizeof(tag_names) / sizeof(*tag_names)) ? tag_names[tag] : NULL;
}

static const char *tag_value(int t, const char *tag)
{
	int r = tracks[t].release;
	if (!strcmp(tag, "Album")) return releases[r].album;
	if (!strcmp(tag, "Date")) return releases[r].date;
	if (!strcmp(tag, "Title")) return tracks[t].title;
	if (!strcmp(tag, "Genre")) return releases[r].genre;
	if (!strcmp(tag, "AudioFormat")) return r == 2 ? "96000:24:2" : "44100:16:2";
	for (unsigned i = 0; i < MPD_TAG_GENRE; i++)
		if (!strcmp(tag, tag_names[i]))
			return releases[r].artist;
	return "";
}

/* The shared UI emits conjunctions of these quoted comparisons. */
static bool matches(int t, const char *expr)
{
	const char *cur = expr;
	while (cur && *cur) {
		char tag[32], op[20], value[600];
		int consumed = 0;
		cur += strspn(cur, "() ");
		if (!*cur)
			return true;
		if (!strncmp(cur, "AND ", 4))
			cur += 4 + strspn(cur + 4, "( ");
		if (sscanf(cur, "%31s %19s \"%n", tag, op, &consumed) != 2 || !consumed)
			return false;
		cur += consumed;
		size_t len = 0;
		while (*cur && *cur != '"' && len < sizeof(value) - 1) {
			if (*cur == '\\' && cur[1])
				cur++;
			value[len++] = *cur++;
		}
		if (*cur++ != '"')
			return false;
		value[len] = 0;
		const char *actual = tag_value(t, tag);
		if (!strcmp(op, "==")) {
			if (strcmp(actual, value)) return false;
		} else if (!strcmp(op, "starts_with")) {
			if (strncmp(actual, value, len)) return false;
		} else if (!strcmp(op, "contains_ci")) {
			if (!strcasestr(actual, value)) return false;
		} else if (!strcmp(op, "=~") && !strcmp(tag, "AudioFormat")) {
			if (tracks[t].release != 2 || (strcmp(value, "96000:*:*") && strcmp(value, "*:24:*")))
				return false;
		} else {
			return false;
		}
	}
	return true;
}

static bool any(int t, const char *const *exprs, int n)
{
	for (int i = 0; i < n; i++)
		if (matches(t, exprs[i]))
			return true;
	return false;
}

int mpdc_songs_any(const char *const *exprs, int n, struct items *out)
{
	*out = (struct items){ 0 };
	for (int i = 0; i < N_TRACKS; i++)
		if (any(i, exprs, n) && !item_add(out, i, -1)) {
			items_free(out);
			return -1;
		}
	return out->n;
}

int mpdc_songs(const char *expr, unsigned window, struct items *out)
{
	/* window is a page size in MPD; only one bounded local query is needed. */
	(void)window;
	return mpdc_songs_any(&expr, 1, out);
}

int mpdc_all_songs(struct items *out) { return mpdc_songs(NULL, 0, out); }

int mpdc_db_songs(bool (*keep)(const struct mpddb_song *), struct items *out)
{
	*out = (struct items){ 0 };
	for (int i = 0; i < N_TRACKS; i++) {
		struct mpddb_song s = { .uri = tracks[i].uri, .format = tag_value(i, "AudioFormat") };
		if (keep(&s) && !item_add(out, i, -1)) {
			items_free(out);
			return -1;
		}
	}
	return out->n;
}

int mpdc_recent_songs(int newest, struct items *out)
{
	*out = (struct items){ 0 };
	for (int t = N_TRACKS - 1; t >= 0 && out->n < newest; t--)
		if (!item_add(out, t, -1)) {
			items_free(out);
			return -1;
		}
	return out->n;
}

int mpdc_songs_by_uri(const char *const *uris, int n, struct items *out)
{
	*out = (struct items){ 0 };
	for (int i = 0; i < n && out->n < MAX_QUEUE; i++) {
		int t = webdemo_track_index(uris[i]);
		if (t >= 0 && !item_add(out, t, -1)) {
			items_free(out);
			return -1;
		}
	}
	return out->n;
}

void names_free(struct names *names)
{
	for (int i = 0; i < names->n; i++) {
		free(names->v[i]);
		if (names->key) free(names->key[i]);
	}
	free(names->v);
	free(names->key);
	*names = (struct names){ 0 };
}

int mpdc_list_tag(enum mpd_tag_type tag, enum mpd_tag_type sort_tag, const char *expr, struct names *out)
{
	const char *values[N_TRACKS], *name = mpd_tag_name(tag);
	int count = 0;
	(void)sort_tag;
	*out = (struct names){ 0 };
	if (!name)
		return -1;
	for (int t = 0; t < N_TRACKS; t++) {
		if (!matches(t, expr))
			continue;
		const char *value = tag_value(t, name);
		int i = 0;
		while (i < count && strcmp(values[i], value))
			i++;
		if (i == count)
			values[count++] = value;
	}
	int n = copy_strings(&out->v, values, count);
	out->n = n < 0 ? 0 : n;
	return n;
}

void albums_free(struct albums *a)
{
	for (int i = 0; i < a->n; i++) {
		free(a->v[i].name);
		free(a->v[i].artist);
	}
	free(a->v);
	*a = (struct albums){ 0 };
}

int mpdc_albums(const char *const *exprs, int n, struct albums *out)
{
	bool seen[N_RELEASES] = { 0 };
	*out = (struct albums){ .cap = N_RELEASES, .v = calloc(N_RELEASES, sizeof(*out->v)) };
	if (!out->v)
		return -1;
	for (int i = 0; i < N_TRACKS; i++) {
		int r = tracks[i].release;
		if (seen[r] || !any(i, exprs, n))
			continue;
		struct album *a = &out->v[out->n++];
		a->name = strdup(releases[r].album);
		a->artist = strdup(releases[r].artist);
		a->year = atoi(releases[r].date);
		if (!a->name || !a->artist) {
			albums_free(out);
			return -1;
		}
		seen[r] = true;
	}
	return out->n;
}

int mpdc_play_all(const char *name)
{
	char *uris[N_TRACKS];
	for (int i = 0; i < N_TRACKS; i++) uris[i] = (char *)tracks[i].uri;
	return mpdc_play_uris(uris, N_TRACKS, 0, name);
}

int mpdc_append_all(void)
{
	char *uris[N_TRACKS];
	for (int i = 0; i < N_TRACKS; i++) uris[i] = (char *)tracks[i].uri;
	return mpdc_append_uris(uris, N_TRACKS);
}

bool mpdc_stats(unsigned *songs, unsigned *albums, unsigned *artists, unsigned long *updated, unsigned long *duration)
{
	*songs = N_TRACKS;
	*albums = *artists = N_RELEASES;
	*updated = 0;
	*duration = 0;
	for (int i = 0; i < N_TRACKS; i++) *duration += tracks[i].seconds;
	return true;
}

char *mpdc_path_for_uri(const char *uri)
{
	char *path = NULL;
	if (webdemo_track_index(uri) < 0 || asprintf(&path, "%s/%s", disc_music_root(), uri) < 0)
		return NULL;
	return path;
}

char *mpdc_uri_for_path(const char *path)
{
	const char *root = disc_music_root();
	size_t len = strlen(root);
	if (strncmp(path, root, len) || (path[len] && path[len] != '/'))
		return NULL;
	return strdup(path + len + (path[len] == '/'));
}

int mpdc_subdirs(const char *rel, char ***names)
{
	const char *folders[N_RELEASES];
	for (int i = 0; i < N_RELEASES; i++) folders[i] = releases[i].folder;
	return copy_strings(names, folders, rel && *rel ? 0 : N_RELEASES);
}

static bool in_folder(int t, const char *rel)
{
	return !rel || !*rel || !strcmp(releases[tracks[t].release].folder, rel);
}

int mpdc_listall(const char *rel, char ***paths, bool **is_dir)
{
	const char *list[N_TRACKS + N_RELEASES];
	int dirs = 0, n;
	if (!rel || !*rel)
		for (int i = 0; i < N_RELEASES; i++)
			list[dirs++] = releases[i].folder;
	n = dirs;
	for (int t = 0; t < N_TRACKS; t++)
		if (in_folder(t, rel))
			list[n++] = tracks[t].uri;
	*paths = NULL;
	*is_dir = n ? calloc((size_t)n, sizeof(bool)) : NULL;
	if (n && !*is_dir)
		return -1;
	if (copy_strings(paths, list, n) < 0) {
		free(*is_dir);
		*is_dir = NULL;
		return -1;
	}
	for (int i = 0; i < dirs; i++) (*is_dir)[i] = true;
	return n;
}

int mpdc_dir_tracks(const char *rel, char ***names, char ***labels)
{
	const char *files[N_TRACKS], *titles[N_TRACKS];
	int n = 0;
	*names = *labels = NULL;
	for (int t = 0; rel && *rel && t < N_TRACKS; t++)
		if (in_folder(t, rel)) {
			files[n] = strchr(tracks[t].uri, '/') + 1;
			titles[n++] = tracks[t].title;
		}
	if (copy_strings(names, files, n) < 0)
		return -1;
	if (copy_strings(labels, titles, n) < 0) {
		for (int i = 0; i < n; i++) free((*names)[i]);
		free(*names);
		*names = NULL;
		return -1;
	}
	return n;
}

int mpdc_resolve(const char *dir, char *const *names, int n, char ***uris)
{
	const char *found[N_TRACKS];
	*uris = NULL;
	if (n < 0 || n > N_TRACKS)
		return -1;
	for (int i = 0; i < n; i++) {
		char path[256];
		snprintf(path, sizeof(path), "%s/%s", dir, names[i]);
		char *uri = mpdc_uri_for_path(path);
		int t = webdemo_track_index(uri);
		free(uri);
		if (t < 0)
			return -1;
		found[i] = tracks[t].uri;
	}
	return copy_strings(uris, found, n) < 0 ? -1 : 0;
}

int mpdc_playlist_files(const char *uri, char ***uris) { (void)uri; *uris = NULL; return 0; }
bool mpdc_update(const char *dir) { (void)dir; return false; }
bool mpdc_folder_scanned(const char *dir) { (void)dir; return true; }

void mpdc_append_report(int added, int requested)
{
	if (added < requested)
		ui_toast("Unavailable in the browser demo");
}

bool mpdc_play_radio(const char *url)
{
	(void)url;
	ui_toast("Unavailable in the browser demo");
	return false;
}

bool mpdc_stop_radio(void)
{
	return false;
}

int mpdc_stream_albums(const char *expr, int min_tracks, mpdc_album_cb cb, void *ctx)
{
	int count = 0;

	if (!cb)
		return 0;
	for (int r = 0; r < N_RELEASES; r++) {
		uint16_t tc = 0;
		const char *sample = NULL;
		for (int i = 0; i < N_TRACKS; i++) {
			if (tracks[i].release == r && matches(i, expr)) {
				if (!sample)
					sample = tracks[i].uri;
				tc++;
			}
		}
		if (tc < min_tracks || !tc)
			continue;
		struct mpdc_album_entry entry = {
			.album = releases[r].album,
			.artist = releases[r].artist,
			.year = atoi(releases[r].date),
			.track_count = tc,
			.sample_uri = sample,
		};
		count++;
		if (!cb(&entry, ctx))
			break;
	}
	return count;
}
