#include "fallback.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr); \
        return EXIT_FAILURE; \
    } \
} while (0)

static int render(uint8_t *pixels, size_t capacity, size_t stride,
                  uint16_t width, uint16_t height, const char *id, size_t id_len) {
    return sorane_artwork_fallback_render(pixels, capacity, stride, width, height, id, id_len);
}

int main(void) {
    static const char album[] = "album:quiet-signal-001";
    uint8_t small[32u * 32u * 3u];
    uint8_t large[360u * 360u * 3u];
    uint8_t padded[8u * 29u];
    uint8_t guard[20u];
    char long_id[1024u];
    uint32_t digest_small;
    uint32_t digest_large;
    uint32_t missing_digest;
    size_t i;

    memset(small, 0xcc, sizeof(small));
    CHECK(render(small, sizeof(small), 32u * 3u, 32u, 32u, album, sizeof(album) - 1u) == SORANE_ARTWORK_OK);
    digest_small = sorane_artwork_fallback_digest(small, sizeof(small));
    CHECK(digest_small == UINT32_C(0x36c140fa));
    CHECK(render(small, sizeof(small), 32u * 3u, 32u, 32u, album, sizeof(album) - 1u) == SORANE_ARTWORK_OK);
    CHECK(digest_small == sorane_artwork_fallback_digest(small, sizeof(small)));

    CHECK(render(large, sizeof(large), 360u * 3u, 360u, 360u, album, sizeof(album) - 1u) == SORANE_ARTWORK_OK);
    digest_large = sorane_artwork_fallback_digest(large, sizeof(large));
    CHECK(digest_large == UINT32_C(0x289cb05b));
    CHECK(digest_large != digest_small);

    memset(padded, 0x5a, sizeof(padded));
    CHECK(render(padded, sizeof(padded), 29u, 8u, 8u, NULL, 0u) == SORANE_ARTWORK_OK);
    missing_digest = sorane_artwork_fallback_digest(padded, sizeof(padded));
    for (i = 24u; i < 29u; ++i) CHECK(padded[i] == 0x5a);
    for (i = 53u; i < 58u; ++i) CHECK(padded[i] == 0x5a);
    CHECK(render(padded, sizeof(padded), 29u, 8u, 8u, "", 0u) == SORANE_ARTWORK_OK);
    CHECK(render(padded, sizeof(padded), 29u, 8u, 8u, NULL, 0u) == SORANE_ARTWORK_OK);
    CHECK(missing_digest == sorane_artwork_fallback_digest(padded, sizeof(padded)));

    memset(guard, 0xa7, sizeof(guard));
    CHECK(render(guard + 4u, 14u, 8u, 2u, 2u, album, sizeof(album) - 1u) == SORANE_ARTWORK_OK);
    CHECK(guard[0] == 0xa7 && guard[1] == 0xa7 && guard[2] == 0xa7 && guard[3] == 0xa7);
    CHECK(guard[18] == 0xa7 && guard[19] == 0xa7);

    CHECK(render(small, sizeof(small), 32u * 3u, 0u, 32u, album, sizeof(album) - 1u) == SORANE_ARTWORK_INVALID_DIMENSIONS);
    CHECK(render(small, sizeof(small), 32u * 3u, 361u, 32u, album, sizeof(album) - 1u) == SORANE_ARTWORK_INVALID_DIMENSIONS);
    CHECK(render(small, sizeof(small), 10u, 4u, 4u, album, sizeof(album) - 1u) == SORANE_ARTWORK_INVALID_STRIDE);
    CHECK(render(small, 10u, 32u * 3u, 32u, 32u, album, sizeof(album) - 1u) == SORANE_ARTWORK_BUFFER_TOO_SMALL);
    CHECK(render(small, sizeof(small), 32u * 3u, 2u, 2u, NULL, 1u) == SORANE_ARTWORK_INVALID_ARGUMENT);
    CHECK(render(NULL, 0u, 0u, 2u, 2u, album, sizeof(album) - 1u) == SORANE_ARTWORK_INVALID_ARGUMENT);

    memset(long_id, 'x', sizeof(long_id));
    CHECK(render(small, sizeof(small), 32u * 3u, 32u, 32u, long_id, sizeof(long_id)) == SORANE_ARTWORK_OK);
    CHECK(sorane_artwork_fallback_digest(small, sizeof(small)) == UINT32_C(0xc822f738));
    CHECK(sorane_artwork_fallback_digest(NULL, 1u) == 0u);
    printf("small=%08x large=%08x long-id=%08x\n", digest_small, digest_large,
           sorane_artwork_fallback_digest(small, sizeof(small)));
    return EXIT_SUCCESS;
}
