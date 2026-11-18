#ifndef SORANE_THEME_H
#define SORANE_THEME_H

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

/* DE Hybrid / Editorial Dial semantic palette from docs/design/v1/tokens.json. */
#define SORANE_COLOR_BACKGROUND 0xF4EBDD
#define SORANE_COLOR_SURFACE    0xE9DDC8
#define SORANE_COLOR_SURFACE_2  0xFBF8F1
#define SORANE_COLOR_PRESSED    0xDCCCB2
#define SORANE_COLOR_RULE       0xC8B69D
#define SORANE_COLOR_TEXT       0x30241D
#define SORANE_COLOR_MUTED      0x5A4636
#define SORANE_COLOR_ACCENT     0xB56D2B
#define SORANE_COLOR_ACCENT_DK  0x7F4A20
#define SORANE_COLOR_ERROR      0x7D3D35

#define SORANE_COLOR_DARK_BACKGROUND 0x171714
#define SORANE_COLOR_DARK_SURFACE    0x24231F
#define SORANE_COLOR_DARK_SURFACE_2  0x302D26
#define SORANE_COLOR_DARK_PRESSED    0x39362F
#define SORANE_COLOR_DARK_RULE       0x51483C
#define SORANE_COLOR_DARK_TEXT       0xF1EDDF
#define SORANE_COLOR_DARK_MUTED      0xC8B69D
#define SORANE_COLOR_DARK_ACCENT     0xE6B15F

#define SORANE_SAFE_RADIUS      156
#define SORANE_MIN_HIT_SIZE     48

typedef enum {
    SORANE_THEME_LIGHT = 0,
    SORANE_THEME_DARK
} sorane_theme_variant_t;

typedef enum {
    SORANE_ROW_DEFAULT = 0,
    SORANE_ROW_PLAYING,
    SORANE_ROW_SELECTED,
    SORANE_ROW_DISABLED
} sorane_row_state_t;

typedef enum {
    SORANE_ICON_BACK = 0,
    SORANE_ICON_CLOSE,
    SORANE_ICON_PREVIOUS,
    SORANE_ICON_PLAY,
    SORANE_ICON_PAUSE,
    SORANE_ICON_NEXT
} sorane_icon_t;

void sorane_theme_apply_page(lv_obj_t *page);
void sorane_theme_apply_page_variant(lv_obj_t *page,
                                     sorane_theme_variant_t variant);
void sorane_theme_set_label(lv_obj_t *label, const char *text,
                            const lv_font_t *latin_font);
const lv_font_t *sorane_theme_font_for_text(const char *text,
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

/* Continuous flat list row. Coordinates are relative to parent. The caller
 * owns scrolling, route-specific state, and proof that hitbox corners fit
 * inside the absolute 360x360 radius-156 safe circle. */
lv_obj_t *sorane_theme_flat_row(lv_obj_t *parent, int x, int y, int width,
                                int height, const char *title,
                                const char *metadata, const char *trailing,
                                sorane_row_state_t state, bool dark,
                                lv_event_cb_t callback, void *user_data);
/* The catalog variant places the trailing value beside the title so that
 * artist and album metadata have a full rail of their own. */
lv_obj_t *sorane_theme_catalog_row(lv_obj_t *parent, int y, const char *title,
                                   const char *metadata, const char *trailing,
                                   lv_event_cb_t callback, void *user_data);
bool sorane_theme_rect_inside_safe_circle(int x, int y, int width, int height,
                                          int exterior_margin);

#endif
