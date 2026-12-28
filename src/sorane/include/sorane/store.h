/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Small, bounded, versioned persistence store ("sorane_state") for features
 * discfw lacks: favorites, play history (recent / most played), resume
 * bookmarks, and core playback metadata (queue_origin, per-playlist
 * pl_order / pl_mode).
 *
 * Pure portable ISO C11: zero LVGL or MPD dependencies.
 */
#ifndef SORANE_STORE_H
#define SORANE_STORE_H

#include <sorane/types.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SOR_STORE_VERSION 1u

#define SOR_STORE_MAX_FAV 4096u
#define SOR_STORE_MAX_HIST 2048u
#define SOR_STORE_MAX_BOOKMARKS 256u
#define SOR_STORE_MAX_PLAYLIST_META 256u

#define SOR_STORE_MAX_URI 1024u
#define SOR_STORE_MAX_ORIGIN 1100u
#define SOR_STORE_MAX_PL_NAME 256u
#define SOR_STORE_MAX_PL_VAL 64u
#define SOR_STORE_MAX_FILE_BYTES (16u << 20)

struct sor_store_caps {
	size_t max_fav;       /* 0 = SOR_STORE_MAX_FAV; clamped to hard bound */
	size_t max_hist;      /* 0 = SOR_STORE_MAX_HIST; clamped to hard bound */
	size_t max_bookmarks; /* 0 = SOR_STORE_MAX_BOOKMARKS; clamped to hard bound */
	size_t max_pl_meta;   /* 0 = SOR_STORE_MAX_PLAYLIST_META; clamped to hard bound */
};

struct sor_fav_entry {
	char *uri;
	int64_t added_at;
};

struct sor_hist_entry {
	char *uri;
	uint32_t play_count;
	int64_t last_played;
};

struct sor_bookmark_entry {
	char *uri;
	uint32_t position_ms;
	int64_t updated_at;
};

struct sor_pl_meta {
	char *playlist;
	char *pl_order;
	char *pl_mode;
};

struct sor_store_parse_stats {
	uint32_t version;         /* parsed header version, or 0 if missing */
	bool header_found;
	size_t loaded_records;    /* valid known records applied */
	size_t unknown_records;   /* forward-compatible unknown record tags skipped */
	size_t malformed_lines;   /* corrupt/truncated/invalid lines skipped */
	size_t dropped_over_cap;  /* valid records dropped/evicted due to cap */
};

typedef struct sor_store sor_store;

/* --- Lifecycle --- */

sor_store *sor_store_new(const struct sor_store_caps *caps);
void sor_store_free(sor_store *s);
void sor_store_clear(struct sor_store *s);
bool sor_store_is_dirty(const struct sor_store *s);
void sor_store_mark_clean(struct sor_store *s);
uint32_t sor_store_revision(const struct sor_store *s);

/* --- Favorites --- */

/*
 * Adds uri to favorites (or updates nothing if already present).
 * Returns 0 on success, or negative -SOR_ERR_* (e.g. -SOR_ERR_QUEUE_FULL when
 * at the favorites cap, -SOR_ERR_INVALID_ARG for empty/overlong uri).
 */
int sor_store_fav_add(sor_store *s, const char *uri, int64_t added_at);
bool sor_store_fav_remove(sor_store *s, const char *uri);
bool sor_store_fav_has(const sor_store *s, const char *uri);

/*
 * Toggles favorite state for uri. On success returns 0 and writes the new
 * state to *is_fav_out (if non-NULL). Returns negative -SOR_ERR_* on error.
 */
int sor_store_fav_toggle(sor_store *s, const char *uri, int64_t now,
			 bool *is_fav_out);

size_t sor_store_fav_count(const sor_store *s);
const struct sor_fav_entry *sor_store_fav_at(const sor_store *s, size_t idx);

/* --- Play history (recently played / most played) --- */

/*
 * Increments play_count and sets last_played for uri.
 * When at max_hist, evicts the entry with the lowest play_count (tie-broken
 * by oldest last_played) so RAM and disk usage stay bounded.
 */
int sor_store_hist_record(sor_store *s, const char *uri, int64_t played_at);
const struct sor_hist_entry *sor_store_hist_get(const sor_store *s,
						const char *uri);
bool sor_store_hist_remove(sor_store *s, const char *uri);
void sor_store_hist_clear(sor_store *s);
size_t sor_store_hist_count(const sor_store *s);

/*
 * Writes borrowed entry pointers sorted by last_played desc, play_count desc,
 * uri asc. Returns number of entries written (<= max_out).
 */
size_t sor_store_hist_recent(const sor_store *s,
			     const struct sor_hist_entry **out,
			     size_t max_out);

/*
 * Writes borrowed entry pointers sorted by play_count desc, last_played desc,
 * uri asc. Returns number of entries written (<= max_out).
 */
size_t sor_store_hist_most_played(const sor_store *s,
				  const struct sor_hist_entry **out,
				  size_t max_out);

/* --- Resume bookmarks --- */

/*
 * Sets or updates a resume bookmark (position in ms) for uri.
 * When at max_bookmarks, evicts the entry with the oldest updated_at.
 */
int sor_store_bookmark_set(sor_store *s, const char *uri, uint32_t position_ms,
			   int64_t updated_at);
bool sor_store_bookmark_get(const sor_store *s, const char *uri,
			    uint32_t *position_ms_out, int64_t *updated_at_out);
bool sor_store_bookmark_clear(sor_store *s, const char *uri);
size_t sor_store_bookmark_count(const sor_store *s);
const struct sor_bookmark_entry *sor_store_bookmark_at(const sor_store *s,
						       size_t idx);

/* --- Core playback metadata --- */

/* Sets queue_origin (NULL or "" clears it). */
int sor_store_set_queue_origin(sor_store *s, const char *origin);
/* Returns current queue_origin (never NULL; "" when unset). */
const char *sor_store_get_queue_origin(const sor_store *s);

/*
 * Sets per-playlist pl_order and pl_mode metadata.
 * If both pl_order and pl_mode are NULL or empty, removes the playlist entry.
 * When at max_pl_meta, evicts the oldest entry (index 0).
 */
int sor_store_set_pl_meta(sor_store *s, const char *playlist,
			  const char *pl_order, const char *pl_mode);
const struct sor_pl_meta *sor_store_get_pl_meta(const sor_store *s,
						const char *playlist);
bool sor_store_remove_pl_meta(sor_store *s, const char *playlist);
size_t sor_store_pl_meta_count(const sor_store *s);
const struct sor_pl_meta *sor_store_pl_meta_at(const sor_store *s, size_t idx);

/* --- Serialization & persistence --- */

/*
 * Formats the entire store in the versioned "sorane_state 1" tab/percent-
 * escaped text format using snprintf semantics: returns required length
 * excluding NUL (NUL-terminating when buf != NULL && len > 0), or -1 on
 * invalid arguments or overflow.
 */
int sor_store_format(const sor_store *s, char *buf, size_t len);

/* Writes the serialized store to f. Returns 0 or negative -SOR_ERR_*. */
int sor_store_write_fp(const sor_store *s, FILE *f);

/*
 * Parses versioned text into s, replacing current contents and clearing dirty.
 * Unknown record tags and malformed/truncated lines are skipped gracefully
 * and counted in *stats (if non-NULL). An unsupported sorane_state version
 * header fails with -SOR_ERR_STALE_VERSION without modifying s.
 */
int sor_store_parse(sor_store *s, const char *text, size_t len,
		    struct sor_store_parse_stats *stats);

/*
 * Atomically writes s to path (temp file + flush + fsync/_commit + rename /
 * MoveFileExA). Clears dirty flag on success.
 */
int sor_store_save(sor_store *s, const char *path);

/*
 * Reads and parses path into s (guarded by SOR_STORE_MAX_FILE_BYTES).
 * Returns 0 on success, -SOR_ERR_NOT_FOUND if absent, or negative -SOR_ERR_*.
 */
int sor_store_load(sor_store *s, const char *path,
		   struct sor_store_parse_stats *stats);

#ifdef __cplusplus
}
#endif

#endif /* SORANE_STORE_H */
