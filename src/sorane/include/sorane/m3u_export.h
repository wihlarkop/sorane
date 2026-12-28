/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Safe UTF-8 .m3u8 playlist exporter (#EXTM3U / #EXTINF).
 * Pure portable ISO C11: zero LVGL or MPD dependencies.
 */
#ifndef SORANE_M3U_EXPORT_H
#define SORANE_M3U_EXPORT_H

#include <sorane/types.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

struct sor_m3u_entry {
	const char *uri;   /* required; empty/control-char URIs are skipped */
	const char *title; /* optional; CR/LF/control chars stripped in #EXTINF */
	int duration_sec;  /* < 0 = unknown / omitted unless title is present */
};

struct sor_m3u_export_opts {
	bool crlf;              /* false = LF ("\n"), true = CRLF ("\r\n") */
	bool write_bom;         /* optional UTF-8 BOM prefix */
	bool strip_file_scheme; /* strip leading "file://" from URI */
	const char *strip_prefix; /* optional prefix to strip (e.g. "/media/sd/") */
	const char *base_dir;   /* optional directory for relative path conversion */
};

struct sor_m3u_export_stats {
	size_t requested;
	size_t exported;
	size_t skipped;
	enum sor_status status; /* SOR_DONE or SOR_PARTIAL when skipped > 0 */
	int code;               /* SOR_ERR_NONE or SOR_ERR_PARTIAL_ITEMS */
};

/*
 * Formats entries as UTF-8 #EXTM3U / #EXTINF into buf using snprintf
 * semantics: returns required length excluding NUL, NUL-terminating when
 * buf != NULL && len > 0. Returns -1 on invalid arguments or int overflow.
 * Populates *stats (if non-NULL) with explicit exported/skipped counts.
 */
int sor_m3u_format(const struct sor_m3u_entry *entries, size_t count,
		   const struct sor_m3u_export_opts *opts,
		   char *buf, size_t len,
		   struct sor_m3u_export_stats *stats);

/* Writes UTF-8 .m3u8 content directly to f. Returns 0 or -SOR_ERR_*. */
int sor_m3u_write_fp(const struct sor_m3u_entry *entries, size_t count,
		     const struct sor_m3u_export_opts *opts,
		     FILE *f,
		     struct sor_m3u_export_stats *stats);

/*
 * Atomically writes UTF-8 .m3u8 content to path (temp file + flush +
 * fsync/_commit + atomic rename/MoveFileExA). Returns 0 on I/O success
 * (check stats->status for SOR_PARTIAL) or negative -SOR_ERR_*.
 */
int sor_m3u_write_file(const char *path,
		       const struct sor_m3u_entry *entries, size_t count,
		       const struct sor_m3u_export_opts *opts,
		       struct sor_m3u_export_stats *stats);

#ifdef __cplusplus
}
#endif

#endif /* SORANE_M3U_EXPORT_H */
