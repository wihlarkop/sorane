#ifndef SORANE_DTS_DETECT_H
#define SORANE_DTS_DETECT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Pure portable C99/C11 streaming detector for DTS Coherent Acoustics bitstreams
 * disguised inside 16-bit stereo PCM (DTS-CD in WAV/FLAC/CUE, or IEC 61937
 * S/PDIF bursts). Zero dynamic allocation, zero external dependencies.
 *
 * False-positive safeguard: requires >= min_frames (default 3, minimum 2)
 * consecutive sync words spaced at a valid DTS core frame stride or IEC 61937
 * burst period before reporting SOR_DTS_DETECTED.
 */

#define SOR_DTS_DEFAULT_MIN_FRAMES 3u
#define SOR_DTS_MIN_ALLOWED_FRAMES 2u
#define SOR_DTS_WIN_LEN            12u
#define SOR_DTS_MAX_CANDS          16u

enum sor_dts_status {
	SOR_DTS_NONE = 0,
	SOR_DTS_MAYBE = 1,        /* >= 1 valid sync candidate seen, not yet confirmed */
	SOR_DTS_DETECTED = 2,     /* >= min_frames consecutive sync-spaced matches */
	SOR_DTS_INCONCLUSIVE = 3, /* truncated/incomplete input; data chunk or enough bytes not reached */
};

enum sor_dts_kind {
	SOR_DTS_KIND_NONE = 0,
	SOR_DTS_KIND_DTS16_BE,
	SOR_DTS_KIND_DTS16_LE,
	SOR_DTS_KIND_DTS14_BE,
	SOR_DTS_KIND_DTS14_LE,
	SOR_DTS_KIND_IEC61937_BE,
	SOR_DTS_KIND_IEC61937_LE,
};

struct sor_dts_result {
	enum sor_dts_status status;
	enum sor_dts_kind kind;
	uint64_t first_offset;   /* Byte offset of first confirmed sync word */
	uint32_t frame_stride;   /* Byte distance between consecutive sync words */
	uint32_t frame_count;    /* Consecutive matched frames seen */
	uint32_t sample_rate_hz; /* Decoded DTS SFREQ in Hz (0 for IEC 61937) */
};

struct sor_dts_cand {
	bool active;
	enum sor_dts_kind kind;
	uint64_t first_off;
	uint64_t next_off;
	uint32_t stride;
	uint32_t matches;
	uint32_t sample_rate_hz;
};

struct sor_dts_detector {
	uint32_t min_frames;
	uint64_t stream_pos; /* Total bytes pushed into win + already processed */
	size_t win_fill;
	uint8_t win[SOR_DTS_WIN_LEN];
	struct sor_dts_cand cands[SOR_DTS_MAX_CANDS];
	struct sor_dts_result result;
};

/* Initialize detector with default consecutive-frame threshold (3). */
void sor_dts_init(struct sor_dts_detector *d);

/* Initialize detector with explicit threshold (values < 2 are clamped to 2). */
void sor_dts_init_ex(struct sor_dts_detector *d, uint32_t min_frames);

/* Reset stream state while keeping the configured min_frames threshold. */
void sor_dts_reset(struct sor_dts_detector *d);

/*
 * Feed an arbitrary chunk of 16-bit stereo PCM bytes into the detector.
 * Chunking is invariant: feeding 1 byte at a time yields the same result as
 * feeding the entire buffer at once. Once SOR_DTS_DETECTED is reached, the
 * state is sticky until sor_dts_reset().
 */
enum sor_dts_status sor_dts_feed(struct sor_dts_detector *d, const uint8_t *buf, size_t len);

/*
 * Flush remaining partial header window bytes at EOF (allows matching a final
 * 8-byte IEC 61937 or 9-byte DTS-16 or 10-byte DTS-14 header right before EOF).
 */
enum sor_dts_status sor_dts_finish(struct sor_dts_detector *d);

/* Copy the current detection result into *out (no-op if d or out is NULL). */
void sor_dts_get_result(const struct sor_dts_detector *d, struct sor_dts_result *out);

/*
 * Convenience helper to scan a 16-bit stereo PCM LE buffer, optionally starting
 * with a RIFF/WAVE header. If a RIFF/WAVE header is present, only the "data"
 * chunk payload of a 16-bit 2-channel PCM (or WAVE_FORMAT_EXTENSIBLE PCM)
 * stream is scanned. Returns SOR_DTS_INCONCLUSIVE when input is too short or
 * a RIFF/WAVE header does not reach a valid "fmt " + "data" payload, or the
 * "data" chunk is cut off by the buffer before anything was found;
 * SOR_DTS_NONE only after a completed scan with no DTS candidate (or a valid
 * non-PCM16-stereo WAV).
 * On match, out->first_offset is relative to buf[0].
 */
enum sor_dts_status sor_dts_scan_pcm16_le(const uint8_t *buf, size_t len, struct sor_dts_result *out);

/* Return a stable human-readable name for a detected format kind. */
const char *sor_dts_kind_name(enum sor_dts_kind kind);

#ifdef __cplusplus
}
#endif

#endif /* SORANE_DTS_DETECT_H */
