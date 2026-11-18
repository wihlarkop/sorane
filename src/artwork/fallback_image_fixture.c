#include "fallback_image.h"

#include <stdio.h>
#include <string.h>

#include "fallback.h"

#define CHECK(expression) do { \
    if(!(expression)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); \
        return false; \
    } \
} while(0)

static bool check_palette(const lv_image_dsc_t *image, const char *id)
{
    static const uint32_t source[] = {0x111820, 0x263741, 0x68C8BD, 0xE6C77A};
    static const uint32_t warm[] = {0x302D26, 0x754D3D, 0xE6B15F, 0xC8B69D};
    enum { WIDTH = 65, HEIGHT = 61 };
    uint8_t pixels[WIDTH * HEIGHT * 3u];

    CHECK(image->header.w == WIDTH && image->header.h == HEIGHT);
    CHECK(image->header.cf == LV_COLOR_FORMAT_RGB888);
    CHECK(image->header.stride >= WIDTH * 3u);
    CHECK(image->data_size == (uint32_t)image->header.stride * HEIGHT);
    CHECK(sorane_artwork_fallback_render(pixels, sizeof(pixels), WIDTH * 3u,
                                        WIDTH, HEIGHT, id, strlen(id)) ==
          SORANE_ARTWORK_OK);

    for(size_t y = 0u; y < HEIGHT; ++y) {
        const uint8_t *actual_row = image->data + y * image->header.stride;
        for(size_t x = 0u; x < WIDTH; ++x) {
            const uint8_t *rgb = pixels + (y * WIDTH + x) * 3u;
            const uint8_t *bgr = actual_row + x * 3u;
            uint32_t color = ((uint32_t)rgb[0] << 16u) |
                             ((uint32_t)rgb[1] << 8u) | rgb[2];
            size_t index = 0u;
            while(index < sizeof(source) / sizeof(source[0]) &&
                  source[index] != color) ++index;
            CHECK(index < sizeof(source) / sizeof(source[0]));
            CHECK(bgr[0] == (uint8_t)warm[index]);
            CHECK(bgr[1] == (uint8_t)(warm[index] >> 8u));
            CHECK(bgr[2] == (uint8_t)(warm[index] >> 16u));
        }
    }
    return true;
}

static bool check_artwork(void)
{
    lv_obj_t *cover = lv_obj_create(lv_screen_active());
    CHECK(cover != NULL);
    CHECK(sorane_artwork_image_create(cover, 0u, 140u) == NULL);
    CHECK(sorane_artwork_image_create(cover, 161u, 140u) == NULL);
    CHECK(sorane_artwork_image_create(cover, 160u, 141u) == NULL);
    lv_obj_t *image = sorane_artwork_image_create(cover, 65u, 61u);
    CHECK(image != NULL && lv_obj_has_flag(image, LV_OBJ_FLAG_HIDDEN));
    CHECK(!lv_obj_has_flag(image, LV_OBJ_FLAG_CLICKABLE));

    CHECK(sorane_artwork_image_update(image, "album-00"));
    const lv_image_dsc_t *data = lv_image_get_src(image);
    CHECK(data != NULL && check_palette(data, "album-00"));
    uint32_t first = sorane_artwork_fallback_digest(data->data, data->data_size);
    CHECK(sorane_artwork_image_update(image, "album-00"));
    CHECK(lv_image_get_src(image) == data);
    CHECK(sorane_artwork_fallback_digest(data->data, data->data_size) == first);

    CHECK(sorane_artwork_image_update(image, "album-01"));
    CHECK(lv_image_get_src(image) == data && check_palette(data, "album-01"));
    CHECK(sorane_artwork_fallback_digest(data->data, data->data_size) != first);

    char too_long[SORANE_ARTWORK_ID_MAX + 1u];
    memset(too_long, 'x', sizeof(too_long) - 1u);
    too_long[sizeof(too_long) - 1u] = '\0';
    CHECK(!sorane_artwork_image_update(image, too_long));
    CHECK(lv_obj_has_flag(image, LV_OBJ_FLAG_HIDDEN));
    CHECK(sorane_artwork_image_update(image, NULL) && check_palette(data, ""));
    CHECK(!lv_obj_has_flag(image, LV_OBJ_FLAG_HIDDEN));

    lv_obj_delete(cover);
    return true;
}

int main(void)
{
    lv_init();
    lv_display_t *display = lv_display_create(360, 360);
    bool ok = display != NULL && check_artwork();
    if(display != NULL) lv_display_delete(display);
    lv_deinit();
    if(!ok) return 1;
    puts("PASS: warm BGR artwork, paired ID/size cache, bounds and deletion");
    return 0;
}
