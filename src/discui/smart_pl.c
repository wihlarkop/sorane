/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Pure C Smart Playlists engine (no LVGL dependency).
 */
#include "smart_pl.h"

#include <disc/m3u.h>
#include <disc/mpddb.h>
#include <disc/paths.h>
#include <disc/text.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define SMART_PL_DEFAULT_SEED 0x9e3779b97f4a7c15ULL
#define SMART_PL_QUICK_MAX_MS 180000u
#define SMART_PL_YEAR_MIN 1990
#define SMART_PL_YEAR_MAX 1999
#define SMART_PL_MIN_CLOCK_YEAR 2024
#define SMART_PL_FAVS_DAYS 7
#define SMART_PL_GEMS_DAYS 30

static const struct smart_pl_rule_info rule_infos[SMART_PL_RULE_COUNT] = {
	{
		.rule = SMART_PL_RECENTLY_ADDED,
		.id = "recently_added",
		.name = "Recently Added",
		.desc = "Newest tracks added",
		.default_playlist_name = "Smart - Recently Added",
	},
	{
		.rule = SMART_PL_FAVS_UNPLAYED,
		.id = "favs_unplayed",
		.name = "Favorites Unplayed",
		.desc = "Loved tracks unplayed 7d+",
		.default_playlist_name = "Smart - Favorites Unplayed",
	},
	{
		.rule = SMART_PL_HIRES,
		.id = "hires",
		.name = "Hi-Res Lossless",
		.desc = "24-bit, >48 kHz, or lossless",
		.default_playlist_name = "Smart - Hi-Res Lossless",
	},
	{
		.rule = SMART_PL_QUICK_TRACKS,
		.id = "quick_tracks",
		.name = "Quick Tracks",
		.desc = "Under 3 minutes",
		.default_playlist_name = "Smart - Quick Tracks",
	},
	{
		.rule = SMART_PL_90S,
		.id = "90s_throwback",
		.name = "90s Throwback",
		.desc = "Released 1990–1999",
		.default_playlist_name = "Smart - 90s Throwback",
	},
	{
		.rule = SMART_PL_FORGOTTEN_GEMS,
		.id = "forgotten_gems",
		.name = "Forgotten Gems",
		.desc = "Not played in 30+ days",
		.default_playlist_name = "Smart - Forgotten Gems",
	},
};

const struct smart_pl_rule_info *smart_pl_rule_info(enum smart_pl_rule rule)
{
	if ((int)rule < 0 || rule >= SMART_PL_RULE_COUNT)
		return NULL;
	return &rule_infos[rule];
}

int smart_pl_rule_count(void)
{
	return SMART_PL_RULE_COUNT;
}

const char *smart_pl_status_name(enum smart_pl_status status)
{
	switch (status) {
	case SMART_PL_DONE:        return "DONE";
	case SMART_PL_EMPTY:       return "EMPTY";
	case SMART_PL_CANCELLED:   return "CANCELLED";
	case SMART_PL_FAILED:      return "FAILED";
	case SMART_PL_UNAVAILABLE: return "UNAVAILABLE";
	default:                   return "UNKNOWN";
	}
}

static uint64_t hash_uri(const char *s)
{
	uint64_t h = 14695981039346656037ULL;
	size_t len = 0;

	while (*s) {
		h ^= (unsigned char)*s++;
		h *= 1099511628211ULL;
		len++;
	}
	h ^= (uint64_t)len << 32;
	h ^= h >> 30;
	h *= 0xbf58476d1ce4e5b9ULL;
	h ^= h >> 27;
	h *= 0x94d049bb133111ebULL;
	h ^= h >> 31;
	return h ? h : 1ULL;
}

static uint64_t xorshift64(uint64_t *state)
{
	uint64_t x = *state;

	if (!x)
		x = SMART_PL_DEFAULT_SEED;
	x ^= x >> 12;
	x ^= x << 25;
	x ^= x >> 27;
	*state = x;
	return x * 0x2545F4914F6CDD1DULL;
}

static void copy_utf8(char *dst, size_t cap, const char *src)
{
	size_t n;

	if (!cap)
		return;
	if (!src || !src[0]) {
		dst[0] = 0;
		return;
	}
	n = strlen(src);
	if (n >= cap) {
		n = cap - 1;
		while (n && ((unsigned char)src[n] & 0xC0) == 0x80)
			n--;
	}
	memcpy(dst, src, n);
	dst[n] = 0;
}

void smart_pl_uriset_free(struct smart_pl_uriset *s)
{
	if (!s)
		return;
	free(s->slots);
	memset(s, 0, sizeof(*s));
}

static bool uriset_rehash(struct smart_pl_uriset *s, size_t new_cap)
{
	uint64_t *ns = calloc(new_cap, sizeof(*ns));
	size_t mask = new_cap - 1;

	if (!ns)
		return false;
	for (size_t i = 0; i < s->cap; i++) {
		uint64_t h = s->slots[i];
		size_t idx;
		if (!h)
			continue;
		idx = (size_t)h & mask;
		while (ns[idx])
			idx = (idx + 1) & mask;
		ns[idx] = h;
	}
	free(s->slots);
	s->slots = ns;
	s->cap = new_cap;
	return true;
}

bool smart_pl_uriset_add(struct smart_pl_uriset *s, const char *uri)
{
	uint64_t h;
	size_t mask, idx;

	if (!s || !uri || !uri[0])
		return false;
	h = hash_uri(uri);
	if (s->cap) {
		mask = s->cap - 1;
		idx = (size_t)h & mask;
		while (s->slots[idx]) {
			if (s->slots[idx] == h)
				return true;
			idx = (idx + 1) & mask;
		}
	}
	if (!s->cap || (s->count + 1) * 4 > s->cap * 3) {
		size_t ncap = s->cap ? s->cap * 2 : 256u;
		if (ncap > SMART_PL_HIST_MAX_SLOTS) {
			s->truncated = true;
			return false;
		}
		if (!uriset_rehash(s, ncap))
			return false;
	}
	mask = s->cap - 1;
	idx = (size_t)h & mask;
	while (s->slots[idx]) {
		if (s->slots[idx] == h)
			return true;
		idx = (idx + 1) & mask;
	}
	s->slots[idx] = h;
	s->count++;
	return true;
}

bool smart_pl_uriset_has(const struct smart_pl_uriset *s, const char *uri)
{
	uint64_t h;
	size_t mask, idx;

	if (!s || !s->cap || !s->slots || !uri || !uri[0])
		return false;
	h = hash_uri(uri);
	mask = s->cap - 1;
	idx = (size_t)h & mask;
	while (s->slots[idx]) {
		if (s->slots[idx] == h)
			return true;
		idx = (idx + 1) & mask;
	}
	return false;
}

int smart_pl_load_history_file(struct smart_pl_uriset *out, FILE *f,
			       time_t cutoff, time_t max_ts, bool require_counted)
{
	char line[4096];
	int added = 0;

	if (!out || !f)
		return -1;
	while (fgets(line, sizeof(line), f)) {
		size_t len = strlen(line);
		char *fields[7], *p, *end;
		long long started;
		int counted;
		bool ok = true;

		if (len && line[len - 1] != '\n' && !feof(f)) {
			int ch;
			while ((ch = fgetc(f)) != EOF && ch != '\n')
				;
			continue;
		}
		while (len && (line[len - 1] == '\n' || line[len - 1] == '\r'))
			line[--len] = 0;
		p = line;
		for (int i = 0; i < 7; i++) {
			fields[i] = p;
			if (i < 6) {
				p = strchr(p, '\t');
				if (!p) {
					ok = false;
					break;
				}
				*p++ = 0;
			}
		}
		if (!ok || strchr(p, '\t'))
			continue;
		errno = 0;
		started = strtoll(fields[0], &end, 10);
		if (errno || end == fields[0] || *end || started < 0)
			continue;
		if (!strcmp(fields[2], "1"))
			counted = 1;
		else if (!strcmp(fields[2], "0"))
			counted = 0;
		else
			continue;
		if (!fields[3][0])
			continue;
		if ((time_t)started < cutoff || (max_ts > 0 && (time_t)started > max_ts))
			continue;
		if (require_counted && !counted)
			continue;
		if (smart_pl_uriset_add(out, fields[3]))
			added++;
	}
	return added;
}

int smart_pl_load_recent_history(struct smart_pl_uriset *out, const char *listening_dir,
				 time_t now, int days, bool require_counted)
{
	struct tm tm_start, tm_end;
	time_t cutoff, max_ts;
	char dir_buf[1024], path[1200];
	const char *dir;
	int y, m, end_y, end_m, total = 0;

	if (!out || days <= 0)
		return 0;
	if (now <= 0)
		now = time(NULL);
	if (!localtime_r(&now, &tm_end) || tm_end.tm_year + 1900 < SMART_PL_MIN_CLOCK_YEAR)
		return 0;
	cutoff = now - (time_t)days * 86400;
	if (cutoff < 0)
		cutoff = 0;
	max_ts = now + 86400;
	if (!localtime_r(&cutoff, &tm_start))
		return 0;
	if (listening_dir && listening_dir[0]) {
		dir = listening_dir;
	} else {
		int n = snprintf(dir_buf, sizeof(dir_buf), "%s/.discfw/listening", disc_music_root());
		if (n < 0 || (size_t)n >= sizeof(dir_buf))
			return 0;
		dir = dir_buf;
	}
	y = tm_start.tm_year + 1900;
	m = tm_start.tm_mon + 1;
	end_y = tm_end.tm_year + 1900;
	end_m = tm_end.tm_mon + 1;
	for (int iter = 0; iter < 12 && (y < end_y || (y == end_y && m <= end_m)); iter++) {
		int n = snprintf(path, sizeof(path), "%s/%04d-%02d.tsv", dir, y, m);
		if (n > 0 && (size_t)n < sizeof(path)) {
			FILE *f = fopen(path, "r");
			if (f) {
				int r = smart_pl_load_history_file(out, f, cutoff, max_ts, require_counted);
				if (r > 0)
					total += r;
				fclose(f);
			}
		}
		if (++m > 12) {
			m = 1;
			y++;
		}
	}
	return total;
}

void smart_pl_parse_format(const char *fmt, unsigned *rate_out, unsigned *bits_out)
{
	unsigned rate = 0, bits = 0;
	char *end = NULL;

	if (fmt && fmt[0]) {
		unsigned long r = strtoul(fmt, &end, 10);
		if (end && end != fmt && *end == ':') {
			rate = (unsigned)r;
			end++;
			if (*end == 'f' || *end == 'F') {
				bits = 32;
			} else {
				char *end2 = NULL;
				unsigned long b = strtoul(end, &end2, 10);
				if (end2 && end2 != end && (*end2 == ':' || !*end2))
					bits = (unsigned)b;
			}
		}
	}
	if (rate_out)
		*rate_out = rate;
	if (bits_out)
		*bits_out = bits;
}

static bool has_hires_ext(const char *uri)
{
	return has_suffix_ci(uri, ".flac") || has_suffix_ci(uri, ".wav") ||
	       has_suffix_ci(uri, ".wv") || has_suffix_ci(uri, ".aiff");
}

bool smart_pl_is_hires(const struct smart_pl_song *song)
{
	unsigned rate, bits;

	if (!song || !song->uri || !song->uri[0])
		return false;
	if (has_hires_ext(song->uri))
		return true;
	rate = song->sample_rate;
	bits = song->bits;
	if ((!rate || !bits) && song->format && song->format[0]) {
		unsigned pr = 0, pb = 0;
		smart_pl_parse_format(song->format, &pr, &pb);
		if (!rate)
			rate = pr;
		if (!bits)
			bits = pb;
	}
	return rate > 48000u || bits >= 24u;
}

static int64_t song_timestamp(const struct smart_pl_song *song)
{
	return song->last_modified > 0 ? song->last_modified : song->added > 0 ? song->added : 0;
}

bool smart_pl_matches_song(enum smart_pl_rule rule, const struct smart_pl_song *song,
			   const struct smart_pl_uriset *hist_set,
			   const struct smart_pl_uriset *fav_set)
{
	int year;

	if (!song || !song->uri || !song->uri[0])
		return false;
	switch (rule) {
	case SMART_PL_RECENTLY_ADDED:
		return song_timestamp(song) > 0;
	case SMART_PL_FAVS_UNPLAYED:
		if (fav_set && !smart_pl_uriset_has(fav_set, song->uri))
			return false;
		return !hist_set || !smart_pl_uriset_has(hist_set, song->uri);
	case SMART_PL_HIRES:
		return smart_pl_is_hires(song);
	case SMART_PL_QUICK_TRACKS:
		return song->duration_ms > 0 && song->duration_ms <= SMART_PL_QUICK_MAX_MS;
	case SMART_PL_90S:
		year = song->year > 0 ? song->year : (song->date && song->date[0] ? year_of(song->date) : 0);
		return year >= SMART_PL_YEAR_MIN && year <= SMART_PL_YEAR_MAX;
	case SMART_PL_FORGOTTEN_GEMS:
		return !hist_set || !smart_pl_uriset_has(hist_set, song->uri);
	default:
		return false;
	}
}

static void fill_entry(struct smart_pl_entry *dst, const struct smart_pl_song *src,
		       int64_t ts, uint64_t seq)
{
	memset(dst, 0, sizeof(*dst));
	snprintf(dst->uri, sizeof(dst->uri), "%s", src->uri);
	copy_utf8(dst->title, sizeof(dst->title), src->title);
	copy_utf8(dst->artist, sizeof(dst->artist), src->artist);
	copy_utf8(dst->album, sizeof(dst->album), src->album);
	dst->duration_ms = src->duration_ms;
	dst->timestamp = ts;
	dst->seq = seq;
}

/* Min-heap comparator: returns true when `a` is older/worse than `b` (evicted first). */
static bool entry_older(const struct smart_pl_entry *a, const struct smart_pl_entry *b)
{
	if (a->timestamp != b->timestamp)
		return a->timestamp < b->timestamp;
	return strcmp(a->uri, b->uri) > 0;
}

static void entry_swap(struct smart_pl_entry *a, struct smart_pl_entry *b)
{
	struct smart_pl_entry tmp = *a;

	*a = *b;
	*b = tmp;
}

static void heap_up(struct smart_pl_entry *v, int i)
{
	while (i > 0) {
		int p = (i - 1) / 2;
		if (!entry_older(&v[i], &v[p]))
			break;
		entry_swap(&v[p], &v[i]);
		i = p;
	}
}

static void heap_down(struct smart_pl_entry *v, int n, int i)
{
	for (;;) {
		int m = i, l = 2 * i + 1, r = l + 1;
		if (l < n && entry_older(&v[l], &v[m]))
			m = l;
		if (r < n && entry_older(&v[r], &v[m]))
			m = r;
		if (m == i)
			return;
		entry_swap(&v[m], &v[i]);
		i = m;
	}
}

static int cmp_entry_newest(const void *pa, const void *pb)
{
	const struct smart_pl_entry *a = pa, *b = pb;

	if (a->timestamp != b->timestamp)
		return a->timestamp > b->timestamp ? -1 : 1;
	return strcmp(a->uri, b->uri);
}

static void builder_cleanup(struct smart_pl_builder *b)
{
	if (!b)
		return;
	free(b->items);
	smart_pl_uriset_free(&b->hist_set);
	smart_pl_uriset_free(&b->fav_set);
	memset(b, 0, sizeof(*b));
}

bool smart_pl_begin(struct smart_pl_builder *b, enum smart_pl_rule rule,
		    const struct smart_pl_opts *opts)
{
	int cap;

	if (!b)
		return false;
	memset(b, 0, sizeof(*b));
	if ((int)rule < 0 || rule >= SMART_PL_RULE_COUNT) {
		b->failed = true;
		return false;
	}
	cap = opts && opts->max_tracks > 0 ? opts->max_tracks : SMART_PL_MAX_TRACKS;
	if (cap > SMART_PL_MAX_TRACKS)
		cap = SMART_PL_MAX_TRACKS;
	b->rule = rule;
	b->cap = cap;
	b->seed = (opts && opts->seed) ? opts->seed : SMART_PL_DEFAULT_SEED;
	b->rng = b->seed;
	b->ext_cancel = opts ? opts->cancel : NULL;
	b->items = calloc((size_t)cap, sizeof(*b->items));
	if (!b->items) {
		b->failed = true;
		return false;
	}
	if (rule == SMART_PL_FAVS_UNPLAYED) {
		b->use_hist = true;
		smart_pl_load_recent_history(&b->hist_set,
					     opts ? opts->listening_dir : NULL,
					     opts ? opts->now : 0,
					     SMART_PL_FAVS_DAYS, true);
		if (opts && opts->fav_uris && opts->fav_count > 0) {
			b->use_favs = true;
			for (int i = 0; i < opts->fav_count; i++) {
				if (opts->fav_uris[i] && opts->fav_uris[i][0])
					smart_pl_uriset_add(&b->fav_set, opts->fav_uris[i]);
			}
		}
	} else if (rule == SMART_PL_FORGOTTEN_GEMS) {
		b->use_hist = true;
		smart_pl_load_recent_history(&b->hist_set,
					     opts ? opts->listening_dir : NULL,
					     opts ? opts->now : 0,
					     SMART_PL_GEMS_DAYS, false);
	}
	return true;
}

bool smart_pl_feed(struct smart_pl_builder *b, const struct smart_pl_song *song)
{
	int64_t ts;

	if (!b || b->failed || b->cancelled)
		return false;
	if (b->ext_cancel && *b->ext_cancel) {
		b->cancelled = true;
		return false;
	}
	if (!song || !song->uri || !song->uri[0] || strlen(song->uri) >= SMART_PL_URI_MAX)
		return true;
	b->scanned++;
	if (!smart_pl_matches_song(b->rule, song,
				   b->use_hist ? &b->hist_set : NULL,
				   b->use_favs ? &b->fav_set : NULL))
		return true;
	b->seen_matches++;
	ts = song_timestamp(song);
	if (b->rule == SMART_PL_RECENTLY_ADDED) {
		if (b->count < b->cap) {
			fill_entry(&b->items[b->count], song, ts, b->seen_matches);
			heap_up(b->items, b->count);
			b->count++;
		} else {
			struct smart_pl_entry cand;
			fill_entry(&cand, song, ts, b->seen_matches);
			if (entry_older(&b->items[0], &cand)) {
				b->items[0] = cand;
				heap_down(b->items, b->count, 0);
			}
		}
	} else if (b->rule == SMART_PL_FAVS_UNPLAYED) {
		if (b->count < b->cap)
			fill_entry(&b->items[b->count++], song, ts, b->seen_matches);
	} else {
		/* Bounded Algorithm R reservoir sampling over matching stream. */
		if (b->count < b->cap) {
			fill_entry(&b->items[b->count++], song, ts, b->seen_matches);
		} else {
			uint64_t j = xorshift64(&b->rng) % b->seen_matches;
			if (j < (uint64_t)b->cap)
				fill_entry(&b->items[j], song, ts, b->seen_matches);
		}
	}
	return true;
}

void smart_pl_cancel(struct smart_pl_builder *b)
{
	if (b)
		b->cancelled = true;
}

enum smart_pl_status smart_pl_finish(struct smart_pl_builder *b, struct smart_pl_list *out)
{
	enum smart_pl_status st;

	if (!out) {
		builder_cleanup(b);
		return SMART_PL_FAILED;
	}
	memset(out, 0, sizeof(*out));
	if (!b) {
		out->status = SMART_PL_FAILED;
		return SMART_PL_FAILED;
	}
	out->rule = b->rule;
	out->scanned = b->scanned;
	out->matched = (size_t)b->seen_matches;
	if (b->cancelled || (b->ext_cancel && *b->ext_cancel)) {
		st = SMART_PL_CANCELLED;
		builder_cleanup(b);
		out->status = st;
		return st;
	}
	if (b->failed) {
		st = SMART_PL_FAILED;
		builder_cleanup(b);
		out->status = st;
		return st;
	}
	if (!b->count) {
		st = SMART_PL_EMPTY;
		builder_cleanup(b);
		out->status = st;
		return st;
	}
	if (b->rule == SMART_PL_RECENTLY_ADDED) {
		if (b->count > 1)
			qsort(b->items, (size_t)b->count, sizeof(*b->items), cmp_entry_newest);
	} else if (b->rule != SMART_PL_FAVS_UNPLAYED) {
		/* Fisher-Yates shuffle removes early-index bias from Algorithm R. */
		for (int i = b->count - 1; i > 0; i--) {
			int j = (int)(xorshift64(&b->rng) % (uint64_t)(i + 1));
			if (i != j)
				entry_swap(&b->items[i], &b->items[j]);
		}
	}
	out->entries = b->items;
	out->count = b->count;
	out->cap = b->cap;
	out->status = SMART_PL_DONE;
	b->items = NULL;
	builder_cleanup(b);
	return SMART_PL_DONE;
}

void smart_pl_list_free(struct smart_pl_list *list)
{
	if (!list)
		return;
	free(list->entries);
	memset(list, 0, sizeof(*list));
}

const char *smart_pl_entry_label(const struct smart_pl_entry *e, char *buf, size_t len)
{
	const char *slash, *s;

	if (!e || !buf || !len)
		return "";
	s = e->title[0] ? e->title : ((slash = strrchr(e->uri, '/')) ? slash + 1 : e->uri);
	snprintf(buf, len, "%.*s", (int)(len - 1), s);
	return buf;
}

enum smart_pl_status smart_pl_filter_favs(const char *const *fav_uris, int fav_count,
					  const struct smart_pl_opts *opts,
					  char ***uris_out, int *count_out)
{
	struct smart_pl_uriset hist = { 0 }, seen = { 0 };
	int cap, n = 0;
	char **uris = NULL;
	enum smart_pl_status st = SMART_PL_DONE;

	if (uris_out)
		*uris_out = NULL;
	if (count_out)
		*count_out = 0;
	if (!uris_out || !count_out)
		return SMART_PL_FAILED;
	if (opts && opts->cancel && *opts->cancel)
		return SMART_PL_CANCELLED;
	if (!fav_uris || fav_count <= 0)
		return SMART_PL_EMPTY;
	cap = opts && opts->max_tracks > 0 ? opts->max_tracks : SMART_PL_MAX_TRACKS;
	if (cap > SMART_PL_MAX_TRACKS)
		cap = SMART_PL_MAX_TRACKS;
	smart_pl_load_recent_history(&hist,
				     opts ? opts->listening_dir : NULL,
				     opts ? opts->now : 0,
				     SMART_PL_FAVS_DAYS, true);
	uris = calloc((size_t)cap, sizeof(*uris));
	if (!uris) {
		smart_pl_uriset_free(&hist);
		return SMART_PL_FAILED;
	}
	for (int i = 0; i < fav_count && n < cap; i++) {
		const char *u = fav_uris[i];
		if (opts && opts->cancel && *opts->cancel) {
			st = SMART_PL_CANCELLED;
			break;
		}
		if (!u || !u[0] || strlen(u) >= SMART_PL_URI_MAX)
			continue;
		if (smart_pl_uriset_has(&hist, u) || smart_pl_uriset_has(&seen, u))
			continue;
		uris[n] = strdup(u);
		if (!uris[n]) {
			st = SMART_PL_FAILED;
			break;
		}
		smart_pl_uriset_add(&seen, u);
		n++;
	}
	smart_pl_uriset_free(&hist);
	smart_pl_uriset_free(&seen);
	if (st != SMART_PL_DONE || n == 0) {
		for (int i = 0; i < n; i++)
			free(uris[i]);
		free(uris);
		return st != SMART_PL_DONE ? st : SMART_PL_EMPTY;
	}
	*uris_out = uris;
	*count_out = n;
	return SMART_PL_DONE;
}

static void mpddb_feed_cb(void *ctx, const struct mpddb_song *s)
{
	struct smart_pl_builder *b = ctx;
	struct smart_pl_song song = {
		.uri = s->uri,
		.title = s->title,
		.artist = s->artist,
		.album = s->album,
		.date = s->date,
		.format = s->format,
		.duration_ms = s->dur_ms,
		.added = s->added,
	};

	(void)smart_pl_feed(b, &song);
}

enum smart_pl_status smart_pl_build_from_mpddb(enum smart_pl_rule rule,
					       const struct smart_pl_opts *opts,
					       FILE *db_fp,
					       struct smart_pl_list *out)
{
	struct smart_pl_builder b;
	int n;

	if (!out)
		return SMART_PL_FAILED;
	memset(out, 0, sizeof(*out));
	out->rule = rule;
	if (!db_fp) {
		out->status = SMART_PL_UNAVAILABLE;
		return SMART_PL_UNAVAILABLE;
	}
	if (!smart_pl_begin(&b, rule, opts)) {
		out->status = SMART_PL_FAILED;
		return SMART_PL_FAILED;
	}
	n = mpddb_read(db_fp, mpddb_feed_cb, &b);
	if (n < 0 && !b.cancelled)
		b.failed = true;
	return smart_pl_finish(&b, out);
}

static bool valid_playlist_name(const char *name)
{
	return name && name[0] && !strpbrk(name, "/\r\n") &&
	       strcmp(name, ".") && strcmp(name, "..");
}

enum smart_pl_status smart_pl_save_m3u(const struct smart_pl_list *list,
				       const char *playlist_dir,
				       const char *name, bool replace)
{
	char *uris[SMART_PL_MAX_TRACKS];
	const char *dir;
	int n;

	if (!list || !valid_playlist_name(name))
		return SMART_PL_FAILED;
	if (!list->count || !list->entries)
		return SMART_PL_EMPTY;
	n = list->count < SMART_PL_MAX_TRACKS ? list->count : SMART_PL_MAX_TRACKS;
	for (int i = 0; i < n; i++)
		uris[i] = list->entries[i].uri;
	dir = playlist_dir && playlist_dir[0] ? playlist_dir : disc_data_path("mpd/playlists");
	return m3u_write(dir, name, uris, n, replace ? M3U_REPLACE : M3U_CREATE) ? SMART_PL_DONE : SMART_PL_FAILED;
}

enum smart_pl_status smart_pl_save_with(const struct smart_pl_list *list,
					const char *name,
					smart_pl_save_fn save_fn, void *ctx)
{
	char *uris[SMART_PL_MAX_TRACKS];
	int n;

	if (!list || !save_fn || !valid_playlist_name(name))
		return SMART_PL_FAILED;
	if (!list->count || !list->entries)
		return SMART_PL_EMPTY;
	n = list->count < SMART_PL_MAX_TRACKS ? list->count : SMART_PL_MAX_TRACKS;
	for (int i = 0; i < n; i++)
		uris[i] = list->entries[i].uri;
	return save_fn(name, uris, n, ctx) >= 0 ? SMART_PL_DONE : SMART_PL_FAILED;
}
