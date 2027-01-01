#include "cardio.h"
#include "mpdc.h"
#include "ui.h"
#include "lang.h"
#include "opensky_smartmix.h"
#include "opensky_stats.h"

#include <disc/mpddb.h>
#include <disc/settings.h>
#include <disc/text.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DEPTH 6
#define EXPR 1600
#define RECENT_SONGS 2000
#define RECENT_ALBUMS 50
#define SEARCH_ARTISTS 20
#define SEARCH_ALBUMS 30
#define SEARCH_SONGS 100

enum view { V_ROOT, V_SEARCH, V_COVERFLOW, V_ARTISTS, V_ALBUMS, V_SONGS, V_GENRES, V_COMPOSERS, V_YEARS, V_RECENT, V_HIRES, V_TRACKS,
	    V_FAVS, V_PLAYED, V_MOST, V_BOOKS };
enum kind { K_ROOT, K_GAP, K_SCAN, K_SURPRISE, K_SECTION, K_DISC, K_NAME, K_ALBUM, K_YEAR, K_SONG, K_SHUFFLE,
	    K_STATS, K_SMARTMIX };

struct frame {
	enum view v;
	enum mpd_tag_type tag;
	char title[256];
	char expr[EXPR];
	char album[256], artist[256];
	int year;
	bool by_year;
	int first;
};

struct lrow {
	enum kind k;
	int i;
};

struct lib {
	lv_obj_t *scr, *title, *list;
	struct frame st[DEPTH];
	int depth;
	struct names nm;
	struct albums al;
	struct items it;
	int *years, *year_n, n_years;
	struct lrow *rows;
	int n_rows, cap_rows;
	unsigned songs, gen;
};

static const struct {
	const char *label;
	enum view v;
} roots[] = {
	{ "Songs", V_SONGS },     { "Search…", V_SEARCH }, { "Favorites", V_FAVS },   { "Recently played", V_PLAYED },
	{ "Most played", V_MOST },  { "Continue listening", V_BOOKS },
	{ "Artists", V_ARTISTS }, { "Albums", V_ALBUMS }, { "Cover Flow", V_COVERFLOW },
	{ "Genres", V_GENRES },   { "Composers", V_COMPOSERS },
	{ "Years", V_YEARS },     { "Recently added", V_RECENT }, { "Hi-res", V_HIRES },
};

static const char *const sections[] = { "Artists", "Albums", "Songs" };

static const char *const hires[] = {
	"(AudioFormat =~ \"88200:*:*\")",  "(AudioFormat =~ \"96000:*:*\")",  "(AudioFormat =~ \"176400:*:*\")",
	"(AudioFormat =~ \"192000:*:*\")", "(AudioFormat =~ \"352800:*:*\")", "(AudioFormat =~ \"384000:*:*\")",
	"(AudioFormat =~ \"*:24:*\")",     "(AudioFormat =~ \"*:32:*\")",
};

static bool hires_song(const struct mpddb_song *s)
{
	char *bits;
	unsigned long rate = s->format ? strtoul(s->format, &bits, 10) : 0;

	return rate && *bits == ':' && (rate > 48000 || !strncmp(bits, ":24:", 4) || !strncmp(bits, ":32:", 4));
}

static int hires_songs(struct items *it)
{
	int n = mpdc_db_songs(hires_song, it);

	return n < 0 ? mpdc_songs_any(hires, sizeof(hires) / sizeof(hires[0]), it) : n;
}

static char last_query[256];

static bool stored_view(enum view v)
{
	return v >= V_FAVS;
}

/* The V_FAVS..V_BOOKS views follow the order of enum favs_list. */
static int stored_songs(enum view v, struct items *it)
{
	const char **uris;
	int n = favs_uris((enum favs_list)(v - V_FAVS), &uris);

	n = mpdc_songs_by_uri(uris, n, it);
	free(uris);
	return n;
}

static struct frame *top(struct lib *l)
{
	return &l->st[l->depth - 1];
}

static enum mpd_tag_type artist_tag(void)
{
	return strcmp(set_get("lib.artist_tag"), "artist") ? MPD_TAG_ALBUM_ARTIST : MPD_TAG_ARTIST;
}

static enum mpd_tag_type sort_tag_of(enum mpd_tag_type t)
{
	switch (t) {
	case MPD_TAG_ARTIST:
		return MPD_TAG_ARTIST_SORT;
	case MPD_TAG_ALBUM_ARTIST:
		return MPD_TAG_ALBUM_ARTIST_SORT;
	case MPD_TAG_COMPOSER:
		return MPD_TAG_COMPOSER_SORT;
	default:
		return MPD_TAG_UNKNOWN;
	}
}

static bool tag_expr(char *out, size_t len, const char *tag, const char *op, const char *v)
{
	char q[600];

	return filter_quote(q, sizeof(q), v) && snprintf(out, len, "(%s %s %s)", tag, op, q) < (int)len;
}

static bool year_expr(char *out, size_t len, int year)
{
	char y[8];

	snprintf(y, sizeof(y), "%04d", year);
	return tag_expr(out, len, "Date", "starts_with", y);
}

static bool album_expr(char *out, size_t len, const char *album, const char *artist, const char *parent)
{
	char a[600], b[600];

	return filter_quote(a, sizeof(a), album) && filter_quote(b, sizeof(b), artist) &&
	       snprintf(out, len, "((Album == %s) AND (AlbumArtist == %s)%s%s)", a, b, parent[0] ? " AND " : "", parent) <
		       (int)len;
}

static void clear(struct lib *l)
{
	names_free(&l->nm);
	albums_free(&l->al);
	items_free(&l->it);
	free(l->years);
	free(l->year_n);
	l->years = l->year_n = NULL;
	l->n_years = 0;
	l->n_rows = 0;
}

static void add_row(struct lib *l, enum kind k, int i)
{
	if (l->n_rows == l->cap_rows) {
		l->cap_rows = l->cap_rows ? l->cap_rows * 2 : 64;
		l->rows = realloc(l->rows, l->cap_rows * sizeof(*l->rows));
	}
	l->rows[l->n_rows++] = (struct lrow){ k, i };
}

static int cmp_album_name(const void *a, const void *b)
{
	const struct album *x = a, *y = b;
	int c = nat_cmp(x->name, y->name);
	return c ? c : nat_cmp(x->artist, y->artist);
}

static int cmp_album_year(const void *a, const void *b)
{
	const struct album *x = a, *y = b;

	if (x->year != y->year)
		return !x->year ? 1 : !y->year ? -1 : x->year < y->year ? -1 : 1;
	return cmp_album_name(a, b);
}

static int cmp_album_artist(const void *a, const void *b)
{
	const struct album *x = a, *y = b;
	int c = nat_cmp(x->artist, y->artist);
	return c ? c : cmp_album_name(a, b);
}

static void sort_albums(struct albums *al, int (*cmp)(const void *, const void *))
{
	if (al->n > 1)
		qsort(al->v, al->n, sizeof(*al->v), cmp);
}

static void albums_push(struct albums *al, const char *name, const char *artist, int year)
{
	if (al->n == al->cap) {
		al->cap = al->cap ? al->cap * 2 : 64;
		al->v = realloc(al->v, al->cap * sizeof(*al->v));
	}
	al->v[al->n++] = (struct album){ strdup(name), strdup(artist), year };
}

static void load_years(struct lib *l)
{
	struct albums all;

	if (mpdc_albums((const char *const[]){ NULL }, 1, &all) < 0)
		return;
	l->years = calloc(all.n + 1, sizeof(int));
	l->year_n = calloc(all.n + 1, sizeof(int));
	for (int i = 0; i < all.n; i++) {
		int y = all.v[i].year, j = 0;
		if (!y)
			continue;
		while (j < l->n_years && l->years[j] > y)
			j++;
		if (j < l->n_years && l->years[j] == y) {
			l->year_n[j]++;
			continue;
		}
		memmove(l->years + j + 1, l->years + j, (l->n_years - j) * sizeof(int));
		memmove(l->year_n + j + 1, l->year_n + j, (l->n_years - j) * sizeof(int));
		l->years[j] = y;
		l->year_n[j] = 1;
		l->n_years++;
	}
	albums_free(&all);
	for (int i = 0; i < l->n_years; i++)
		add_row(l, K_YEAR, i);
}

static void load_year_albums(struct lib *l, int year)
{
	struct albums all;

	if (mpdc_albums((const char *const[]){ NULL }, 1, &all) < 0)
		return;
	for (int i = 0; i < all.n; i++)
		if (all.v[i].year == year)
			albums_push(&l->al, all.v[i].name, all.v[i].artist, year);
	albums_free(&all);
	sort_albums(&l->al, cmp_album_artist);
}

static int recent_songs(struct items *it)
{
	return mpdc_recent_songs(RECENT_SONGS, it);
}

static int album_of(const struct albums *al, const struct item *it)
{
	const char *artist = item_album_artist(it);

	if (!it->album[0])
		return -1;
	for (int j = 0; j < al->n; j++)
		if (!strcmp(al->v[j].name, it->album) && !strcmp(al->v[j].artist, artist))
			return j;
	return -1;
}

static void recent_albums(const struct items *it, struct albums *al)
{
	for (int i = 0; i < it->n && al->n < RECENT_ALBUMS; i++)
		if (it->v[i].album[0] && album_of(al, &it->v[i]) < 0)
			albums_push(al, it->v[i].album, item_album_artist(&it->v[i]), it->v[i].year);
}

static void load_recent(struct lib *l)
{
	struct items it;

	if (recent_songs(&it) < 0)
		return;
	recent_albums(&it, &l->al);
	items_free(&it);
}

static void load_songs(struct lib *l)
{
	if (mpdc_all_songs(&l->it) <= 0)
		return;
	add_row(l, K_SHUFFLE, 0);
	for (int i = 0; i < l->it.n; i++)
		add_row(l, K_SONG, i);
}

static void load_search(struct lib *l, const char *q)
{
	enum mpd_tag_type tag = artist_tag();
	char e[EXPR];

	if (tag_expr(e, sizeof(e), mpd_tag_name(tag), "contains_ci", q) && mpdc_list_tag(tag, sort_tag_of(tag), e, &l->nm) > 0) {
		add_row(l, K_SECTION, 0);
		for (int i = 0; i < l->nm.n && i < SEARCH_ARTISTS; i++)
			add_row(l, K_NAME, i);
	}
	if (tag_expr(e, sizeof(e), "Album", "contains_ci", q) && mpdc_albums((const char *const[]){ e }, 1, &l->al) > 0) {
		sort_albums(&l->al, cmp_album_name);
		add_row(l, K_SECTION, 1);
		for (int i = 0; i < l->al.n && i < SEARCH_ALBUMS; i++)
			add_row(l, K_ALBUM, i);
	}
	if (tag_expr(e, sizeof(e), "Title", "contains_ci", q) && mpdc_songs(e, SEARCH_SONGS, &l->it) > 0) {
		add_row(l, K_SECTION, 2);
		for (int i = 0; i < l->it.n; i++)
			add_row(l, K_SONG, i);
	}
}

static void load_tracks(struct lib *l, struct frame *f)
{
	char e[EXPR];
	bool discs = false;

	if (!album_expr(e, sizeof(e), f->album, f->artist, f->expr) || mpdc_songs(e, 0, &l->it) < 0)
		return;
	for (int i = 1; i < l->it.n; i++)
		discs |= l->it.v[i].disc != l->it.v[0].disc;
	for (int i = 0; i < l->it.n; i++) {
		if (discs && (!i || l->it.v[i].disc != l->it.v[i - 1].disc))
			add_row(l, K_DISC, l->it.v[i].disc);
		add_row(l, K_SONG, i);
	}
}

static void load_stored(struct lib *l, enum view v)
{
	if (stored_songs(v, &l->it) <= 0)
		return;
	if (v != V_BOOKS)
		add_row(l, K_SHUFFLE, 0);
	for (int i = 0; i < l->it.n; i++)
		add_row(l, K_SONG, i);
}

static const char *empty_text(enum view v)
{
	if (!app.mpd.connected)
		return "Music service not running";
	switch (v) {
	case V_SEARCH:
		return "Nothing found";
	case V_GENRES:
		return "No genres tagged";
	case V_COMPOSERS:
		return "No composers tagged";
	case V_YEARS:
		return "No years tagged";
	case V_RECENT:
		return "Nothing added yet";
	case V_HIRES:
		return "No hi-res music";
	case V_TRACKS:
	case V_SONGS:
		return "No songs";
	case V_FAVS:
		return "No favorites yet";
	case V_PLAYED:
	case V_MOST:
		return "Nothing played yet";
	case V_BOOKS:
		return "Nothing to resume";
	default:
		return "Library is empty.\nSettings → Library → Scan";
	}
}

static void load(struct lib *l)
{
	struct frame *f = top(l);

	clear(l);
	l->gen = favs_gen();
	const char *title = f->v == V_ROOT ? tr("Library") : f->title;
	if ((l->depth == 2 && l->st[0].v == V_ROOT) || (l->depth == 1 && (f->v == V_ALBUMS || f->v == V_FAVS)))
		for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++)
			if (f->v == roots[i].v && !strcmp(f->title, roots[i].label))
				title = tr(roots[i].label);
	lv_label_set_text(l->title, title);
	switch (f->v) {
	case V_ROOT: {
		unsigned albums, artists;
		unsigned long upd, play;
		for (int i = 0; i < (int)(sizeof(roots) / sizeof(roots[0])); i++)
			if (roots[i].v != V_BOOKS || favs_books())
				add_row(l, K_ROOT, i);
		if (ui_theme_is_opensky()) {
			add_row(l, K_SURPRISE, 0);
			add_row(l, K_STATS, 0);
			add_row(l, K_SMARTMIX, 0);
		}
		add_row(l, K_GAP, 0);
		add_row(l, K_SCAN, 0);
		if (!mpdc_stats(&l->songs, &albums, &artists, &upd, &play))
			l->songs = 0;
		break;
	}
	case V_COVERFLOW:
		break;
	case V_ARTISTS:
	case V_GENRES:
	case V_COMPOSERS:
		mpdc_list_tag(f->tag, sort_tag_of(f->tag), NULL, &l->nm);
		for (int i = 0; i < l->nm.n; i++)
			add_row(l, K_NAME, i);
		break;
	case V_ALBUMS:
		if (f->year)
			load_year_albums(l, f->year);
		else if (mpdc_albums((const char *const[]){ f->expr[0] ? f->expr : NULL }, 1, &l->al) >= 0)
			sort_albums(&l->al, f->by_year ? cmp_album_year : cmp_album_name);
		break;
	case V_YEARS:
		load_years(l);
		break;
	case V_RECENT:
		load_recent(l);
		break;
	case V_HIRES:
		if (mpdc_albums(hires, sizeof(hires) / sizeof(hires[0]), &l->al) >= 0)
			sort_albums(&l->al, cmp_album_name);
		break;
	case V_SEARCH:
		load_search(l, f->title);
		break;
	case V_TRACKS:
		load_tracks(l, f);
		break;
	case V_SONGS:
		load_songs(l);
		break;
	case V_FAVS:
	case V_PLAYED:
	case V_MOST:
	case V_BOOKS:
		load_stored(l, f->v);
		break;
	}
	if (f->v == V_ALBUMS || f->v == V_RECENT || f->v == V_HIRES)
		for (int i = 0; i < l->al.n; i++)
			add_row(l, K_ALBUM, i);
	vlist_set_empty(l->list, empty_text(f->v));
	vlist_reload(l->list);
	vlist_scroll_to(l->list, f->first, false);
}

static int count(void *ctx)
{
	return ((struct lib *)ctx)->n_rows;
}

static void album_sub(const struct album *a, const char *hide, char *out, size_t len)
{
	bool artist = a->artist[0] && (!hide || strcmp(a->artist, hide));

	if (artist && a->year)
		snprintf(out, len, "%s · %d", a->artist, a->year);
	else if (artist)
		snprintf(out, len, "%s", a->artist);
	else if (a->year)
		snprintf(out, len, "%d", a->year);
}

static void song_row(struct lib *l, const struct item *it, struct vrow *r)
{
	char buf[256];
	const char *title = song_label(it, buf, sizeof(buf)), *aa = item_album_artist(it);

	if (top(l)->v == V_TRACKS) {
		if (it->track)
			snprintf(r->text, sizeof(r->text), "%d. %s", it->track, title);
		else
			snprintf(r->text, sizeof(r->text), "%s", title);
		if (it->artist[0] && strcmp(it->artist, aa))
			snprintf(r->sub, sizeof(r->sub), "%s", it->artist);
	} else {
		snprintf(r->text, sizeof(r->text), "%s", title);
		if (it->artist[0] && it->album[0])
			snprintf(r->sub, sizeof(r->sub), "%s · %s", it->artist, it->album);
		else
			snprintf(r->sub, sizeof(r->sub), "%s", it->artist[0] ? it->artist : it->album);
	}
	if (top(l)->v == V_BOOKS)
		fmt_time(r->right, sizeof(r->right), favs_position(it->uri));
	else if (it->dur_ms)
		fmt_time(r->right, sizeof(r->right), it->dur_ms);
	r->active = !strcmp(it->uri, app.mpd.cur.uri);
}

static void row(void *ctx, int idx, struct vrow *r)
{
	struct lib *l = ctx;
	struct frame *f = top(l);
	struct lrow *w = &l->rows[idx];

	switch (w->k) {
	case K_ROOT:
		r->icon = LV_SYMBOL_RIGHT;
		snprintf(r->text, sizeof(r->text), "%s", tr(roots[w->i].label));
		break;
	case K_GAP:
		break;
	case K_SCAN:
		r->icon = LV_SYMBOL_REFRESH;
		snprintf(r->text, sizeof(r->text), "%s", tr("Scan for changes"));
		if (app.mpd.updating)
			scan_status(r->sub, sizeof(r->sub));
		else if (app.mpd.connected)
			snprintf(r->sub, sizeof(r->sub), tr("%u song%s"), l->songs, l->songs == 1 ? "" : "s");
		break;
	case K_SURPRISE:
		r->icon = LV_SYMBOL_SHUFFLE;
		r->icon_tint = true;
		r->icon_color = app.accent;
		r->accent_tint = true;
		snprintf(r->text, sizeof(r->text), "%s", tr("Surprise me"));
		snprintf(r->sub, sizeof(r->sub), "%s", tr("Random album"));
		break;
	case K_STATS:
	case K_SMARTMIX:
		r->icon = LV_SYMBOL_RIGHT;
		snprintf(r->text, sizeof(r->text), "%s", tr(w->k == K_STATS ? "Stats" : "Smart Mix"));
		break;
	case K_SECTION:
		r->header = true;
		snprintf(r->text, sizeof(r->text), "%s", tr(sections[w->i]));
		break;
	case K_DISC:
		r->header = true;
		snprintf(r->text, sizeof(r->text), tr("Disc %d"), w->i);
		break;
	case K_NAME:
		snprintf(r->text, sizeof(r->text), "%s", l->nm.v[w->i]);
		break;
	case K_ALBUM:
		snprintf(r->text, sizeof(r->text), "%s", l->al.v[w->i].name);
		album_sub(&l->al.v[w->i], f->by_year ? f->title : NULL, r->sub, sizeof(r->sub));
		break;
	case K_YEAR:
		snprintf(r->text, sizeof(r->text), "%d", l->years[w->i]);
		snprintf(r->right, sizeof(r->right), tr("%d album%s"), l->year_n[w->i], l->year_n[w->i] == 1 ? "" : "s");
		break;
	case K_SONG:
		song_row(l, &l->it.v[w->i], r);
		break;
	case K_SHUFFLE:
		r->icon = LV_SYMBOL_SHUFFLE;
		snprintf(r->text, sizeof(r->text), "%s", tr("Shuffle all"));
		snprintf(r->sub, sizeof(r->sub), tr("%d song%s"), l->it.n, l->it.n == 1 ? "" : "s");
		break;
	}
}

static uint32_t letter(void *ctx, int idx)
{
	struct lib *l = ctx;
	struct frame *f = top(l);
	struct lrow *w = &l->rows[idx];

	if (f->v == V_SEARCH)
		return '#';
	if (w->k == K_NAME)
		return index_letter(l->nm.key[w->i]);
	if (w->k == K_ALBUM && (f->v == V_HIRES || (f->v == V_ALBUMS && !f->by_year && !f->year)))
		return index_letter(l->al.v[w->i].name);
	if (w->k == K_SONG && f->v == V_SONGS) {
		char buf[256];
		return index_letter(song_label(&l->it.v[w->i], buf, sizeof(buf)));
	}
	return '#';
}

static void push(struct lib *l, const struct frame *n)
{
	if (l->depth == DEPTH)
		return;
	top(l)->first = vlist_first(l->list);
	l->st[l->depth++] = *n;
	load(l);
}

static void push_albums(struct lib *l, enum mpd_tag_type tag, const char *name)
{
	struct frame n = { .v = V_ALBUMS };

	if (!tag_expr(n.expr, sizeof(n.expr), mpd_tag_name(tag), "==", name))
		return;
	n.by_year = tag != MPD_TAG_GENRE;
	snprintf(n.title, sizeof(n.title), "%s", name);
	push(l, &n);
}

static void push_tracks(struct lib *l, const char *album, const char *artist, const char *parent)
{
	struct frame n = { .v = V_TRACKS };

	snprintf(n.title, sizeof(n.title), "%s", album);
	snprintf(n.album, sizeof(n.album), "%s", album);
	snprintf(n.artist, sizeof(n.artist), "%s", artist);
	snprintf(n.expr, sizeof(n.expr), "%s", parent);
	push(l, &n);
}

static void coverflow_selected(void *ctx, const char *album, const char *artist)
{
	const char *args[] = { album, artist };
	(void)ctx;
	nav_push(&scr_library, args);
}

static void play(char *const *uris, int n, int start, bool shuffle, const char *origin)
{
	if (!card_present()) {
		ui_toast("No SD card inserted");
		return;
	}
	if (!n) {
		ui_toast("No music here");
		return;
	}
	mpdc_set_order(shuffle ? "random" : set_get("play.order"));
	if (mpdc_play_uris(uris, n, shuffle ? -1 : start, origin) == 0)
		nav_push(&scr_np, NULL);
}

static void shuffle_all(void)
{
	int n;

	if (!card_present()) {
		ui_toast("No SD card inserted");
		return;
	}
	mpdc_set_order("random");
	n = mpdc_play_all("library:Songs");
	if (n > 0)
		nav_push(&scr_np, NULL);
	else if (!n)
		ui_toast("No music here");
}

static char **uris_of(const struct items *it)
{
	char **uris = calloc(it->n + 1, sizeof(char *));

	if (!uris)
		return NULL;
	for (int i = 0; i < it->n; i++)
		uris[i] = it->v[i].uri;
	return uris;
}

static uint32_t surprise_rand(void)
{
	uint32_t v = 0;
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);

	if (fd >= 0) {
		ssize_t r = read(fd, &v, sizeof(v));
		close(fd);
		if (r == (ssize_t)sizeof(v))
			return v;
	}
	return (uint32_t)mono_ms() ^ ((uint32_t)getpid() << 16);
}

static void surprise_me(void)
{
	unsigned songs = 0, albums = 0, artists = 0;
	unsigned long upd = 0, play = 0;
	struct albums al = { 0 };
	char msg[320];
	int al_rc, n;

	if (!card_present()) {
		ui_toast("No SD card inserted");
		return;
	}
	if (!app.mpd.connected) {
		ui_toast("Music service not running");
		return;
	}
	if (!mpdc_stats(&songs, &albums, &artists, &upd, &play))
		return;
	if (!songs) {
		ui_toast("No music in library");
		return;
	}
	al_rc = mpdc_albums((const char *const[]){ NULL }, 1, &al);
	if (al_rc < 0) {
		albums_free(&al);
		if (app.mpd.connected)
			ui_toast("Could not start playback");
		return;
	}
	if (al.n > 0) {
		int idx = (int)(surprise_rand() % (uint32_t)al.n);
		if (al.n > 1 && app.mpd.cur.album[0] && !strcmp(al.v[idx].name, app.mpd.cur.album))
			idx = (idx + 1 + (int)(surprise_rand() % (uint32_t)(al.n - 1))) % al.n;
		for (int attempt = 0; attempt < al.n && attempt < 4; attempt++) {
			const struct album *a = &al.v[(idx + attempt) % al.n];
			char expr[EXPR], origin[320];
			struct items tmp = { 0 };
			int sn;
			char **uris;

			if (!album_expr(expr, sizeof(expr), a->name, a->artist, ""))
				continue;
			sn = mpdc_songs(expr, 0, &tmp);
			if (sn < 0) {
				items_free(&tmp);
				albums_free(&al);
				if (app.mpd.connected)
					ui_toast("Could not start playback");
				return;
			}
			if (sn == 0) {
				items_free(&tmp);
				continue;
			}
			uris = uris_of(&tmp);
			if (!uris) {
				items_free(&tmp);
				albums_free(&al);
				ui_toast("Out of memory");
				return;
			}
			snprintf(origin, sizeof(origin), "album:%s", a->name);
			mpdc_set_order(set_get("play.order"));
			if (mpdc_play_uris(uris, tmp.n, 0, origin) == 0) {
				nav_push(&scr_np, NULL);
				snprintf(msg, sizeof(msg), tr("Surprise: %s"), a->name);
				ui_toast(msg);
			}
			free(uris);
			items_free(&tmp);
			albums_free(&al);
			return;
		}
	}
	albums_free(&al);
	mpdc_set_order("random");
	n = mpdc_play_all("library:Surprise me");
	if (n > 0) {
		nav_push(&scr_np, NULL);
		snprintf(msg, sizeof(msg), tr("Surprise: %s"), tr("Shuffled mix"));
		ui_toast(msg);
	} else if (!n) {
		ui_toast("No music in library");
	}
}

static void play_song(struct lib *l, int item)
{
	struct frame *f = top(l);
	char **uris = uris_of(&l->it), origin[600];

	snprintf(origin, sizeof(origin), "%s:%s", f->v == V_TRACKS ? "album" : "library", f->title);
	play(uris, l->it.n, item, false, origin);
	free(uris);
}

/* Plays the book's folder, so later chapters follow, and jumps to the bookmark. */
static void play_book(const char *uri)
{
	uint32_t pos = favs_position(uri);
	char dir[1024], **names, **labels, **uris, *one = (char *)uri, *slash;
	int n, start = -1;

	if (!card_present()) {
		ui_toast("No SD card inserted");
		return;
	}
	snprintf(dir, sizeof(dir), "%s", uri);
	slash = strrchr(dir, '/');
	*(slash ? slash : dir) = 0;
	n = mpdc_dir_tracks(dir, &names, &labels);
	uris = calloc(n > 0 ? n : 1, sizeof(*uris));
	for (int i = 0; i < n; i++) {
		char buf[2048];
		snprintf(buf, sizeof(buf), "%s%s%s", dir, dir[0] ? "/" : "", names[i]);
		uris[i] = strdup(buf);
		if (!strcmp(buf, uri))
			start = i;
	}
	mpdc_set_order(set_get("play.order"));
	if (!(start < 0 ? mpdc_play_uris(&one, 1, 0, "library:Continue listening") :
			  mpdc_play_uris(uris, n, start, "library:Continue listening"))) {
		favs_resuming(uri);
		mpdc_seek_ms(pos);
		mpdc_refresh();
		nav_push(&scr_np, NULL);
	} else {
		ui_toast("Could not start playback");
	}
	for (int i = 0; i < n; i++) {
		free(uris[i]);
		free(names[i]);
		free(labels[i]);
	}
	free(uris);
	if (n >= 0) {
		free(names);
		free(labels);
	}
}

static void searched(const char *text, void *ctx)
{
	struct lib *l = ctx;
	struct frame n = { .v = V_SEARCH };

	if (!text[0])
		return;
	snprintf(last_query, sizeof(last_query), "%s", text);
	snprintf(n.title, sizeof(n.title), "%s", text);
	push(l, &n);
}

static void click(void *ctx, int idx)
{
	struct lib *l = ctx;
	struct frame *f = top(l), n = { 0 };
	struct lrow *w = &l->rows[idx];
	struct album *a;

	switch (w->k) {
	case K_SCAN:
		scan_open(false);
		break;
	case K_SURPRISE:
		surprise_me();
		break;
	case K_STATS:
		opensky_stats_show();
		break;
	case K_SMARTMIX:
		opensky_smartmix_show();
		break;
	case K_ROOT:
		n.v = roots[w->i].v;
		if (n.v == V_COVERFLOW) {
			coverflow_open(coverflow_selected, l);
			return;
		}
		if (n.v == V_SEARCH) {
			ui_text_input(tr("Search"), last_query, false, searched, l);
			return;
		}
		if (n.v == V_ARTISTS)
			n.tag = artist_tag();
		else if (n.v == V_GENRES)
			n.tag = MPD_TAG_GENRE;
		else if (n.v == V_COMPOSERS)
			n.tag = MPD_TAG_COMPOSER;
		snprintf(n.title, sizeof(n.title), "%s", roots[w->i].label);
		push(l, &n);
		break;
	case K_NAME:
		push_albums(l, f->v == V_SEARCH ? artist_tag() : f->tag, l->nm.v[w->i]);
		break;
	case K_YEAR:
		n.v = V_ALBUMS;
		n.year = l->years[w->i];
		snprintf(n.title, sizeof(n.title), "%d", n.year);
		push(l, &n);
		break;
	case K_ALBUM:
		a = &l->al.v[w->i];
		push_tracks(l, a->name, a->artist, f->v == V_ALBUMS && !f->year ? f->expr : "");
		break;
	case K_SONG:
		if (np_continue(!strcmp(l->it.v[w->i].uri, app.mpd.cur.uri)))
			break;
		if (f->v == V_BOOKS)
			play_book(l->it.v[w->i].uri);
		else
			play_song(l, w->i);
		break;
	case K_SHUFFLE:
		if (stored_view(f->v)) {
			char **uris = uris_of(&l->it), origin[600];
			snprintf(origin, sizeof(origin), "library:%s", f->title);
			play(uris, l->it.n, 0, true, origin);
			free(uris);
		} else {
			shuffle_all();
		}
		break;
	default:
		break;
	}
}

enum { A_PLAY, A_SHUFFLE, A_QUEUE, A_PLAYLIST, A_FOLDER, A_ALBUM, A_NEXT, A_FAV, A_FORGET };

static struct {
	struct lib *l;
	char expr[EXPR], label[256], album[256], artist[256], uri[1024];
	enum view src;
	int item;
	bool current;
	int map[9];
} menu;

struct ranked {
	const struct item *it;
	int album;
};

static int cmp_ranked(const void *a, const void *b)
{
	const struct ranked *p = a, *q = b;
	const struct item *x = p->it, *y = q->it;

	if (p->album != q->album)
		return p->album < q->album ? -1 : 1;
	if (x->disc != y->disc)
		return x->disc < y->disc ? -1 : 1;
	if (x->track != y->track)
		return x->track < y->track ? -1 : 1;
	return nat_cmp(x->uri, y->uri);
}

static int recent_uris(const struct items *tmp, char ***uris)
{
	struct albums al = { 0 };
	struct ranked *v = calloc(tmp->n + 1, sizeof(*v));
	int n = 0;

	recent_albums(tmp, &al);
	for (int i = 0; i < tmp->n; i++) {
		int a = album_of(&al, &tmp->v[i]);
		if (a >= 0)
			v[n++] = (struct ranked){ &tmp->v[i], a };
	}
	albums_free(&al);
	qsort(v, n, sizeof(*v), cmp_ranked);
	*uris = calloc(n + 1, sizeof(char *));
	for (int i = 0; i < n; i++)
		(*uris)[i] = v[i].it->uri;
	free(v);
	return n;
}

static int menu_songs(struct items *tmp, char ***uris)
{
	struct lib *l = menu.l;
	int n;

	memset(tmp, 0, sizeof(*tmp));
	if (menu.current) {
		*uris = uris_of(&l->it);
		return l->it.n;
	}
	if (menu.item >= 0) {
		*uris = calloc(2, sizeof(char *));
		if (!*uris || !menu.uri[0])
			return 0;
		(*uris)[0] = menu.uri;
		return 1;
	}
	if (stored_view(menu.src))
		n = stored_songs(menu.src, tmp);
	else if (menu.src == V_SONGS)
		n = mpdc_all_songs(tmp);
	else if (menu.src == V_HIRES)
		n = hires_songs(tmp);
	else if (menu.src == V_RECENT)
		n = recent_songs(tmp);
	else
		n = mpdc_songs(menu.expr, 0, tmp);
	if (n < 0) {
		*uris = calloc(1, sizeof(char *));
		return 0;
	}
	if (menu.src == V_RECENT)
		return recent_uris(tmp, uris);
	*uris = uris_of(tmp);
	return tmp->n;
}

/* Reloads a view that shows what the store holds, if that changed. */
static void stored_changed(struct lib *l)
{
	enum view v = top(l)->v;

	if (l->gen == favs_gen() || (v != V_ROOT && !stored_view(v)))
		return;
	top(l)->first = vlist_first(l->list);
	load(l);
}

static void menu_picked(int idx, void *ctx)
{
	struct lib *l = menu.l;
	struct items tmp;
	char **uris, msg[600];
	int n, added;

	(void)ctx;
	if (!l)
		return;
	if (menu.map[idx] == A_ALBUM) {
		push_tracks(l, menu.album, menu.artist, "");
		return;
	}
	if (menu.map[idx] == A_NEXT) {
		ui_play_next(menu.uri);
		return;
	}
	if (menu.map[idx] == A_FAV || menu.map[idx] == A_FORGET) {
		if (menu.map[idx] == A_FAV)
			favs_toggle(menu.uri);
		else
			favs_forget(menu.uri);
		stored_changed(l);
		return;
	}
	if (menu.src == V_SONGS && menu.map[idx] == A_SHUFFLE) {
		shuffle_all();
		return;
	}
	if (menu.src == V_SONGS && menu.map[idx] == A_QUEUE) {
		if ((added = mpdc_append_all()) >= 0)
			mpdc_append_report(added, added);
		return;
	}
	n = menu_songs(&tmp, &uris);
	switch (menu.map[idx]) {
	case A_PLAY:
	case A_SHUFFLE:
		snprintf(msg, sizeof(msg), "library:%s", menu.label);
		play(uris, n, 0, menu.map[idx] == A_SHUFFLE, msg);
		break;
	case A_QUEUE:
		added = n ? mpdc_append_uris(uris, n) : 0;
		mpdc_append_report(added, n);
		break;
	case A_PLAYLIST:
		playlist_add_uris(uris, n, menu.label);
		break;
	case A_FOLDER:
		if (n)
			folders_open_uri(uris[0]);
		break;
	}
	free(uris);
	items_free(&tmp);
}

static void open_menu(struct lib *l, const char *title, bool song, bool folder, bool album)
{
	const char *items[9];
	int n = 0;

	menu.l = l;
#define ADD(id, text) (menu.map[n] = (id), items[n++] = tr(text))
	if (!song) {
		ADD(A_PLAY, "Play");
		ADD(A_SHUFFLE, "Shuffle");
	} else {
		ADD(A_NEXT, "Play next");
	}
	ADD(A_QUEUE, "Add to queue");
	ADD(A_PLAYLIST, "Add to playlist…");
	if (folder)
		ADD(A_FOLDER, "Open folder");
	if (album)
		ADD(A_ALBUM, "Go to album");
	if (song) {
		ADD(A_FAV, favs_label(menu.uri));
		if (top(l)->v == V_BOOKS)
			ADD(A_FORGET, "Remove bookmark");
	}
#undef ADD
	ui_menu(title, items, n, menu_picked, NULL);
}

static bool whole_view_menu(enum view v)
{
	return v == V_SONGS || v == V_HIRES || v == V_RECENT || v == V_FAVS || v == V_PLAYED || v == V_MOST;
}

static void menu_reset(const char *label)
{
	menu.expr[0] = menu.album[0] = menu.artist[0] = 0;
	menu.src = V_ROOT;
	menu.item = -1;
	menu.current = false;
	snprintf(menu.label, sizeof(menu.label), "%s", label);
}

static void hold(void *ctx, int idx)
{
	struct lib *l = ctx;
	struct frame *f = top(l);
	struct lrow *w = &l->rows[idx];
	struct album *a;
	struct item *it;
	char label[256];

	switch (w->k) {
	case K_SURPRISE:
		nav_push(&scr_roulette, NULL);
		break;
	case K_ROOT:
		if (roots[w->i].v == V_ALBUMS) {
			nav_push(&scr_roulette, NULL);
			break;
		}
		if (!whole_view_menu(roots[w->i].v))
			break;
		menu_reset(roots[w->i].label);
		menu.src = roots[w->i].v;
		open_menu(l, tr(roots[w->i].label), false, false, false);
		break;
	case K_NAME:
		menu_reset(l->nm.v[w->i]);
		if (!tag_expr(menu.expr, sizeof(menu.expr), mpd_tag_name(f->v == V_SEARCH ? artist_tag() : f->tag), "==", l->nm.v[w->i]))
			return;
		open_menu(l, menu.label, false, false, false);
		break;
	case K_YEAR:
		snprintf(label, sizeof(label), "%d", l->years[w->i]);
		menu_reset(label);
		if (year_expr(menu.expr, sizeof(menu.expr), l->years[w->i]))
			open_menu(l, label, false, false, false);
		break;
	case K_ALBUM:
		a = &l->al.v[w->i];
		menu_reset(a->name);
		if (album_expr(menu.expr, sizeof(menu.expr), a->name, a->artist, f->v == V_ALBUMS && !f->year ? f->expr : ""))
			open_menu(l, a->name, false, true, false);
		break;
	case K_SONG:
		it = &l->it.v[w->i];
		menu_reset(it->album[0] ? it->album : "");
		menu.item = w->i;
		snprintf(menu.uri, sizeof(menu.uri), "%s", it->uri);
		snprintf(menu.album, sizeof(menu.album), "%s", it->album);
		snprintf(menu.artist, sizeof(menu.artist), "%s", item_album_artist(it));
		open_menu(l, song_label(it, label, sizeof(label)), true, true, (f->v == V_SEARCH || f->v == V_SONGS || stored_view(f->v)) && it->album[0]);
		break;
	default:
		break;
	}
}

static void title_click(lv_event_t *e)
{
	struct lib *l = lv_event_get_user_data(e);
	struct frame *f = top(l);

	menu_reset(f->title);
	if (f->v == V_TRACKS) {
		menu.current = true;
		open_menu(l, f->title, false, true, false);
		return;
	}
	if (whole_view_menu(f->v)) {
		menu.src = f->v;
		menu.current = f->v == V_SONGS || stored_view(f->v);
		open_menu(l, f->title, false, false, false);
		return;
	}
	if (f->v == V_ALBUMS && !f->expr[0] && !f->year) {
		nav_push(&scr_roulette, NULL);
		return;
	}
	if (f->v != V_ALBUMS || (!f->expr[0] && !f->year))
		return;
	if (f->year && !year_expr(menu.expr, sizeof(menu.expr), f->year))
		return;
	if (!f->year)
		snprintf(menu.expr, sizeof(menu.expr), "%s", f->expr);
	open_menu(l, f->title, false, false, false);
}

static const struct vlist_ops ops = { .count = count, .row = row, .click = click, .hold = hold, .letter = letter };

static void on_event(uint32_t evs, void *ctx)
{
	struct lib *l = ctx;

	/* The root gains "Continue listening" with the first bookmark. */
	if (top(l)->v == V_ROOT && l->gen != favs_gen()) {
		top(l)->first = vlist_first(l->list);
		load(l);
	}
	if (!(evs & ~EV_SECOND)) {
		if (app.mpd.updating)
			vlist_refresh(l->list);
		return;
	}
	if (evs & EV_DB) {
		top(l)->first = vlist_first(l->list);
		load(l);
	} else {
		vlist_refresh(l->list);
	}
}

static void on_delete(lv_event_t *e)
{
	struct lib *l = lv_event_get_user_data(e);

	if (menu.l == l)
		menu.l = NULL;
	clear(l);
	free(l->rows);
	free(l);
}

static lv_obj_t *create(void *arg)
{
	struct lib *l = calloc(1, sizeof(*l));
	const char **album = arg;

	l->scr = ui_screen(tr("Library"), &l->title);
	lv_obj_set_user_data(l->scr, l);
	lv_obj_set_clickable(l->title, true);
	lv_obj_set_ext_click_area(l->title, 12);
	lv_obj_add_event_cb(l->title, title_click, LV_EVENT_CLICKED, l);
	l->list = vlist_create(l->scr, &ops, l);
	lv_obj_set_size(l->list, SCR_W, SCR_H - CONTENT_Y);
	lv_obj_set_pos(l->list, 0, CONTENT_Y);
	l->st[0].v = album ? V_TRACKS : V_ROOT;
	snprintf(l->st[0].title, sizeof(l->st[0].title), "%s", album ? album[0] : "Library");
	if (album) {
		snprintf(l->st[0].album, sizeof(l->st[0].album), "%s", album[0]);
		snprintf(l->st[0].artist, sizeof(l->st[0].artist), "%s", album[1]);
	}
	l->depth = 1;
	load(l);
	app_listen(l->scr, EV_DB | EV_SONG | EV_UPDATE | EV_SECOND, on_event, l);
	lv_obj_add_event_cb(l->scr, on_delete, LV_EVENT_DELETE, l);
	return l->scr;
}

static bool back(lv_obj_t *scr)
{
	struct lib *l = lv_obj_get_user_data(scr);

	if (l->depth <= 1)
		return false;
	l->depth--;
	load(l);
	return true;
}

static void shown(lv_obj_t *scr)
{
	stored_changed(lv_obj_get_user_data(scr));
}

static const char *describe(lv_obj_t *scr, int *level)
{
	struct lib *l = lv_obj_get_user_data(scr);

	*level = l->depth;
	return top(l)->title;
}

const struct screen_ops scr_library = { .name = "library", .create = create, .back = back, .shown = shown, .describe = describe };

void library_open_category(bool albums)
{
	struct lib *l;
	struct frame f = { .v = albums ? V_ALBUMS : V_FAVS };

	nav_push(&scr_library, NULL);
	if (nav_top() != &scr_library)
		return;
	l = lv_obj_get_user_data(lv_screen_active());
	snprintf(f.title, sizeof(f.title), "%s", albums ? "Albums" : "Favorites");
	l->st[0] = f;
	l->depth = 1;
	load(l);
}
