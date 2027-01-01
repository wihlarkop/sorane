/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Shared-memory stereo audio level meter contract between disc_eq (producer)
 * and discui (consumer). Fixed-size, lock-free seqlock layout using 32-bit
 * atomics only so no libatomic dependency is needed on MIPS32r5.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DISC_METER_MAGIC    0x444D5452u /* "DMTR" */
#define DISC_METER_VERSION  1u
#define DISC_METER_BANDS    4
#define DISC_METER_STALE_MS 500u
#define DISC_METER_SHM_NAME "disc_meter"

struct disc_meter {
	uint32_t magic;
	uint32_t version;
	uint32_t seq;            /* seqlock: odd while writer updates, even when stable */
	uint32_t consumer_hb_ms; /* monotonic ms from active UI consumer; 0 = inactive */
	uint32_t last_audio_lo;  /* monotonic ms of last audio frame (low 32 bits) */
	uint32_t last_audio_hi;  /* monotonic ms of last audio frame (high 32 bits) */
	uint16_t peak_l;         /* 0..65535 linear full-scale */
	uint16_t peak_r;         /* 0..65535 linear full-scale */
	uint16_t rms_l;          /* 0..65535 linear full-scale */
	uint16_t rms_r;          /* 0..65535 linear full-scale */
	uint16_t band_l[DISC_METER_BANDS]; /* bass, low-mid, high-mid, treble */
	uint16_t band_r[DISC_METER_BANDS];
	uint32_t rate;           /* sample rate in Hz (informational) */
	uint32_t reserved[3];    /* zeroed, reserved for future fields */
};

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(struct disc_meter) == 64, "struct disc_meter must remain 64 bytes");
#endif

struct disc_meter_sample {
	uint64_t last_audio_ms;
	uint16_t peak_l;
	uint16_t peak_r;
	uint16_t rms_l;
	uint16_t rms_r;
	uint16_t band_l[DISC_METER_BANDS];
	uint16_t band_r[DISC_METER_BANDS];
	uint32_t rate;
};

static inline bool disc_meter_read(const struct disc_meter *m, struct disc_meter_sample *out)
{
	if (!m || !out)
		return false;
	if (__atomic_load_n(&m->magic, __ATOMIC_ACQUIRE) != DISC_METER_MAGIC ||
	    __atomic_load_n(&m->version, __ATOMIC_ACQUIRE) != DISC_METER_VERSION)
		return false;

	for (int attempt = 0; attempt < 3; attempt++) {
		uint32_t s1 = __atomic_load_n(&m->seq, __ATOMIC_ACQUIRE);
		if (s1 & 1u)
			continue;

		uint32_t lo = __atomic_load_n(&m->last_audio_lo, __ATOMIC_RELAXED);
		uint32_t hi = __atomic_load_n(&m->last_audio_hi, __ATOMIC_RELAXED);
		out->last_audio_ms = ((uint64_t)hi << 32) | lo;
		out->peak_l = __atomic_load_n(&m->peak_l, __ATOMIC_RELAXED);
		out->peak_r = __atomic_load_n(&m->peak_r, __ATOMIC_RELAXED);
		out->rms_l = __atomic_load_n(&m->rms_l, __ATOMIC_RELAXED);
		out->rms_r = __atomic_load_n(&m->rms_r, __ATOMIC_RELAXED);
		for (int k = 0; k < DISC_METER_BANDS; k++) {
			out->band_l[k] = __atomic_load_n(&m->band_l[k], __ATOMIC_RELAXED);
			out->band_r[k] = __atomic_load_n(&m->band_r[k], __ATOMIC_RELAXED);
		}
		out->rate = __atomic_load_n(&m->rate, __ATOMIC_RELAXED);

		__atomic_thread_fence(__ATOMIC_ACQUIRE);
		uint32_t s2 = __atomic_load_n(&m->seq, __ATOMIC_RELAXED);
		if (s1 == s2)
			return true;
	}
	return false;
}
