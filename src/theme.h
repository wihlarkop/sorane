#ifndef SORANE_THEME_H
#define SORANE_THEME_H

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

#define SORANE_COLOR_BACKGROUND 0x11171C
#define SORANE_COLOR_SURFACE    0x202A30
#define SORANE_COLOR_SURFACE_2  0x2B373E
#define SORANE_COLOR_TEXT       0xF2F5F4
#define SORANE_COLOR_MUTED      0xBEC9C8
#define SORANE_COLOR_ACCENT     0x91D8C9
#define SORANE_COLOR_ACCENT_DK  0x193B38
#define SORANE_COLOR_ERROR      0xF2A59A
#define SORANE_SAFE_RADIUS      156
#define SORANE_MIN_HIT_SIZE     48

typedef enum {
    SORANE_ICON_BACK = 0,
    SORANE_ICON_CLOSE,
    SORANE_ICON_PREVIOUS,
    SORANE_ICON_PLAY,
    SORANE_ICON_PAUSE,
    SORANE_ICON_NEXT
} sorane_icon_t;

void sorane_theme_apply_page(lv_obj_t *page);
void sorane_theme_set_label(lv_obj_t *label, const char *text,
                            const lv_font_t *latin_font);
lv_obj_t *sorane_theme_label(lv_obj_t *parent, const char *text,
                             int x, int y, int width, int height,
                             const lv_font_t *font, uint32_t color,
                             lv_text_align_t align);
lv_obj_t *sorane_theme_button(lv_obj_t *parent, const char *text,
                              int x, int y, int width, int height,
                              bool selected, lv_event_cb_t callback,
                              void *user_data);
lv_obj_t *sorane_theme_icon_button(lv_obj_t *parent, sorane_icon_t icon,
                                   int x, int y, int width, int height,
                                   bool selected, lv_event_cb_t callback,
                                   void *user_data);
void sorane_theme_icon_button_set_icon(lv_obj_t *button, sorane_icon_t icon);

#endif
