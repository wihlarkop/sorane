#include "fallback.h"

static uint32_t fnv1a_byte(uint32_t hash, uint8_t byte) {
    return (hash ^ byte) * UINT32_C(16777619);
}

static uint32_t seed_for(const char *id, size_t length) {
    static const char missing[] = "sorane:missing-art";
    uint32_t hash = UINT32_C(2166136261);
    uint64_t encoded_length = (uint64_t)length;
    size_t used = length < SORANE_ARTWORK_ID_MAX ? length : SORANE_ARTWORK_ID_MAX;
    size_t i;

    if (id == NULL || length == 0u) {
        id = missing;
        used = sizeof(missing) - 1u;
        length = used;
    }
    for (i = 0u; i < used; ++i) {
        hash = fnv1a_byte(hash, (uint8_t)(unsigned char)id[i]);
    }
    /* Mix full length in fixed little-endian order, plus an explicit cap bit. */
    for (i = 0u; i < 8u; ++i) {
        hash = fnv1a_byte(hash, (uint8_t)(encoded_length & UINT64_C(0xff)));
        encoded_length >>= 8u;
    }
    if (used == SORANE_ARTWORK_ID_MAX) {
        hash = fnv1a_byte(hash, UINT8_C(0xa5));
    }
    return hash;
}

static int inside_segment(int32_t px, int32_t py, int32_t ax, int32_t ay,
                          int32_t bx, int32_t by, int32_t radius) {
    int64_t vx = (int64_t)bx - ax;
    int64_t vy = (int64_t)by - ay;
    int64_t wx = (int64_t)px - ax;
    int64_t wy = (int64_t)py - ay;
    int64_t length2 = vx * vx + vy * vy;
    int64_t dot = wx * vx + wy * vy;
    int64_t nearest_x;
    int64_t nearest_y;
    int64_t distance2;

    if (dot <= 0) {
        nearest_x = ax;
        nearest_y = ay;
    } else if (dot >= length2) {
        nearest_x = bx;
        nearest_y = by;
    } else {
        nearest_x = (int64_t)ax + vx * dot / length2;
        nearest_y = (int64_t)ay + vy * dot / length2;
    }
    distance2 = ((int64_t)px - nearest_x) * ((int64_t)px - nearest_x) +
                ((int64_t)py - nearest_y) * ((int64_t)py - nearest_y);
    return distance2 <= (int64_t)radius * radius;
}

static uint8_t channel(uint32_t color, unsigned shift) {
    return (uint8_t)(color >> shift);
}

static void put(uint8_t *row, size_t x, uint32_t color) {
    row[x * 3u] = channel(color, 16u);
    row[x * 3u + 1u] = channel(color, 8u);
    row[x * 3u + 2u] = channel(color, 0u);
}

static sorane_artwork_result_t render(
    uint8_t *pixels, size_t capacity_bytes, size_t stride_bytes,
    uint16_t width, uint16_t height, const char *stable_id,
    size_t stable_id_length, const uint32_t palette[4]) {
    size_t row_bytes;
    size_t needed;
    int32_t cx;
    int32_t cy;
    int32_t scale;
    int32_t ring_outer;
    int32_t ring_inner;
    int32_t line_radius;
    int32_t ax[3];
    int32_t ay[3];
    int32_t bx[3];
    int32_t by[3];
    uint32_t seed;
    uint32_t accent;
    uint32_t highlight;
    size_t y;

    if (pixels == NULL || (stable_id_length > 0u && stable_id == NULL)) {
        return SORANE_ARTWORK_INVALID_ARGUMENT;
    }
    if (width == 0u || height == 0u || width > SORANE_ARTWORK_MAX_DIMENSION ||
        height > SORANE_ARTWORK_MAX_DIMENSION) {
        return SORANE_ARTWORK_INVALID_DIMENSIONS;
    }
    row_bytes = (size_t)width * SORANE_ARTWORK_RGB888_CHANNELS;
    if (stride_bytes < row_bytes) {
        return SORANE_ARTWORK_INVALID_STRIDE;
    }
    if ((size_t)(height - 1u) > (SIZE_MAX - row_bytes) / stride_bytes) {
        return SORANE_ARTWORK_BUFFER_TOO_SMALL;
    }
    needed = (size_t)(height - 1u) * stride_bytes + row_bytes;
    if (capacity_bytes < needed) {
        return SORANE_ARTWORK_BUFFER_TOO_SMALL;
    }

    seed = seed_for(stable_id, stable_id_length);
    accent = palette[2u + ((seed >> 3u) & 1u)];
    highlight = palette[2u + ((seed >> 9u) & 1u)];
    cx = (int32_t)width / 2;
    cy = (int32_t)height / 2;
    scale = (int32_t)(width < height ? width : height);
    ring_outer = scale / 3;
    ring_inner = ring_outer > 2 ? ring_outer - (scale / 18 + 1) : 1;
    line_radius = scale / 28 + 1;

    /* Seed selects a quarter-turn; the three strokes remain inside a circle. */
    switch ((seed >> 16u) & 3u) {
    case 0u:
        ax[0] = cx - scale / 5; ay[0] = cy + scale / 5; bx[0] = cx + scale / 5; by[0] = cy - scale / 5;
        ax[1] = cx - scale / 8; ay[1] = cy - scale / 6; bx[1] = cx + scale / 8; by[1] = cy + scale / 6;
        ax[2] = cx - scale / 6; ay[2] = cy; bx[2] = cx + scale / 6; by[2] = cy;
        break;
    case 1u:
        ax[0] = cx - scale / 5; ay[0] = cy - scale / 5; bx[0] = cx + scale / 5; by[0] = cy + scale / 5;
        ax[1] = cx - scale / 6; ay[1] = cy - scale / 8; bx[1] = cx + scale / 6; by[1] = cy + scale / 8;
        ax[2] = cx; ay[2] = cy - scale / 6; bx[2] = cx; by[2] = cy + scale / 6;
        break;
    case 2u:
        ax[0] = cx - scale / 5; ay[0] = cy + scale / 5; bx[0] = cx + scale / 5; by[0] = cy - scale / 5;
        ax[1] = cx - scale / 6; ay[1] = cy + scale / 8; bx[1] = cx + scale / 6; by[1] = cy - scale / 8;
        ax[2] = cx; ay[2] = cy - scale / 6; bx[2] = cx; by[2] = cy + scale / 6;
        break;
    default:
        ax[0] = cx - scale / 5; ay[0] = cy - scale / 5; bx[0] = cx + scale / 5; by[0] = cy + scale / 5;
        ax[1] = cx - scale / 8; ay[1] = cy + scale / 6; bx[1] = cx + scale / 8; by[1] = cy - scale / 6;
        ax[2] = cx - scale / 6; ay[2] = cy; bx[2] = cx + scale / 6; by[2] = cy;
        break;
    }

    for (y = 0u; y < height; ++y) {
        uint8_t *row = pixels + y * stride_bytes;
        size_t x;
        for (x = 0u; x < width; ++x) {
            int32_t dx = (int32_t)x - cx;
            int32_t dy = (int32_t)y - cy;
            int64_t d2 = (int64_t)dx * dx + (int64_t)dy * dy;
            int64_t outer2 = (int64_t)ring_outer * ring_outer;
            int64_t inner2 = (int64_t)ring_inner * ring_inner;
            uint32_t color = palette[0];
            unsigned stroke;

            /* Restrained radial field keeps the center legible at thumbnail size. */
            if (d2 < outer2 && ((seed >> ((x / 4u + y / 4u) & 31u)) & 1u) != 0u) {
                color = palette[1];
            }
            if (d2 <= outer2 && d2 >= inner2) {
                color = accent;
            }
            for (stroke = 0u; stroke < 3u; ++stroke) {
                if (inside_segment((int32_t)x, (int32_t)y, ax[stroke], ay[stroke],
                                   bx[stroke], by[stroke], line_radius)) {
                    color = stroke == 0u ? highlight : accent;
                    break;
                }
            }
            put(row, x, color);
        }
    }
    return SORANE_ARTWORK_OK;
}

sorane_artwork_result_t sorane_artwork_fallback_render(
    uint8_t *pixels, size_t capacity_bytes, size_t stride_bytes,
    uint16_t width, uint16_t height, const char *stable_id,
    size_t stable_id_length) {
    static const uint32_t palette[4] = {
        UINT32_C(0x111820), UINT32_C(0x263741), UINT32_C(0x68c8bd), UINT32_C(0xe6c77a)
    };
    return render(pixels, capacity_bytes, stride_bytes, width, height,
                  stable_id, stable_id_length, palette);
}

sorane_artwork_result_t sorane_artwork_fallback_render_warm(
    uint8_t *pixels, size_t capacity_bytes, size_t stride_bytes,
    uint16_t width, uint16_t height, const char *stable_id,
    size_t stable_id_length) {
    static const uint32_t palette[4] = {
        UINT32_C(0x302D26), UINT32_C(0x754D3D), UINT32_C(0xE6B15F), UINT32_C(0xC8B69D)
    };
    return render(pixels, capacity_bytes, stride_bytes, width, height,
                  stable_id, stable_id_length, palette);
}

uint32_t sorane_artwork_fallback_digest(const uint8_t *pixels, size_t size) {
    uint32_t hash = UINT32_C(2166136261);
    size_t i;
    if (pixels == NULL && size != 0u) {
        return 0u;
    }
    for (i = 0u; i < size; ++i) {
        hash = fnv1a_byte(hash, pixels[i]);
    }
    return hash;
}
