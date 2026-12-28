/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Memory budget and cover-decode admission control for Sorane Next.
 *
 * Pure ISO C11, zero LVGL dependencies, zero dynamic allocation.
 * Designed for the FiiO SNOWSKY DISC memory envelope: 117.5 MiB usable
 * Linux RAM, no swap/zram, and up to ~16 MiB potentially trapped in the
 * kernel HighAtomic migrate type while still counted in MemAvailable
 * (see research report C §5.1, §5.5, §6).
 */
#ifndef SORANE_MEMBUDGET_H
#define SORANE_MEMBUDGET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Default thresholds matching research report C §5.5 & §6. */
#define SOR_MEM_DEFAULT_PAGE_BYTES      4096ULL
#define SOR_MEM_DEFAULT_RESERVE_BYTES   (12ULL * 1024ULL * 1024ULL) /* 12 MiB */
#define SOR_MEM_DEFAULT_BUDGET_BYTES    (16ULL * 1024ULL * 1024ULL) /* 16 MiB */
#define SOR_MEM_DEFAULT_MAX_PIXELS      (6ULL * 1024ULL * 1024ULL)  /* 6 Mpx  */
#define SOR_MEM_DEFAULT_MAX_FILE_BYTES  (12ULL * 1024ULL * 1024ULL) /* 12 MiB */
#define SOR_MEM_DEFAULT_OUT_SIDE_PX     360U

/* Snapshot parsed from /proc/meminfo and /proc/pagetypeinfo text. */
struct sor_mem_snapshot {
	uint64_t mem_available_bytes;
	uint64_t mem_free_bytes;
	uint64_t cached_bytes;
	uint64_t buffers_bytes;
	uint64_t high_atomic_bytes;
	uint64_t usable_bytes; /* saturating(mem_available_bytes - high_atomic_bytes) */
	bool has_mem_available;
	bool has_high_atomic;
};

/* Admission policy configuration. Zero fields fall back to defaults. */
struct sor_mem_config {
	uint64_t page_bytes;     /* 0 = 4096 */
	uint64_t reserve_bytes;  /* 0 = 12 MiB kept free above decode/growth peak */
	uint64_t budget_bytes;   /* 0 = 16 MiB cap on single cover decode peak */
	uint64_t max_pixels;     /* 0 = 6 Mpx (6 * 1024 * 1024) */
	uint64_t max_file_bytes; /* 0 = 12 MiB encoded input cap */
};

enum sor_cover_codec {
	SOR_COVER_UNKNOWN = 0, /* conservative full-frame RGBA/RGB estimate */
	SOR_COVER_JPEG = 1,    /* row-by-row scanline decode estimate */
	SOR_COVER_PNG = 2      /* row-by-row streaming inflate estimate */
};

enum sor_mem_verdict {
	SOR_MEM_OK = 0,
	SOR_MEM_SKIP_LOW_MEM = 1,
	SOR_MEM_REJECT_TOO_LARGE = 2,
	SOR_MEM_REJECT_BAD_DIMS = 3,
	SOR_MEM_REJECT_OVERFLOW = 4
};

struct sor_mem_cover_check {
	enum sor_mem_verdict verdict;
	uint64_t decoded_bytes;  /* w * h * bytes_per_pixel */
	uint64_t peak_bytes;     /* estimated peak decode RAM */
	uint64_t usable_bytes;   /* snapshot usable_bytes at check time */
	uint64_t required_bytes; /* reserve_bytes + peak_bytes */
};

/* Populates *cfg with default DISC memory budget thresholds. */
void sor_mem_config_default(struct sor_mem_config *cfg);

/* Zero-initializes a memory snapshot. */
void sor_mem_snapshot_init(struct sor_mem_snapshot *snap);

/* Recomputes snap->usable_bytes = saturating(mem_available - high_atomic). */
void sor_mem_snapshot_recompute(struct sor_mem_snapshot *snap);

/*
 * Parses /proc/meminfo text into *out (MemAvailable, MemFree, Cached, Buffers).
 * Preserves existing high_atomic_bytes and recomputes usable_bytes.
 * Returns true if MemAvailable: was present and parsed.
 */
bool sor_mem_parse_meminfo(const char *text, struct sor_mem_snapshot *out);

/*
 * Parses /proc/pagetypeinfo text to sum free pages in the HighAtomic migrate
 * type across all nodes and zones (order-weighted: count * 2^order * page_bytes).
 * If page_bytes == 0, defaults to 4096.
 * Preserves meminfo fields and recomputes usable_bytes.
 * Returns true if at least one HighAtomic line was parsed.
 */
bool sor_mem_parse_pagetypeinfo(const char *text, uint64_t page_bytes,
				struct sor_mem_snapshot *out);

/*
 * Convenience helper to parse both /proc/meminfo and /proc/pagetypeinfo into
 * a fresh snapshot. pagetypeinfo_text may be NULL (high_atomic_bytes = 0).
 * Returns true if MemAvailable: was parsed.
 */
bool sor_mem_parse_all(const char *meminfo_text, const char *pagetypeinfo_text,
		       uint64_t page_bytes, struct sor_mem_snapshot *out);

/* Returns a stable lowercase token for verdict, or "invalid". */
const char *sor_mem_verdict_name(enum sor_mem_verdict verdict);

/*
 * Evaluates whether decoding a cover image fits within budget and usable RAM.
 * Uses a conservative full-frame decoded buffer estimate (safe fallback when
 * codec streaming behavior is unknown).
 * cfg may be NULL to use defaults.
 */
enum sor_mem_verdict sor_mem_check_cover(const struct sor_mem_snapshot *snap,
					 const struct sor_mem_config *cfg,
					 uint32_t w, uint32_t h,
					 uint32_t bytes_per_pixel,
					 uint64_t encoded_file_bytes);

/*
 * Extended cover admission check with codec-specific peak RAM modeling:
 *   SOR_COVER_PNG:     encoded + 2 scanlines + 64 KiB inflate + output tile
 *   SOR_COVER_JPEG:    encoded + 1 scanline + 256 KiB DCT state + output tile
 *   SOR_COVER_UNKNOWN: encoded + full decoded buffer + output tile
 * out_side_px == 0 defaults to SOR_MEM_DEFAULT_OUT_SIDE_PX (360).
 * detail may be NULL.
 */
enum sor_mem_verdict sor_mem_check_cover_ex(const struct sor_mem_snapshot *snap,
					    const struct sor_mem_config *cfg,
					    enum sor_cover_codec codec,
					    uint32_t w, uint32_t h,
					    uint32_t bytes_per_pixel,
					    uint64_t encoded_file_bytes,
					    uint32_t out_side_px,
					    struct sor_mem_cover_check *detail);

/*
 * Safe row-array growth admission helper to prevent unchecked realloc crashes.
 * Checks overflow of cur_count * elem_size, new_count * elem_size, and the
 * transient realloc peak (old_bytes + new_bytes) when growing.
 * Requires snap->usable_bytes >= reserve_bytes + transient_peak.
 * cfg may be NULL for defaults. out_new_bytes may be NULL.
 */
bool sor_mem_can_grow_bytes(const struct sor_mem_snapshot *snap,
			    const struct sor_mem_config *cfg,
			    size_t cur_count, size_t new_count,
			    size_t elem_size, size_t *out_new_bytes);

#ifdef __cplusplus
}
#endif

#endif /* SORANE_MEMBUDGET_H */
