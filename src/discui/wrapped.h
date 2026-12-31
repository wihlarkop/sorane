/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Offline "Sorane Wrapped" listening recap aggregator and JSON/SVG exporter.
 *
 * Pure ISO C11 / POSIX: zero LVGL or MPD dependencies so it compiles and
 * runs cleanly in host unit tests as well as on the FiiO SNOWSKY DISC.
 */
#pragma once

#include <sorane/types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WRAPPED_TOP_MAX          5
#define WRAPPED_NAME_MAX         128
#define WRAPPED_SUB_MAX          96
#define WRAPPED_ARCH_MAX         32
#define WRAPPED_ARCH_DESC_MAX    96
#define WRAPPED_PERIOD_LABEL_MAX 32
#define WRAPPED_EXPORT_MIN_BYTES (64ULL * 1024ULL)

enum wrapped_period {
	WRAPPED_MONTH = 0,
	WRAPPED_YEAR = 1,
	WRAPPED_ALL = 2,
};

struct wrapped_item {
	char name[WRAPPED_NAME_MAX];
	char sub[WRAPPED_SUB_MAX]; /* artist for album/track, empty for artist */
	uint32_t plays;
	uint64_t seconds;
};

struct wrapped_summary {
	enum wrapped_period period;
	enum sor_status status;
	int err_code;          /* enum sor_err_code */
	bool clock_unset;      /* true when Month/Year requested and tm_year + 1900 < 2024 */
	bool has_data;         /* true when total_plays > 0 || total_seconds > 0 */
	char period_label[WRAPPED_PERIOD_LABEL_MAX];
	char file_stem[32];    /* e.g. "wrapped-2027-01", "wrapped-2027", "wrapped-all-time" */

	uint64_t total_seconds;
	uint32_t total_plays;
	uint32_t longest_streak_days;
	uint8_t busiest_hour;  /* 0..23 */
	bool has_busiest_hour;
	uint64_t hour_seconds[24];

	char archetype[WRAPPED_ARCH_MAX];
	char archetype_desc[WRAPPED_ARCH_DESC_MAX];

	int n_artists;
	struct wrapped_item top_artists[WRAPPED_TOP_MAX];
	int n_albums;
	struct wrapped_item top_albums[WRAPPED_TOP_MAX];
	int n_tracks;
	struct wrapped_item top_tracks[WRAPPED_TOP_MAX];

	uint32_t files_read;
	uint32_t lines_valid;
	uint32_t lines_skipped;
};

struct wrapped_export_result {
	enum sor_status status;
	int err_code; /* enum sor_err_code */
	int err_no;
	char json_path[512];
	char svg_path[512];
};

/*
 * Streams YYYY-MM.tsv files inside listening_dir and aggregates summary metrics
 * for `period` using bounded memory. If `now == 0`, uses time(NULL).
 */
void wrapped_aggregate_dir(const char *listening_dir, enum wrapped_period period,
			   time_t now, struct wrapped_summary *out);

/* Convenience wrapper reading from <disc_music_root()>/.discfw/listening. */
void wrapped_aggregate(enum wrapped_period period, time_t now,
		       struct wrapped_summary *out);

/* Formats a duration (seconds) into compact human text ("14h 32m", "45m", "28s"). */
const char *wrapped_fmt_duration(uint64_t seconds, char *buf, size_t len);

/* Strict JSON string escaping (without outer quotes). Returns required length excl. NUL. */
size_t wrapped_escape_json(const char *src, char *dst, size_t cap);

/* Strict XML/SVG escaping (strips control chars, escapes & < > " '). Returns required length excl. NUL. */
size_t wrapped_escape_xml(const char *src, char *dst, size_t cap);

/* Formats summary into secret-free JSON using snprintf semantics. */
int wrapped_format_json(const struct wrapped_summary *s, char *buf, size_t len);

/* Formats summary into a standalone 600x600 SVG card using snprintf semantics. */
int wrapped_format_svg(const struct wrapped_summary *s, char *buf, size_t len);

/* Atomically writes data[0..len) to path (temp file + fflush + fsync + rename + dir fsync). */
int wrapped_write_atomic(const char *path, const char *data, size_t len);

/* Exports JSON + SVG into dir after checking statvfs headroom (if min_free_bytes > 0). */
struct wrapped_export_result wrapped_export_to_dir(const struct wrapped_summary *s,
						   const char *dir,
						   uint64_t min_free_bytes);

/* Exports JSON + SVG to <disc_music_root()>/.discfw/wrapped/ using disc_card_writable()/restore(). */
struct wrapped_export_result wrapped_export_sd(const struct wrapped_summary *s);

#ifdef __cplusplus
}
#endif
