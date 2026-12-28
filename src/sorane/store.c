/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Portable bounded versioned persistence store ("sorane_state 1") for
 * libsorane. Pure ISO C11, zero LVGL or MPD dependencies.
 *
 * Line format (UTF-8, '\t'-delimited, percent-escaped fields):
 *   sorane_state 1
 *   qorig\t<origin>
 *   fav\t<uri>\t<added_at>
 *   hist\t<uri>\t<play_count>\t<last_played>
 *   bmk\t<uri>\t<position_ms>\t<updated_at>
 *   pl\t<playlist>\t<pl_order>\t<pl_mode>
 */
#if defined(_WIN32)
#  ifndef _CRT_SECURE_NO_WARNINGS
#    define _CRT_SECURE_NO_WARNINGS
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <io.h>
#  include <windows.h>
#else
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#  include <fcntl.h>
#  include <unistd.h>
#endif

#include <sorane/store.h>

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STORE_INIT_CAP 16u
#define STORE_IO_BUF (32u << 10)

struct sor_store {
	struct sor_store_caps caps;
	struct sor_fav_entry *favs;
	size_t fav_n;
	size_t fav_cap;
	size_t *fav_ht;
	size_t fav_ht_cap;

	struct sor_hist_entry *hist;
	size_t hist_n;
	size_t hist_cap;
	size_t *hist_ht;
	size_t hist_ht_cap;

	struct sor_bookmark_entry *bmks;
	size_t bmk_n;
	size_t bmk_cap;

	struct sor_pl_meta *pls;
	size_t pl_n;
	size_t pl_cap;

	char *queue_origin;
	uint32_t revision;
	bool dirty;
};

static uint32_t hash_str(const char *s)
{
	uint32_t h = 2166136261u;

	for (; *s; s++) {
		h ^= (unsigned char)*s;
		h *= 16777619u;
	}
	return h;
}

static size_t next_pow2(size_t n)
{
	size_t p = 32u;

	while (p < n && p <= SIZE_MAX / 2u)
		p *= 2u;
	return p;
}

static void ht_free(size_t **ht, size_t *cap)
{
	free(*ht);
	*ht = NULL;
	*cap = 0;
}

static void ht_insert_slot(size_t *ht, size_t cap, const char *uri, size_t idx)
{
	size_t mask = cap - 1u;
	size_t i = hash_str(uri) & mask;

	while (ht[i] != 0)
		i = (i + 1u) & mask;
	ht[i] = idx + 1u;
}

static bool fav_ht_rebuild(sor_store *s, size_t need)
{
	size_t ncap = next_pow2(need * 2u);
	size_t *ht = (size_t *)calloc(ncap, sizeof(*ht));
	size_t i;

	if (!ht)
		return false;
	for (i = 0; i < s->fav_n; i++)
		ht_insert_slot(ht, ncap, s->favs[i].uri, i);
	free(s->fav_ht);
	s->fav_ht = ht;
	s->fav_ht_cap = ncap;
	return true;
}

/* Indexes the entry just appended; on allocation failure lookups go linear. */
static void fav_ht_put(sor_store *s)
{
	if (s->fav_ht && s->fav_n * 2u <= s->fav_ht_cap) {
		ht_insert_slot(s->fav_ht, s->fav_ht_cap, s->favs[s->fav_n - 1u].uri, s->fav_n - 1u);
		return;
	}
	if (!fav_ht_rebuild(s, s->fav_n > STORE_INIT_CAP ? s->fav_n : STORE_INIT_CAP))
		ht_free(&s->fav_ht, &s->fav_ht_cap);
}

static bool hist_ht_rebuild(sor_store *s, size_t need)
{
	size_t ncap = next_pow2(need * 2u);
	size_t *ht = (size_t *)calloc(ncap, sizeof(*ht));
	size_t i;

	if (!ht)
		return false;
	for (i = 0; i < s->hist_n; i++)
		ht_insert_slot(ht, ncap, s->hist[i].uri, i);
	free(s->hist_ht);
	s->hist_ht = ht;
	s->hist_ht_cap = ncap;
	return true;
}

/* Indexes the entry just appended; on allocation failure lookups go linear. */
static void hist_ht_put(sor_store *s)
{
	if (s->hist_ht && s->hist_n * 2u <= s->hist_ht_cap) {
		ht_insert_slot(s->hist_ht, s->hist_ht_cap, s->hist[s->hist_n - 1u].uri, s->hist_n - 1u);
		return;
	}
	if (!hist_ht_rebuild(s, s->hist_n > STORE_INIT_CAP ? s->hist_n : STORE_INIT_CAP))
		ht_free(&s->hist_ht, &s->hist_ht_cap);
}

static size_t clamp_cap(size_t req, size_t hard_max)
{
	if (req == 0 || req > hard_max)
		return hard_max;
	return req;
}

static char *xstrndup(const char *s, size_t n)
{
	char *p = (char *)malloc(n + 1u);

	if (!p)
		return NULL;
	if (n > 0)
		memcpy(p, s, n);
	p[n] = '\0';
	return p;
}

static char *xstrdup(const char *s)
{
	return xstrndup(s, strlen(s));
}

static bool valid_nonempty_str(const char *s, size_t max_len)
{
	size_t n;

	if (!s)
		return false;
	n = strlen(s);
	return n > 0 && n < max_len;
}

static void bump_dirty(sor_store *s)
{
	s->dirty = true;
	s->revision++;
}

static int ensure_cap(void **ptr, size_t *cap, size_t need, size_t elem_size,
		      size_t hard_max)
{
	size_t ncap;
	void *np;

	if (need <= *cap)
		return 0;
	ncap = *cap ? *cap : STORE_INIT_CAP;
	while (ncap < need) {
		if (ncap > SIZE_MAX / 2u) {
			ncap = need;
			break;
		}
		ncap *= 2u;
	}
	if (ncap > hard_max)
		ncap = hard_max;
	if (ncap < need || ncap > SIZE_MAX / elem_size)
		return -SOR_ERR_NO_MEMORY;
	np = realloc(*ptr, ncap * elem_size);
	if (!np)
		return -SOR_ERR_NO_MEMORY;
	*ptr = np;
	*cap = ncap;
	return 0;
}

sor_store *sor_store_new(const struct sor_store_caps *caps)
{
	sor_store *s = (sor_store *)calloc(1, sizeof(*s));

	if (!s)
		return NULL;
	s->caps.max_fav = clamp_cap(caps ? caps->max_fav : 0, SOR_STORE_MAX_FAV);
	s->caps.max_hist = clamp_cap(caps ? caps->max_hist : 0, SOR_STORE_MAX_HIST);
	s->caps.max_bookmarks = clamp_cap(caps ? caps->max_bookmarks : 0,
					  SOR_STORE_MAX_BOOKMARKS);
	s->caps.max_pl_meta = clamp_cap(caps ? caps->max_pl_meta : 0,
					SOR_STORE_MAX_PLAYLIST_META);
	return s;
}

static void free_entries(sor_store *s)
{
	size_t i;

	for (i = 0; i < s->fav_n; i++)
		free(s->favs[i].uri);
	free(s->favs);
	s->favs = NULL;
	s->fav_n = 0;
	s->fav_cap = 0;
	ht_free(&s->fav_ht, &s->fav_ht_cap);

	for (i = 0; i < s->hist_n; i++)
		free(s->hist[i].uri);
	free(s->hist);
	s->hist = NULL;
	s->hist_n = 0;
	s->hist_cap = 0;
	ht_free(&s->hist_ht, &s->hist_ht_cap);

	for (i = 0; i < s->bmk_n; i++)
		free(s->bmks[i].uri);
	free(s->bmks);
	s->bmks = NULL;
	s->bmk_n = 0;
	s->bmk_cap = 0;

	for (i = 0; i < s->pl_n; i++) {
		free(s->pls[i].playlist);
		free(s->pls[i].pl_order);
		free(s->pls[i].pl_mode);
	}
	free(s->pls);
	s->pls = NULL;
	s->pl_n = 0;
	s->pl_cap = 0;

	free(s->queue_origin);
	s->queue_origin = NULL;
}

void sor_store_free(sor_store *s)
{
	if (!s)
		return;
	free_entries(s);
	free(s);
}

void sor_store_clear(sor_store *s)
{
	if (!s)
		return;
	free_entries(s);
	bump_dirty(s);
}

bool sor_store_is_dirty(const sor_store *s)
{
	return s ? s->dirty : false;
}

void sor_store_mark_clean(sor_store *s)
{
	if (s)
		s->dirty = false;
}

uint32_t sor_store_revision(const sor_store *s)
{
	return s ? s->revision : 0;
}

/* --- Favorites --- */

static size_t fav_find(const sor_store *s, const char *uri)
{
	size_t i;

	if (s->fav_ht && s->fav_ht_cap > 0) {
		size_t mask = s->fav_ht_cap - 1u;
		for (i = hash_str(uri) & mask; s->fav_ht[i] != 0; i = (i + 1u) & mask) {
			size_t idx = s->fav_ht[i] - 1u;
			if (idx < s->fav_n && strcmp(s->favs[idx].uri, uri) == 0)
				return idx;
		}
		return s->fav_n;
	}
	for (i = 0; i < s->fav_n; i++) {
		if (strcmp(s->favs[i].uri, uri) == 0)
			return i;
	}
	return s->fav_n;
}

int sor_store_fav_add(sor_store *s, const char *uri, int64_t added_at)
{
	char *dup;
	int rc;

	if (!s || !valid_nonempty_str(uri, SOR_STORE_MAX_URI))
		return -SOR_ERR_INVALID_ARG;
	if (fav_find(s, uri) < s->fav_n)
		return 0;
	if (s->fav_n >= s->caps.max_fav)
		return -SOR_ERR_QUEUE_FULL;
	rc = ensure_cap((void **)&s->favs, &s->fav_cap, s->fav_n + 1u,
			sizeof(*s->favs), s->caps.max_fav);
	if (rc < 0)
		return rc;
	dup = xstrdup(uri);
	if (!dup)
		return -SOR_ERR_NO_MEMORY;
	s->favs[s->fav_n].uri = dup;
	s->favs[s->fav_n].added_at = added_at;
	s->fav_n++;
	fav_ht_put(s);
	bump_dirty(s);
	return 0;
}

bool sor_store_fav_remove(sor_store *s, const char *uri)
{
	size_t idx;

	if (!s || !uri)
		return false;
	idx = fav_find(s, uri);
	if (idx == s->fav_n)
		return false;
	free(s->favs[idx].uri);
	if (idx + 1u < s->fav_n) {
		memmove(&s->favs[idx], &s->favs[idx + 1u],
			(s->fav_n - idx - 1u) * sizeof(*s->favs));
	}
	s->fav_n--;
	if (s->fav_ht) {
		if (s->fav_n == 0)
			ht_free(&s->fav_ht, &s->fav_ht_cap);
		else if (!fav_ht_rebuild(s, s->fav_n))
			ht_free(&s->fav_ht, &s->fav_ht_cap);
	}
	bump_dirty(s);
	return true;
}

bool sor_store_fav_has(const sor_store *s, const char *uri)
{
	if (!s || !uri)
		return false;
	return fav_find(s, uri) < s->fav_n;
}

int sor_store_fav_toggle(sor_store *s, const char *uri, int64_t now,
			 bool *is_fav_out)
{
	int rc;

	if (!s || !valid_nonempty_str(uri, SOR_STORE_MAX_URI))
		return -SOR_ERR_INVALID_ARG;
	if (sor_store_fav_remove(s, uri)) {
		if (is_fav_out)
			*is_fav_out = false;
		return 0;
	}
	rc = sor_store_fav_add(s, uri, now);
	if (rc < 0)
		return rc;
	if (is_fav_out)
		*is_fav_out = true;
	return 0;
}

size_t sor_store_fav_count(const sor_store *s)
{
	return s ? s->fav_n : 0;
}

const struct sor_fav_entry *sor_store_fav_at(const sor_store *s, size_t idx)
{
	if (!s || idx >= s->fav_n)
		return NULL;
	return &s->favs[idx];
}

/* --- Play history --- */

static size_t hist_find(const sor_store *s, const char *uri)
{
	size_t i;

	if (s->hist_ht && s->hist_ht_cap > 0) {
		size_t mask = s->hist_ht_cap - 1u;
		for (i = hash_str(uri) & mask; s->hist_ht[i] != 0; i = (i + 1u) & mask) {
			size_t idx = s->hist_ht[i] - 1u;
			if (idx < s->hist_n && strcmp(s->hist[idx].uri, uri) == 0)
				return idx;
		}
		return s->hist_n;
	}
	for (i = 0; i < s->hist_n; i++) {
		if (strcmp(s->hist[i].uri, uri) == 0)
			return i;
	}
	return s->hist_n;
}

static size_t hist_evict_index(const sor_store *s)
{
	size_t best = 0;
	size_t i;

	for (i = 1u; i < s->hist_n; i++) {
		if (s->hist[i].play_count < s->hist[best].play_count ||
		    (s->hist[i].play_count == s->hist[best].play_count &&
		     s->hist[i].last_played < s->hist[best].last_played)) {
			best = i;
		}
	}
	return best;
}

static int hist_put_exact(sor_store *s, const char *uri, uint32_t play_count,
			  int64_t last_played, bool *evicted_out)
{
	size_t idx;
	char *dup;
	int rc;

	if (evicted_out)
		*evicted_out = false;
	idx = hist_find(s, uri);
	if (idx < s->hist_n) {
		s->hist[idx].play_count = play_count;
		s->hist[idx].last_played = last_played;
		bump_dirty(s);
		return 0;
	}
	dup = xstrdup(uri);
	if (!dup)
		return -SOR_ERR_NO_MEMORY;
	if (s->hist_n >= s->caps.max_hist) {
		idx = hist_evict_index(s);
		free(s->hist[idx].uri);
		s->hist[idx].uri = dup;
		s->hist[idx].play_count = play_count;
		s->hist[idx].last_played = last_played;
		if (s->hist_ht && !hist_ht_rebuild(s, s->hist_n))
			ht_free(&s->hist_ht, &s->hist_ht_cap);
		if (evicted_out)
			*evicted_out = true;
		bump_dirty(s);
		return 0;
	}
	rc = ensure_cap((void **)&s->hist, &s->hist_cap, s->hist_n + 1u,
			sizeof(*s->hist), s->caps.max_hist);
	if (rc < 0) {
		free(dup);
		return rc;
	}
	s->hist[s->hist_n].uri = dup;
	s->hist[s->hist_n].play_count = play_count;
	s->hist[s->hist_n].last_played = last_played;
	s->hist_n++;
	hist_ht_put(s);
	bump_dirty(s);
	return 0;
}

int sor_store_hist_record(sor_store *s, const char *uri, int64_t played_at)
{
	size_t idx;

	if (!s || !valid_nonempty_str(uri, SOR_STORE_MAX_URI))
		return -SOR_ERR_INVALID_ARG;
	idx = hist_find(s, uri);
	if (idx < s->hist_n) {
		if (s->hist[idx].play_count < UINT32_MAX)
			s->hist[idx].play_count++;
		s->hist[idx].last_played = played_at;
		bump_dirty(s);
		return 0;
	}
	return hist_put_exact(s, uri, 1u, played_at, NULL);
}

const struct sor_hist_entry *sor_store_hist_get(const sor_store *s,
						const char *uri)
{
	size_t idx;

	if (!s || !uri)
		return NULL;
	idx = hist_find(s, uri);
	return idx < s->hist_n ? &s->hist[idx] : NULL;
}

bool sor_store_hist_remove(sor_store *s, const char *uri)
{
	size_t idx;

	if (!s || !uri)
		return false;
	idx = hist_find(s, uri);
	if (idx == s->hist_n)
		return false;
	free(s->hist[idx].uri);
	if (idx + 1u < s->hist_n) {
		memmove(&s->hist[idx], &s->hist[idx + 1u],
			(s->hist_n - idx - 1u) * sizeof(*s->hist));
	}
	s->hist_n--;
	if (s->hist_ht) {
		if (s->hist_n == 0)
			ht_free(&s->hist_ht, &s->hist_ht_cap);
		else if (!hist_ht_rebuild(s, s->hist_n))
			ht_free(&s->hist_ht, &s->hist_ht_cap);
	}
	bump_dirty(s);
	return true;
}

void sor_store_hist_clear(sor_store *s)
{
	size_t i;

	if (!s || s->hist_n == 0)
		return;
	for (i = 0; i < s->hist_n; i++)
		free(s->hist[i].uri);
	free(s->hist);
	s->hist = NULL;
	s->hist_n = 0;
	s->hist_cap = 0;
	ht_free(&s->hist_ht, &s->hist_ht_cap);
	bump_dirty(s);
}

size_t sor_store_hist_count(const sor_store *s)
{
	return s ? s->hist_n : 0;
}

static int cmp_hist_recent(const void *a, const void *b)
{
	const struct sor_hist_entry *ea = *(const struct sor_hist_entry *const *)a;
	const struct sor_hist_entry *eb = *(const struct sor_hist_entry *const *)b;

	if (ea->last_played != eb->last_played)
		return ea->last_played > eb->last_played ? -1 : 1;
	if (ea->play_count != eb->play_count)
		return ea->play_count > eb->play_count ? -1 : 1;
	return strcmp(ea->uri, eb->uri);
}

static int cmp_hist_most_played(const void *a, const void *b)
{
	const struct sor_hist_entry *ea = *(const struct sor_hist_entry *const *)a;
	const struct sor_hist_entry *eb = *(const struct sor_hist_entry *const *)b;

	if (ea->play_count != eb->play_count)
		return ea->play_count > eb->play_count ? -1 : 1;
	if (ea->last_played != eb->last_played)
		return ea->last_played > eb->last_played ? -1 : 1;
	return strcmp(ea->uri, eb->uri);
}

static size_t hist_sorted(const sor_store *s,
			  const struct sor_hist_entry **out,
			  size_t max_out,
			  int (*cmp)(const void *, const void *))
{
	const struct sor_hist_entry **tmp;
	size_t i, n;

	if (!s || !out || max_out == 0 || s->hist_n == 0)
		return 0;
	tmp = (const struct sor_hist_entry **)malloc(s->hist_n * sizeof(*tmp));
	if (!tmp)
		return 0;
	for (i = 0; i < s->hist_n; i++)
		tmp[i] = &s->hist[i];
	qsort(tmp, s->hist_n, sizeof(*tmp), cmp);
	n = s->hist_n < max_out ? s->hist_n : max_out;
	memcpy(out, tmp, n * sizeof(*out));
	free(tmp);
	return n;
}

size_t sor_store_hist_recent(const sor_store *s,
			     const struct sor_hist_entry **out,
			     size_t max_out)
{
	return hist_sorted(s, out, max_out, cmp_hist_recent);
}

size_t sor_store_hist_most_played(const sor_store *s,
				  const struct sor_hist_entry **out,
				  size_t max_out)
{
	return hist_sorted(s, out, max_out, cmp_hist_most_played);
}

/* --- Resume bookmarks --- */

static size_t bmk_find(const sor_store *s, const char *uri)
{
	size_t i;

	for (i = 0; i < s->bmk_n; i++) {
		if (strcmp(s->bmks[i].uri, uri) == 0)
			return i;
	}
	return s->bmk_n;
}

static size_t bmk_oldest_index(const sor_store *s)
{
	size_t oldest = 0;
	size_t i;

	for (i = 1u; i < s->bmk_n; i++) {
		if (s->bmks[i].updated_at < s->bmks[oldest].updated_at)
			oldest = i;
	}
	return oldest;
}

static int bmk_set_internal(sor_store *s, const char *uri,
			    uint32_t position_ms, int64_t updated_at,
			    bool *evicted_out)
{
	size_t idx;
	char *dup;
	int rc;

	if (evicted_out)
		*evicted_out = false;
	if (!s || !valid_nonempty_str(uri, SOR_STORE_MAX_URI))
		return -SOR_ERR_INVALID_ARG;
	idx = bmk_find(s, uri);
	if (idx < s->bmk_n) {
		s->bmks[idx].position_ms = position_ms;
		s->bmks[idx].updated_at = updated_at;
		bump_dirty(s);
		return 0;
	}
	dup = xstrdup(uri);
	if (!dup)
		return -SOR_ERR_NO_MEMORY;
	if (s->bmk_n >= s->caps.max_bookmarks) {
		idx = bmk_oldest_index(s);
		free(s->bmks[idx].uri);
		s->bmks[idx].uri = dup;
		s->bmks[idx].position_ms = position_ms;
		s->bmks[idx].updated_at = updated_at;
		if (evicted_out)
			*evicted_out = true;
		bump_dirty(s);
		return 0;
	}
	rc = ensure_cap((void **)&s->bmks, &s->bmk_cap, s->bmk_n + 1u,
			sizeof(*s->bmks), s->caps.max_bookmarks);
	if (rc < 0) {
		free(dup);
		return rc;
	}
	s->bmks[s->bmk_n].uri = dup;
	s->bmks[s->bmk_n].position_ms = position_ms;
	s->bmks[s->bmk_n].updated_at = updated_at;
	s->bmk_n++;
	bump_dirty(s);
	return 0;
}

int sor_store_bookmark_set(sor_store *s, const char *uri, uint32_t position_ms,
			   int64_t updated_at)
{
	return bmk_set_internal(s, uri, position_ms, updated_at, NULL);
}

bool sor_store_bookmark_get(const sor_store *s, const char *uri,
			    uint32_t *position_ms_out, int64_t *updated_at_out)
{
	size_t idx;

	if (!s || !uri)
		return false;
	idx = bmk_find(s, uri);
	if (idx == s->bmk_n)
		return false;
	if (position_ms_out)
		*position_ms_out = s->bmks[idx].position_ms;
	if (updated_at_out)
		*updated_at_out = s->bmks[idx].updated_at;
	return true;
}

bool sor_store_bookmark_clear(sor_store *s, const char *uri)
{
	size_t idx;

	if (!s || !uri)
		return false;
	idx = bmk_find(s, uri);
	if (idx == s->bmk_n)
		return false;
	free(s->bmks[idx].uri);
	if (idx + 1u < s->bmk_n) {
		memmove(&s->bmks[idx], &s->bmks[idx + 1u],
			(s->bmk_n - idx - 1u) * sizeof(*s->bmks));
	}
	s->bmk_n--;
	bump_dirty(s);
	return true;
}

size_t sor_store_bookmark_count(const sor_store *s)
{
	return s ? s->bmk_n : 0;
}

const struct sor_bookmark_entry *sor_store_bookmark_at(const sor_store *s,
						       size_t idx)
{
	if (!s || idx >= s->bmk_n)
		return NULL;
	return &s->bmks[idx];
}

/* --- Core playback metadata --- */

int sor_store_set_queue_origin(sor_store *s, const char *origin)
{
	char *dup;

	if (!s)
		return -SOR_ERR_INVALID_ARG;
	if (!origin || origin[0] == '\0') {
		if (s->queue_origin) {
			free(s->queue_origin);
			s->queue_origin = NULL;
			bump_dirty(s);
		}
		return 0;
	}
	if (strlen(origin) >= SOR_STORE_MAX_ORIGIN)
		return -SOR_ERR_INVALID_ARG;
	dup = xstrdup(origin);
	if (!dup)
		return -SOR_ERR_NO_MEMORY;
	free(s->queue_origin);
	s->queue_origin = dup;
	bump_dirty(s);
	return 0;
}

const char *sor_store_get_queue_origin(const sor_store *s)
{
	if (!s || !s->queue_origin)
		return "";
	return s->queue_origin;
}

static size_t pl_find(const sor_store *s, const char *playlist)
{
	size_t i;

	for (i = 0; i < s->pl_n; i++) {
		if (strcmp(s->pls[i].playlist, playlist) == 0)
			return i;
	}
	return s->pl_n;
}

static int pl_set_internal(sor_store *s, const char *playlist,
			   const char *pl_order, const char *pl_mode,
			   bool *evicted_out)
{
	const char *ord = pl_order ? pl_order : "";
	const char *mod = pl_mode ? pl_mode : "";
	size_t idx;
	char *dp = NULL, *do_ = NULL, *dm = NULL;
	int rc;

	if (evicted_out)
		*evicted_out = false;
	if (!s || !valid_nonempty_str(playlist, SOR_STORE_MAX_PL_NAME))
		return -SOR_ERR_INVALID_ARG;
	if (strlen(ord) >= SOR_STORE_MAX_PL_VAL ||
	    strlen(mod) >= SOR_STORE_MAX_PL_VAL)
		return -SOR_ERR_INVALID_ARG;
	if (ord[0] == '\0' && mod[0] == '\0') {
		sor_store_remove_pl_meta(s, playlist);
		return 0;
	}
	idx = pl_find(s, playlist);
	do_ = xstrdup(ord);
	dm = xstrdup(mod);
	if (!do_ || !dm) {
		free(do_);
		free(dm);
		return -SOR_ERR_NO_MEMORY;
	}
	if (idx < s->pl_n) {
		free(s->pls[idx].pl_order);
		free(s->pls[idx].pl_mode);
		s->pls[idx].pl_order = do_;
		s->pls[idx].pl_mode = dm;
		bump_dirty(s);
		return 0;
	}
	dp = xstrdup(playlist);
	if (!dp) {
		free(do_);
		free(dm);
		return -SOR_ERR_NO_MEMORY;
	}
	if (s->pl_n >= s->caps.max_pl_meta) {
		free(s->pls[0].playlist);
		free(s->pls[0].pl_order);
		free(s->pls[0].pl_mode);
		if (s->pl_n > 1u) {
			memmove(&s->pls[0], &s->pls[1],
				(s->pl_n - 1u) * sizeof(*s->pls));
		}
		s->pl_n--;
		if (evicted_out)
			*evicted_out = true;
	} else {
		rc = ensure_cap((void **)&s->pls, &s->pl_cap, s->pl_n + 1u,
				sizeof(*s->pls), s->caps.max_pl_meta);
		if (rc < 0) {
			free(dp);
			free(do_);
			free(dm);
			return rc;
		}
	}
	s->pls[s->pl_n].playlist = dp;
	s->pls[s->pl_n].pl_order = do_;
	s->pls[s->pl_n].pl_mode = dm;
	s->pl_n++;
	bump_dirty(s);
	return 0;
}

int sor_store_set_pl_meta(sor_store *s, const char *playlist,
			  const char *pl_order, const char *pl_mode)
{
	return pl_set_internal(s, playlist, pl_order, pl_mode, NULL);
}

const struct sor_pl_meta *sor_store_get_pl_meta(const sor_store *s,
						const char *playlist)
{
	size_t idx;

	if (!s || !playlist)
		return NULL;
	idx = pl_find(s, playlist);
	return idx < s->pl_n ? &s->pls[idx] : NULL;
}

bool sor_store_remove_pl_meta(sor_store *s, const char *playlist)
{
	size_t idx;

	if (!s || !playlist)
		return false;
	idx = pl_find(s, playlist);
	if (idx == s->pl_n)
		return false;
	free(s->pls[idx].playlist);
	free(s->pls[idx].pl_order);
	free(s->pls[idx].pl_mode);
	if (idx + 1u < s->pl_n) {
		memmove(&s->pls[idx], &s->pls[idx + 1u],
			(s->pl_n - idx - 1u) * sizeof(*s->pls));
	}
	s->pl_n--;
	bump_dirty(s);
	return true;
}

size_t sor_store_pl_meta_count(const sor_store *s)
{
	return s ? s->pl_n : 0;
}

const struct sor_pl_meta *sor_store_pl_meta_at(const sor_store *s, size_t idx)
{
	if (!s || idx >= s->pl_n)
		return NULL;
	return &s->pls[idx];
}

/* --- Escaping & writer --- */

static const char HEX_DIGITS[] = "0123456789ABCDEF";

struct store_writer {
	char *buf;
	size_t cap;
	size_t pos;
	bool overflow_size;
	FILE *fp;
	bool io_err;
};

static void sw_putc(struct store_writer *w, char ch)
{
	if (w->fp) {
		if (!w->io_err && fputc((unsigned char)ch, w->fp) == EOF)
			w->io_err = true;
	} else if (w->buf && w->cap > 0 && w->pos + 1u < w->cap) {
		w->buf[w->pos] = ch;
	}
	if (w->pos == SIZE_MAX)
		w->overflow_size = true;
	else
		w->pos++;
}

static void sw_puts(struct store_writer *w, const char *s)
{
	while (*s != '\0')
		sw_putc(w, *s++);
}

static void sw_put_escaped(struct store_writer *w, const char *s)
{
	if (!s)
		return;
	for (; *s != '\0'; s++) {
		unsigned char c = (unsigned char)*s;
		if (c == '%' || c == '\t' || c == '\n' || c == '\r' ||
		    c < 0x20u || c == 0x7Fu) {
			sw_putc(w, '%');
			sw_putc(w, HEX_DIGITS[(c >> 4) & 0x0Fu]);
			sw_putc(w, HEX_DIGITS[c & 0x0Fu]);
		} else {
			sw_putc(w, (char)c);
		}
	}
}

static void sw_put_u64(struct store_writer *w, uint64_t v)
{
	char tmp[32];
	int n = snprintf(tmp, sizeof(tmp), "%llu", (unsigned long long)v);

	if (n > 0)
		sw_puts(w, tmp);
}

static void sw_put_i64(struct store_writer *w, int64_t v)
{
	char tmp[32];
	int n = snprintf(tmp, sizeof(tmp), "%lld", (long long)v);

	if (n > 0)
		sw_puts(w, tmp);
}

static void store_emit(const sor_store *s, struct store_writer *w)
{
	size_t i;

	sw_puts(w, "sorane_state ");
	sw_put_u64(w, SOR_STORE_VERSION);
	sw_putc(w, '\n');

	if (s->queue_origin && s->queue_origin[0] != '\0') {
		sw_puts(w, "qorig\t");
		sw_put_escaped(w, s->queue_origin);
		sw_putc(w, '\n');
	}
	for (i = 0; i < s->fav_n; i++) {
		sw_puts(w, "fav\t");
		sw_put_escaped(w, s->favs[i].uri);
		sw_putc(w, '\t');
		sw_put_i64(w, s->favs[i].added_at);
		sw_putc(w, '\n');
	}
	for (i = 0; i < s->hist_n; i++) {
		sw_puts(w, "hist\t");
		sw_put_escaped(w, s->hist[i].uri);
		sw_putc(w, '\t');
		sw_put_u64(w, s->hist[i].play_count);
		sw_putc(w, '\t');
		sw_put_i64(w, s->hist[i].last_played);
		sw_putc(w, '\n');
	}
	for (i = 0; i < s->bmk_n; i++) {
		sw_puts(w, "bmk\t");
		sw_put_escaped(w, s->bmks[i].uri);
		sw_putc(w, '\t');
		sw_put_u64(w, s->bmks[i].position_ms);
		sw_putc(w, '\t');
		sw_put_i64(w, s->bmks[i].updated_at);
		sw_putc(w, '\n');
	}
	for (i = 0; i < s->pl_n; i++) {
		sw_puts(w, "pl\t");
		sw_put_escaped(w, s->pls[i].playlist);
		sw_putc(w, '\t');
		sw_put_escaped(w, s->pls[i].pl_order);
		sw_putc(w, '\t');
		sw_put_escaped(w, s->pls[i].pl_mode);
		sw_putc(w, '\n');
	}
}

int sor_store_format(const sor_store *s, char *buf, size_t len)
{
	struct store_writer w = {
		.buf = buf,
		.cap = len,
		.pos = 0,
		.overflow_size = false,
		.fp = NULL,
		.io_err = false
	};

	if (!s || (!buf && len > 0))
		return -1;
	store_emit(s, &w);
	if (buf && len > 0) {
		size_t end = w.pos < len ? w.pos : len - 1u;
		buf[end] = '\0';
	}
	if (w.overflow_size || w.pos > (size_t)INT_MAX)
		return -1;
	return (int)w.pos;
}

int sor_store_write_fp(const sor_store *s, FILE *f)
{
	struct store_writer w = {
		.buf = NULL,
		.cap = 0,
		.pos = 0,
		.overflow_size = false,
		.fp = f,
		.io_err = false
	};

	if (!s || !f)
		return -SOR_ERR_INVALID_ARG;
	store_emit(s, &w);
	if (w.io_err || ferror(f))
		return -SOR_ERR_IO;
	return 0;
}

/* --- Parsing --- */

static int hex_val(unsigned char c)
{
	if (c >= '0' && c <= '9')
		return (int)(c - '0');
	if (c >= 'A' && c <= 'F')
		return (int)(c - 'A' + 10);
	if (c >= 'a' && c <= 'f')
		return (int)(c - 'a' + 10);
	return -1;
}

static bool unescape_field(const char *src, size_t src_len,
			   char *dst, size_t dst_cap)
{
	size_t i = 0, o = 0;

	if (dst_cap == 0)
		return false;
	while (i < src_len) {
		unsigned char c = (unsigned char)src[i++];
		if (c == '%') {
			int hi, lo;
			unsigned char b;
			if (i + 1u >= src_len)
				return false;
			hi = hex_val((unsigned char)src[i]);
			lo = hex_val((unsigned char)src[i + 1u]);
			if (hi < 0 || lo < 0)
				return false;
			b = (unsigned char)((hi << 4) | lo);
			if (b == 0)
				return false;
			c = b;
			i += 2u;
		}
		if (o + 1u >= dst_cap)
			return false;
		dst[o++] = (char)c;
	}
	dst[o] = '\0';
	return true;
}

static bool parse_u32_exact(const char *s, size_t len, uint32_t *out)
{
	uint64_t v = 0;
	size_t i;

	if (len == 0)
		return false;
	for (i = 0; i < len; i++) {
		unsigned char c = (unsigned char)s[i];
		if (c < '0' || c > '9')
			return false;
		v = v * 10u + (uint64_t)(c - '0');
		if (v > UINT32_MAX)
			return false;
	}
	*out = (uint32_t)v;
	return true;
}

static bool parse_i64_exact(const char *s, size_t len, int64_t *out)
{
	bool neg = false;
	size_t i = 0;
	uint64_t acc = 0;
	uint64_t limit;

	if (len == 0)
		return false;
	if (s[0] == '-') {
		neg = true;
		i = 1u;
	} else if (s[0] == '+') {
		i = 1u;
	}
	if (i >= len)
		return false;
	limit = neg ? ((uint64_t)INT64_MAX + 1u) : (uint64_t)INT64_MAX;
	for (; i < len; i++) {
		unsigned char c = (unsigned char)s[i];
		uint64_t d;
		if (c < '0' || c > '9')
			return false;
		d = (uint64_t)(c - '0');
		if (acc > (limit - d) / 10u)
			return false;
		acc = acc * 10u + d;
	}
	if (neg) {
		if (acc == (uint64_t)INT64_MAX + 1u)
			*out = INT64_MIN;
		else
			*out = -(int64_t)acc;
	} else {
		*out = (int64_t)acc;
	}
	return true;
}

static size_t split_tabs(const char *line, size_t len,
			 const char **parts, size_t *plens, size_t max_parts)
{
	size_t count = 0;
	size_t start = 0;
	size_t i;

	for (i = 0; i <= len && count < max_parts; i++) {
		if (i == len || line[i] == '\t') {
			parts[count] = line + start;
			plens[count] = i - start;
			count++;
			start = i + 1u;
		}
	}
	return count;
}

static bool tag_eq(const char *p, size_t len, const char *lit)
{
	size_t l = strlen(lit);
	return len == l && memcmp(p, lit, l) == 0;
}

static bool is_header_line(const char *line, size_t len, uint32_t *ver_out)
{
	static const char prefix[] = "sorane_state ";
	const size_t plen = sizeof(prefix) - 1u;

	if (len <= plen || memcmp(line, prefix, plen) != 0)
		return false;
	return parse_u32_exact(line + plen, len - plen, ver_out);
}

static void parse_line(sor_store *s, const char *line, size_t len,
		       struct sor_store_parse_stats *st)
{
	const char *parts[5];
	size_t plens[5];
	size_t nf;
	char uri[SOR_STORE_MAX_URI];
	char origin[SOR_STORE_MAX_ORIGIN];
	char plname[SOR_STORE_MAX_PL_NAME];
	char pord[SOR_STORE_MAX_PL_VAL];
	char pmod[SOR_STORE_MAX_PL_VAL];
	uint32_t ver = 0;

	if (len == 0 || line[0] == '#')
		return;
	if (memchr(line, '\0', len) != NULL) {
		st->malformed_lines++;
		return;
	}
	if (!st->header_found && is_header_line(line, len, &ver)) {
		st->header_found = true;
		st->version = ver;
		return;
	}
	nf = split_tabs(line, len, parts, plens, 5u);
	if (nf == 0 || plens[0] == 0) {
		st->malformed_lines++;
		return;
	}
	if (tag_eq(parts[0], plens[0], "qorig")) {
		if (nf != 2u ||
		    !unescape_field(parts[1], plens[1], origin, sizeof(origin))) {
			st->malformed_lines++;
			return;
		}
		if (sor_store_set_queue_origin(s, origin) == 0)
			st->loaded_records++;
		else
			st->malformed_lines++;
		return;
	}
	if (tag_eq(parts[0], plens[0], "fav")) {
		int64_t ts = 0;
		int rc;
		if (nf != 3u ||
		    !unescape_field(parts[1], plens[1], uri, sizeof(uri)) ||
		    uri[0] == '\0' ||
		    !parse_i64_exact(parts[2], plens[2], &ts)) {
			st->malformed_lines++;
			return;
		}
		rc = sor_store_fav_add(s, uri, ts);
		if (rc == 0)
			st->loaded_records++;
		else if (rc == -SOR_ERR_QUEUE_FULL)
			st->dropped_over_cap++;
		else
			st->malformed_lines++;
		return;
	}
	if (tag_eq(parts[0], plens[0], "hist")) {
		uint32_t cnt = 0;
		int64_t ts = 0;
		bool evicted = false;
		if (nf != 4u ||
		    !unescape_field(parts[1], plens[1], uri, sizeof(uri)) ||
		    uri[0] == '\0' ||
		    !parse_u32_exact(parts[2], plens[2], &cnt) ||
		    !parse_i64_exact(parts[3], plens[3], &ts)) {
			st->malformed_lines++;
			return;
		}
		if (hist_put_exact(s, uri, cnt, ts, &evicted) == 0) {
			st->loaded_records++;
			if (evicted)
				st->dropped_over_cap++;
		} else {
			st->malformed_lines++;
		}
		return;
	}
	if (tag_eq(parts[0], plens[0], "bmk")) {
		uint32_t pos = 0;
		int64_t ts = 0;
		bool evicted = false;
		if (nf != 4u ||
		    !unescape_field(parts[1], plens[1], uri, sizeof(uri)) ||
		    uri[0] == '\0' ||
		    !parse_u32_exact(parts[2], plens[2], &pos) ||
		    !parse_i64_exact(parts[3], plens[3], &ts)) {
			st->malformed_lines++;
			return;
		}
		if (bmk_set_internal(s, uri, pos, ts, &evicted) == 0) {
			st->loaded_records++;
			if (evicted)
				st->dropped_over_cap++;
		} else {
			st->malformed_lines++;
		}
		return;
	}
	if (tag_eq(parts[0], plens[0], "pl")) {
		bool evicted = false;
		if (nf != 4u ||
		    !unescape_field(parts[1], plens[1], plname, sizeof(plname)) ||
		    plname[0] == '\0' ||
		    !unescape_field(parts[2], plens[2], pord, sizeof(pord)) ||
		    !unescape_field(parts[3], plens[3], pmod, sizeof(pmod))) {
			st->malformed_lines++;
			return;
		}
		if (pl_set_internal(s, plname, pord, pmod, &evicted) == 0) {
			st->loaded_records++;
			if (evicted)
				st->dropped_over_cap++;
		} else {
			st->malformed_lines++;
		}
		return;
	}
	/* Forward compatibility: ignore unknown record types. */
	if (is_header_line(line, len, &ver)) {
		st->malformed_lines++;
		return;
	}
	st->unknown_records++;
}

int sor_store_parse(sor_store *s, const char *text, size_t len,
		    struct sor_store_parse_stats *stats)
{
	struct sor_store_parse_stats local;
	size_t off = 0;

	if (!s || (!text && len > 0))
		return -SOR_ERR_INVALID_ARG;
	memset(&local, 0, sizeof(local));

	/* Pre-check first non-empty, non-comment line for version header. */
	while (off < len) {
		size_t nl = off;
		size_t l_len;
		uint32_t ver = 0;
		while (nl < len && text[nl] != '\n')
			nl++;
		l_len = nl - off;
		if (l_len > 0 && text[off + l_len - 1u] == '\r')
			l_len--;
		if (l_len > 0 && text[off] != '#') {
			if (is_header_line(text + off, l_len, &ver)) {
				if (ver != SOR_STORE_VERSION) {
					local.header_found = true;
					local.version = ver;
					if (stats)
						*stats = local;
					return -SOR_ERR_STALE_VERSION;
				}
			}
			break;
		}
		off = nl < len ? nl + 1u : len;
	}

	free_entries(s);
	off = 0;
	while (off < len) {
		size_t nl = off;
		size_t l_len;
		while (nl < len && text[nl] != '\n')
			nl++;
		l_len = nl - off;
		if (l_len > 0 && text[off + l_len - 1u] == '\r')
			l_len--;
		parse_line(s, text + off, l_len, &local);
		off = nl < len ? nl + 1u : len;
	}
	s->dirty = false;
	s->revision++;
	if (stats)
		*stats = local;
	return 0;
}

/* --- Atomic file I/O --- */

static int file_sync_handle(FILE *f)
{
	if (fflush(f) != 0)
		return -1;
#if defined(_WIN32)
	return _commit(_fileno(f));
#else
	return fsync(fileno(f));
#endif
}

static int file_unlink_quiet(const char *path)
{
#if defined(_WIN32)
	return _unlink(path);
#else
	return unlink(path);
#endif
}

static int file_atomic_replace(const char *tmp, const char *dst)
{
#if defined(_WIN32)
	return MoveFileExA(tmp, dst,
			   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
		       ? 0
		       : -1;
#else
	return rename(tmp, dst);
#endif
}

static void dir_sync_parent(const char *path)
{
#if !defined(_WIN32)
	const char *slash = strrchr(path, '/');
	char *dir;
	int fd;

	if (slash) {
		size_t n = slash == path ? 1u : (size_t)(slash - path);
		dir = xstrndup(path, n);
	} else {
		dir = xstrdup(".");
	}
	if (!dir)
		return;
	fd = open(dir, O_RDONLY | O_DIRECTORY);
	if (fd >= 0) {
		(void)fsync(fd);
		close(fd);
	}
	free(dir);
#else
	(void)path;
#endif
}

int sor_store_save(sor_store *s, const char *path)
{
	size_t plen;
	char *tmp;
	char *io_buf;
	FILE *f;
	int rc;

	if (!s || !path || path[0] == '\0')
		return -SOR_ERR_INVALID_ARG;
	plen = strlen(path);
	tmp = (char *)malloc(plen + 16u);
	if (!tmp)
		return -SOR_ERR_NO_MEMORY;
	snprintf(tmp, plen + 16u, "%s.tmp", path);

	f = fopen(tmp, "wb");
	if (!f) {
		free(tmp);
		return -SOR_ERR_IO;
	}
	io_buf = (char *)malloc(STORE_IO_BUF);
	if (io_buf)
		setvbuf(f, io_buf, _IOFBF, STORE_IO_BUF);

	rc = sor_store_write_fp(s, f);
	if (rc == 0 && file_sync_handle(f) != 0)
		rc = -SOR_ERR_IO;
	if (fclose(f) != 0 && rc == 0)
		rc = -SOR_ERR_IO;
	free(io_buf);

	if (rc == 0 && file_atomic_replace(tmp, path) != 0)
		rc = -SOR_ERR_IO;
	if (rc != 0) {
		file_unlink_quiet(tmp);
	} else {
		dir_sync_parent(path);
		s->dirty = false;
	}
	free(tmp);
	return rc;
}

int sor_store_load(sor_store *s, const char *path,
		   struct sor_store_parse_stats *stats)
{
	FILE *f;
	char *buf = NULL;
	size_t cap = 4096u;
	size_t len = 0;
	int rc = 0;

	if (!s || !path || path[0] == '\0')
		return -SOR_ERR_INVALID_ARG;
	f = fopen(path, "rb");
	if (!f) {
		if (errno == ENOENT)
			return -SOR_ERR_NOT_FOUND;
		return -SOR_ERR_IO;
	}
	buf = (char *)malloc(cap);
	if (!buf) {
		fclose(f);
		return -SOR_ERR_NO_MEMORY;
	}
	for (;;) {
		size_t avail = cap - len;
		size_t n;
		if (avail == 0) {
			size_t ncap;
			char *nb;
			if (cap >= SOR_STORE_MAX_FILE_BYTES) {
				rc = -SOR_ERR_IO;
				break;
			}
			ncap = cap <= SOR_STORE_MAX_FILE_BYTES / 2u
				       ? cap * 2u
				       : SOR_STORE_MAX_FILE_BYTES;
			nb = (char *)realloc(buf, ncap);
			if (!nb) {
				rc = -SOR_ERR_NO_MEMORY;
				break;
			}
			buf = nb;
			cap = ncap;
			avail = cap - len;
		}
		n = fread(buf + len, 1u, avail, f);
		len += n;
		if (n < avail) {
			if (ferror(f))
				rc = -SOR_ERR_IO;
			break;
		}
	}
	fclose(f);
	if (rc == 0)
		rc = sor_store_parse(s, buf, len, stats);
	free(buf);
	return rc;
}
