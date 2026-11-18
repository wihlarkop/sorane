#ifndef SORANE_ARTWORK_FALLBACK_H
#define SORANE_ARTWORK_FALLBACK_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SORANE_ARTWORK_ID_MAX 256u
#define SORANE_ARTWORK_MAX_DIMENSION 360u
#define SORANE_ARTWORK_RGB888_CHANNELS 3u

typedef enum {
    SORANE_ARTWORK_OK = 0,
    SORANE_ARTWORK_INVALID_ARGUMENT,
    SORANE_ARTWORK_INVALID_DIMENSIONS,
    SORANE_ARTWORK_INVALID_STRIDE,
    SORANE_ARTWORK_BUFFER_TOO_SMALL
} sorane_artwork_result_t;

/*
 * Paints an original abstract Quiet Signal motif into caller-owned RGB888
 * storage. Pixels are packed R,G,B; rows advance by stride_bytes and any row
 * padding is left untouched. No allocation occurs. The caller retains and
 * releases the buffer. Dimensions are 1..360. Identifier bytes are hashed
 * with FNV-1a; at most the first 256 bytes are read, with length and truncation
 * mixed in so long IDs remain bounded and distinguishable in normal use.
 * NULL/zero-length IDs select the stable "sorane:missing-art" fallback.
 */
sorane_artwork_result_t sorane_artwork_fallback_render(
    uint8_t *pixels, size_t capacity_bytes, size_t stride_bytes,
    uint16_t width, uint16_t height, const char *stable_id,
    size_t stable_id_length);

/* Same motif and buffer contract, using the DE Hybrid cover palette. */
sorane_artwork_result_t sorane_artwork_fallback_render_warm(
    uint8_t *pixels, size_t capacity_bytes, size_t stride_bytes,
    uint16_t width, uint16_t height, const char *stable_id,
    size_t stable_id_length);

/* Stable FNV-1a digest for fixtures and caller-side cache keys. */
uint32_t sorane_artwork_fallback_digest(const uint8_t *pixels, size_t size);

#ifdef __cplusplus
}
#endif

#endif
