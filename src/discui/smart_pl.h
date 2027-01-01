/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Pure C Smart Playlists engine (no LVGL dependency).
 *
 * Streams tracks one at a time through a bounded min-heap or Algorithm R
 * reservoir (max SMART_PL_MAX_TRACKS entries) and optional bounded history
 * hash set (max 128 KiB) so memory stays strictly bounded on 54k+ libraries.
 * Never invokes MPD's `sort` command.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SMART_PL_MAX_TRACKS 200
#define SMART_PL_URI_MAX 1024
#define SMART_PL_STR_MAX 128
#define SMART_PL_HIST_MAX_SLOTS 16384u /* 16384 * 8 B = 128 KiB hard ceiling */

enum smart_pl_rule {
	SMART_PL_RECENTLY_ADDED = 0,
	SMART_PL_FAVS_UNPLAYED = 1,
	SMART_PL_HIRES = 2,
	SMART_PL_QUICK_TRACKS = 3,
	SMART_PL_90S = 4,
	SMART_PL_FORGOTTEN_GEMS = 5,
	SMART_PL_RULE_COUNT = 6,
};

enum smart_pl_status {
	SMART_PL_DONE = 0,
	SMART_PL_EMPTY = 1,
	SMART_PL_CANCELLED = 2,
	SMART_PL_FAILED = 3,
	SMART_PL_UNAVAILABLE = 4,
};

struct smart_pl_rule_info {
	enum smart_pl_rule rule;
	const char *id;
	const char *name;
	const char *desc;
	const char *default_playlist_name;
};

/* Borrowed view of one streamed track (zero heap allocation per song). */
struct smart_pl_song {
	const char *uri;
	const char *title;
	const char *artist;
	const char *album;
	const char *date;
	const char *format;   /* optional MPD format string "rate:bits:channels" */
	unsigned duration_ms;
	int year;             /* optional; parsed from `date` when <= 0 */
	unsigned sample_rate; /* optional; parsed from `format` when 0 */
	unsigned bits;        /* optional; parsed from `format` when 0 */
	int64_t last_modified;
	int64_t added;
};

/* Bounded entry retained in the smart playlist heap or reservoir. */
struct smart_pl_entry {
	char uri[SMART_PL_URI_MAX];
	char title[SMART_PL_STR_MAX];
	char artist[SMART_PL_STR_MAX];
	char album[SMART_PL_STR_MAX];
	unsigned duration_ms;
	int64_t timestamp;
	uint64_t seq;
};

struct smart_pl_list {
	enum smart_pl_rule rule;
	enum smart_pl_status status;
	struct smart_pl_entry *entries;
	int count;
	int cap;
	size_t scanned;
	size_t matched;
};

struct smart_pl_uriset {
	uint64_t *slots;
	size_t cap;
	size_t count;
	bool truncated;
};

struct smart_pl_opts {
	int max_tracks;            /* <= 0 uses SMART_PL_MAX_TRACKS; clamped to SMART_PL_MAX_TRACKS */
	uint64_t seed;             /* 0 uses deterministic default seed */
	time_t now;                /* 0 uses time(NULL) */
	const char *listening_dir; /* NULL uses "<disc_music_root()>/.discfw/listening" */
	const char *const *fav_uris;
	int fav_count;
	volatile bool *cancel;     /* optional external cancel flag */
};

struct smart_pl_builder {
	enum smart_pl_rule rule;
	int cap;
	uint64_t seed;
	uint64_t rng;
	uint64_t seen_matches;
	size_t scanned;
	struct smart_pl_entry *items;
	int count;
	struct smart_pl_uriset hist_set;
	struct smart_pl_uriset fav_set;
	bool use_hist;
	bool use_favs;
	bool failed;
	bool cancelled;
	volatile bool *ext_cancel;
};

typedef int (*smart_pl_save_fn)(const char *name, char *const *uris, int n, void *ctx);

const struct smart_pl_rule_info *smart_pl_rule_info(enum smart_pl_rule rule);
int smart_pl_rule_count(void);
const char *smart_pl_status_name(enum smart_pl_status status);

/* Bounded URI hash set helpers. */
void smart_pl_uriset_free(struct smart_pl_uriset *s);
bool smart_pl_uriset_add(struct smart_pl_uriset *s, const char *uri);
bool smart_pl_uriset_has(const struct smart_pl_uriset *s, const char *uri);

/* Listening TSV streaming helpers (YYYY-MM.tsv). */
int smart_pl_load_history_file(struct smart_pl_uriset *out, FILE *f,
			       time_t cutoff, time_t max_ts, bool require_counted);
int smart_pl_load_recent_history(struct smart_pl_uriset *out, const char *listening_dir,
				 time_t now, int days, bool require_counted);

/* Format and rule predicates. */
void smart_pl_parse_format(const char *fmt, unsigned *rate_out, unsigned *bits_out);
bool smart_pl_is_hires(const struct smart_pl_song *song);
bool smart_pl_matches_song(enum smart_pl_rule rule, const struct smart_pl_song *song,
			   const struct smart_pl_uriset *hist_set,
			   const struct smart_pl_uriset *fav_set);

/* Streaming builder API (O(cap) memory regardless of library size). */
bool smart_pl_begin(struct smart_pl_builder *b, enum smart_pl_rule rule,
		    const struct smart_pl_opts *opts);
bool smart_pl_feed(struct smart_pl_builder *b, const struct smart_pl_song *song);
void smart_pl_cancel(struct smart_pl_builder *b);
enum smart_pl_status smart_pl_finish(struct smart_pl_builder *b, struct smart_pl_list *out);
void smart_pl_list_free(struct smart_pl_list *list);

const char *smart_pl_entry_label(const struct smart_pl_entry *e, char *buf, size_t len);

/* Direct favorites filter for Rule 2 (avoids full library scan). */
enum smart_pl_status smart_pl_filter_favs(const char *const *fav_uris, int fav_count,
					  const struct smart_pl_opts *opts,
					  char ***uris_out, int *count_out);

/* Convenience streaming runner over an open MPD database file (mpddb_read). */
enum smart_pl_status smart_pl_build_from_mpddb(enum smart_pl_rule rule,
					       const struct smart_pl_opts *opts,
					       FILE *db_fp,
					       struct smart_pl_list *out);

/* Save built list as a stored .m3u playlist (or via caller-provided MPD helper). */
enum smart_pl_status smart_pl_save_m3u(const struct smart_pl_list *list,
				       const char *playlist_dir,
				       const char *name, bool replace);
enum smart_pl_status smart_pl_save_with(const struct smart_pl_list *list,
					const char *name,
					smart_pl_save_fn save_fn, void *ctx);

#ifdef __cplusplus
}
#endif
