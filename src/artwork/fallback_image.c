#include "fallback_image.h"

#include <string.h>

#include "fallback.h"

enum {
    ARTWORK_MAX_WIDTH = 160,
    ARTWORK_MAX_HEIGHT = 140
};

typedef struct {
    lv_image_dsc_t image;
    size_t id_length;
    bool rendered;
    char id[SORANE_ARTWORK_ID_MAX];
    uint8_t *pixels;
} artwork_image_t;

static void artwork_delete(lv_event_t *event)
{
    artwork_image_t *artwork = lv_event_get_user_data(event);
    if(artwork->rendered) lv_image_cache_drop(&artwork->image);
    lv_free(artwork);
}

lv_obj_t *sorane_artwork_image_create(lv_obj_t *parent, uint16_t width, uint16_t height)
{
    if(parent == NULL || width == 0u || height == 0u ||
       width > ARTWORK_MAX_WIDTH || height > ARTWORK_MAX_HEIGHT) return NULL;

    uint32_t stride = lv_draw_buf_width_to_stride(width, LV_COLOR_FORMAT_RGB888);
    uint32_t data_size = stride * height;
    artwork_image_t *artwork = lv_malloc_zeroed(
        sizeof(*artwork) + data_size + LV_DRAW_BUF_ALIGN - 1u);
    if(artwork == NULL) return NULL;
    artwork->image.header.magic = LV_IMAGE_HEADER_MAGIC;
    artwork->image.header.cf = LV_COLOR_FORMAT_RGB888;
    artwork->image.header.w = width;
    artwork->image.header.h = height;
    artwork->image.header.stride = stride;
    artwork->image.data_size = data_size;
    artwork->pixels = lv_draw_buf_align(artwork + 1, LV_COLOR_FORMAT_RGB888);
    artwork->image.data = artwork->pixels;

    lv_obj_t *image = lv_image_create(parent);
    if(image == NULL) {
        lv_free(artwork);
        return NULL;
    }
    if(lv_obj_add_event_cb(image, artwork_delete, LV_EVENT_DELETE, artwork) == NULL) {
        lv_obj_delete(image);
        lv_free(artwork);
        return NULL;
    }
    lv_obj_set_user_data(image, artwork);
    lv_obj_clear_flag(image, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE |
                              LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(image, LV_OBJ_FLAG_HIDDEN);
    return image;
}

bool sorane_artwork_image_update(lv_obj_t *image, const char *stable_id)
{
    if(image == NULL) return false;
    artwork_image_t *artwork = lv_obj_get_user_data(image);
    if(stable_id == NULL) stable_id = "";

    size_t length = 0u;
    while(length < sizeof(artwork->id) && stable_id[length] != '\0') ++length;
    if(length == sizeof(artwork->id)) {
        lv_obj_add_flag(image, LV_OBJ_FLAG_HIDDEN);
        return false;
    }

    if(!artwork->rendered || length != artwork->id_length ||
       memcmp(artwork->id, stable_id, length) != 0) {
        if(artwork->rendered) lv_image_cache_drop(&artwork->image);
        const lv_image_header_t *header = &artwork->image.header;
        if(sorane_artwork_fallback_render_warm(
               artwork->pixels, artwork->image.data_size, header->stride,
               (uint16_t)header->w, (uint16_t)header->h,
               stable_id, length) != SORANE_ARTWORK_OK) {
            artwork->rendered = false;
            lv_obj_add_flag(image, LV_OBJ_FLAG_HIDDEN);
            return false;
        }

        /* The standalone renderer writes R,G,B. LVGL's RGB888 reads B,G,R. */
        for(uint32_t y = 0; y < header->h; ++y) {
            uint8_t *row = artwork->pixels + y * header->stride;
            for(uint32_t x = 0; x < header->w; ++x) {
                uint8_t *pixel = row + x * SORANE_ARTWORK_RGB888_CHANNELS;
                uint8_t red = pixel[0];
                pixel[0] = pixel[2];
                pixel[2] = red;
            }
        }
        memcpy(artwork->id, stable_id, length);
        artwork->id_length = length;
        artwork->rendered = true;
        lv_image_set_src(image, &artwork->image);
    }
    if(lv_obj_has_flag(image, LV_OBJ_FLAG_HIDDEN))
        lv_obj_clear_flag(image, LV_OBJ_FLAG_HIDDEN);
    return true;
}
