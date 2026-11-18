#ifndef SORANE_ARTWORK_FALLBACK_IMAGE_H
#define SORANE_ARTWORK_FALLBACK_IMAGE_H

#include "lvgl.h"

/* One noninteractive image owned by parent. Dimensions are fixed per instance.
 * Returns NULL on allocation failure or if dimensions exceed 160 x 140. */
lv_obj_t *sorane_artwork_image_create(lv_obj_t *parent, uint16_t width, uint16_t height);

/* stable_id is a NUL-terminated ID or NULL for the generic artwork. Redraws only
 * when the ID changes. An invalid ID hides the image so the caller's artwork
 * surface can show through. Repeating a valid ID can show it again. */
bool sorane_artwork_image_update(lv_obj_t *image, const char *stable_id);

#endif
