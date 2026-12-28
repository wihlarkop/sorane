/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Standalone unit tests for Sorane Next memory budget & cover admission.
 * Pure ISO C11, zero LVGL dependencies, portable across Windows & Linux.
 */
#include <sorane/membudget.h>

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define MiB (1024ULL * 1024ULL)

static const char *SAMPLE_MEMINFO_NORMAL =
	"MemTotal:         120320 kB\n"
	"MemFree:           14200 kB\n"
	"MemAvailable:      46080 kB\n"
	"Buffers:            3120 kB\n"
	"Cached:            28672 kB\n"
	"SwapTotal:             0 kB\n";

static const char *SAMPLE_MEMINFO_LOW =
	"MemTotal:         120320 kB\r\n"
	"MemFree:            4096 kB\r\n"
	"MemAvailable:      18432 kB\r\n"
	"Buffers:             512 kB\r\n"
	"Cached:            10240 kB\r\n";

/* HighAtomic pages: order 0=16, 1=8, 2=4, 3=2, 4=1 -> 16+16+16+16+16 = 80 pages (320 KiB)
 * Plus second zone: order 9=8 -> 8 * 512 = 4096 pages (16 MiB).
 * Total HighAtomic = 4176 pages = 17,104,896 bytes (~16.31 MiB). */
static const char *SAMPLE_PAGETYPE_HIGH =
	"Page block order: 9\n"
	"Pages per block:  512\n"
	"\n"
	"Free pages count per migrate type at order       0      1      2      3      4      5      6      7      8      9     10\n"
	"Node    0, zone   Normal, type    Unmovable     52     20     11      4      1      0      0      0      0      0      0\n"
	"Node    0, zone   Normal, type   HighAtomic     16      8      4      2      1      0      0      0      0      0      0\n"
	"Node    0, zone  Movable, type   HighAtomic      0      0      0      0      0      0      0      0      0      8      0\n"
	"Node    0, zone   Normal, type  Reclaimable     10      5      2      0      0      0      0      0      0      0      0\n";

static const char *SAMPLE_PAGETYPE_NONE =
	"Page block order: 9\n"
	"Node    0, zone   Normal, type    Unmovable     52     20     11      4      1\n"
	"Node    0, zone   Normal, type      Movable    100     50     25     10      5\n";

static void test_parse_meminfo_and_pagetype(void)
{
	struct sor_mem_snapshot snap;
	bool ok;

	ok = sor_mem_parse_all(SAMPLE_MEMINFO_NORMAL, SAMPLE_PAGETYPE_NONE, 0, &snap);
	assert(ok);
	assert(snap.has_mem_available);
	assert(!snap.has_high_atomic);
	assert(snap.mem_available_bytes == 46080ULL * 1024ULL);
	assert(snap.mem_free_bytes == 14200ULL * 1024ULL);
	assert(snap.buffers_bytes == 3120ULL * 1024ULL);
	assert(snap.cached_bytes == 28672ULL * 1024ULL);
	assert(snap.high_atomic_bytes == 0);
	assert(snap.usable_bytes == 46080ULL * 1024ULL);

	/* Realistic Disco! trap: "18 MiB MemAvailable" minus ~16.31 MiB HighAtomic = ~1.69 MiB usable! */
	ok = sor_mem_parse_all(SAMPLE_MEMINFO_LOW, SAMPLE_PAGETYPE_HIGH, 4096, &snap);
	assert(ok);
	assert(snap.has_high_atomic);
	assert(snap.high_atomic_bytes == 4176ULL * 4096ULL);
	assert(snap.mem_available_bytes == 18ULL * MiB);
	assert(snap.usable_bytes == (18ULL * MiB) - (4176ULL * 4096ULL));
	assert(snap.usable_bytes < 2ULL * MiB);

	/* Saturation at 0 when HighAtomic exceeds MemAvailable. */
	ok = sor_mem_parse_all("MemAvailable: 8192 kB\n", SAMPLE_PAGETYPE_HIGH, 4096, &snap);
	assert(ok);
	assert(snap.usable_bytes == 0);

	/* Missing MemAvailable returns false and handles NULL safely. */
	assert(!sor_mem_parse_meminfo("MemFree: 1000 kB\n", &snap));
	assert(!snap.has_mem_available);
	assert(!sor_mem_parse_meminfo(NULL, &snap));
	assert(!sor_mem_parse_meminfo(SAMPLE_MEMINFO_NORMAL, NULL));
	assert(!sor_mem_parse_pagetypeinfo(NULL, 4096, &snap));
	assert(!sor_mem_parse_pagetypeinfo(SAMPLE_PAGETYPE_HIGH, 4096, NULL));

	/* Custom page size (e.g., 16 KiB pages). */
	ok = sor_mem_parse_pagetypeinfo(SAMPLE_PAGETYPE_HIGH, 16384, &snap);
	assert(ok);
	assert(snap.high_atomic_bytes == 4176ULL * 16384ULL);
	assert(snap.usable_bytes == 0);

	/* Malformed huge order list must saturate cleanly without UB. */
	ok = sor_mem_parse_pagetypeinfo("Node 0, zone Normal, type HighAtomic 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n",
					4096, &snap);
	assert(ok);
	assert(snap.high_atomic_bytes == UINT64_MAX);
	assert(snap.usable_bytes == 0);
}

static void test_cover_admission(void)
{
	struct sor_mem_snapshot snap;
	struct sor_mem_cover_check d;
	enum sor_mem_verdict v;

	assert(strcmp(sor_mem_verdict_name(SOR_MEM_OK), "ok") == 0);
	assert(strcmp(sor_mem_verdict_name(SOR_MEM_SKIP_LOW_MEM), "skip_low_mem") == 0);
	assert(strcmp(sor_mem_verdict_name(SOR_MEM_REJECT_TOO_LARGE), "reject_too_large") == 0);
	assert(strcmp(sor_mem_verdict_name(SOR_MEM_REJECT_BAD_DIMS), "reject_bad_dims") == 0);
	assert(strcmp(sor_mem_verdict_name(SOR_MEM_REJECT_OVERFLOW), "reject_overflow") == 0);
	assert(strcmp(sor_mem_verdict_name((enum sor_mem_verdict)99), "invalid") == 0);

	sor_mem_snapshot_init(&snap);
	snap.mem_available_bytes = 45ULL * MiB;
	snap.high_atomic_bytes = 0;
	sor_mem_snapshot_recompute(&snap);

	/* Bad dimensions. */
	assert(sor_mem_check_cover(&snap, NULL, 0, 500, 4, 100000) == SOR_MEM_REJECT_BAD_DIMS);
	assert(sor_mem_check_cover(&snap, NULL, 500, 0, 4, 100000) == SOR_MEM_REJECT_BAD_DIMS);
	assert(sor_mem_check_cover(&snap, NULL, 500, 500, 0, 100000) == SOR_MEM_REJECT_BAD_DIMS);
	assert(sor_mem_check_cover(&snap, NULL, 500, 500, 32, 100000) == SOR_MEM_REJECT_BAD_DIMS);

	/* Overflow dimensions: 0xFFFFFFFF x 0xFFFFFFFF x 4. */
	assert(sor_mem_check_cover(&snap, NULL, 0xFFFFFFFFU, 0xFFFFFFFFU, 4, 1024) == SOR_MEM_REJECT_OVERFLOW);

	/* Pixel cap (> 6 Mpx) and file size cap (> 12 MiB). */
	assert(sor_mem_check_cover(&snap, NULL, 3000, 3000, 4, 1024) == SOR_MEM_REJECT_TOO_LARGE);
	assert(sor_mem_check_cover(&snap, NULL, 1000, 1000, 4, 13ULL * MiB) == SOR_MEM_REJECT_TOO_LARGE);

	/* Normal 1000x1000 RGBA cover, 500 KiB file -> ~4.8 MiB conservative peak, fits easily. */
	v = sor_mem_check_cover_ex(&snap, NULL, SOR_COVER_UNKNOWN, 1000, 1000, 4, 512 * 1024, 360, &d);
	assert(v == SOR_MEM_OK);
	assert(d.decoded_bytes == 4000000ULL);
	assert(d.peak_bytes > d.decoded_bytes);
	assert(d.peak_bytes < 16ULL * MiB);

	/* Large 2400x2400 (5.76 Mpx, under 6 Mpx cap) PNG:
	 *   Conservative full-frame: 23 MB RGBA + 3 MB file > 16 MiB budget -> REJECT_TOO_LARGE.
	 *   Row-by-row PNG decode: 3 MB file + 2 scanlines + 64 KiB + 0.5 MiB ~ 3.6 MiB -> OK! */
	assert(sor_mem_check_cover(&snap, NULL, 2400, 2400, 4, 3ULL * MiB) == SOR_MEM_REJECT_TOO_LARGE);
	v = sor_mem_check_cover_ex(&snap, NULL, SOR_COVER_PNG, 2400, 2400, 4, 3ULL * MiB, 360, &d);
	assert(v == SOR_MEM_OK);
	assert(d.peak_bytes < 4ULL * MiB);

	/* Same 2400x2400 as row-by-row JPEG also fits easily. */
	v = sor_mem_check_cover_ex(&snap, NULL, SOR_COVER_JPEG, 2400, 2400, 3, 2ULL * MiB, 360, &d);
	assert(v == SOR_MEM_OK);
	assert(d.peak_bytes < 3ULL * MiB);

	/* Low usable RAM (18 MiB MemAvailable minus ~16.3 MiB HighAtomic) skips even small covers. */
	assert(sor_mem_parse_all(SAMPLE_MEMINFO_LOW, SAMPLE_PAGETYPE_HIGH, 4096, &snap));
	v = sor_mem_check_cover_ex(&snap, NULL, SOR_COVER_JPEG, 600, 600, 3, 100 * 1024, 360, &d);
	assert(v == SOR_MEM_SKIP_LOW_MEM);
	assert(d.usable_bytes < d.required_bytes);

	/* NULL snapshot safely skips as low mem instead of dereferencing NULL. */
	assert(sor_mem_check_cover(NULL, NULL, 360, 360, 4, 50000) == SOR_MEM_SKIP_LOW_MEM);

	/* Borderline usable RAM: 14 MiB usable allows 1.5 MiB JPEG? No, 12 + 1.5 = 13.5 <= 14 -> OK;
	 * 12 MiB usable rejects it (12 < 13.5). */
	sor_mem_snapshot_init(&snap);
	snap.mem_available_bytes = 14ULL * MiB;
	sor_mem_snapshot_recompute(&snap);
	assert(sor_mem_check_cover_ex(&snap, NULL, SOR_COVER_JPEG, 600, 600, 3, 100 * 1024, 360, NULL) == SOR_MEM_OK);
	snap.mem_available_bytes = 12ULL * MiB;
	sor_mem_snapshot_recompute(&snap);
	assert(sor_mem_check_cover_ex(&snap, NULL, SOR_COVER_JPEG, 600, 600, 3, 100 * 1024, 360, NULL) == SOR_MEM_SKIP_LOW_MEM);
}

static void test_can_grow_bytes(void)
{
	struct sor_mem_snapshot snap;
	size_t new_bytes = 0;

	sor_mem_snapshot_init(&snap);
	snap.mem_available_bytes = 20ULL * MiB;
	sor_mem_snapshot_recompute(&snap);

	/* Invalid inputs. */
	assert(!sor_mem_can_grow_bytes(NULL, NULL, 0, 10, 44, &new_bytes));
	assert(!sor_mem_can_grow_bytes(&snap, NULL, 0, 10, 0, &new_bytes));

	/* Overflow multiplication. */
	assert(!sor_mem_can_grow_bytes(&snap, NULL, 0, SIZE_MAX, 44, &new_bytes));
	assert(!sor_mem_can_grow_bytes(&snap, NULL, SIZE_MAX, 10, 44, &new_bytes));

	/* Shrink / no-op always allowed when valid. */
	assert(sor_mem_can_grow_bytes(&snap, NULL, 100, 50, 44, &new_bytes));
	assert(new_bytes == 50U * 44U);

	/* 54.5k rows -> 65.5k rows (44 bytes each): old=2.40 MB, new=2.88 MB, transient=5.28 MB.
	 * With 12 MiB reserve, requires ~17.28 MiB -> fits in 20 MiB, fails in 16 MiB! */
	assert(sor_mem_can_grow_bytes(&snap, NULL, 54500, 65536, 44, &new_bytes));
	assert(new_bytes == 65536U * 44U);

	snap.mem_available_bytes = 16ULL * MiB;
	sor_mem_snapshot_recompute(&snap);
	assert(!sor_mem_can_grow_bytes(&snap, NULL, 54500, 65536, 44, &new_bytes));
	assert(new_bytes == 0);
}

int main(void)
{
	test_parse_meminfo_and_pagetype();
	test_cover_admission();
	test_can_grow_bytes();
	puts("test_membudget: ok");
	return 0;
}
