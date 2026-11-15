#include "theme.h"

static bool has_non_ascii(const char *text)
{
    if(text == NULL) return false;
    for(const unsigned char *cursor = (const unsigned char *)text; *cursor != '\0'; ++cursor) {
        if(*cursor >= 0x80) return true;
    }
    return false;
}

static const lv_font_t *font_for_text(const char *text, const lv_font_t *latin_font)
{
    return has_non_ascii(text) ? &lv_font_simsun_16_cjk : latin_font;
}

void sorane_theme_apply_page(lv_obj_t *page)
{
    lv_obj_set_size(page, 360, 360);
    lv_obj_set_pos(page, 0, 0);
    lv_obj_set_scrollbar_mode(page, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(page, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_clip_corner(page, true, 0);
    lv_obj_set_style_bg_color(page, lv_color_hex(SORANE_COLOR_BACKGROUND), 0);
    lv_obj_set_style_bg_opa(page, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(page, 0, 0);
    lv_obj_set_style_pad_all(page, 0, 0);
}

void sorane_theme_set_label(lv_obj_t *label, const char *text,
                            const lv_font_t *latin_font)
{
    if(label == NULL) return;
    lv_label_set_text(label, text != NULL ? text : "");
    lv_obj_set_style_text_font(label, font_for_text(text, latin_font), 0);
}

lv_obj_t *sorane_theme_label(lv_obj_t *parent, const char *text,
                             int x, int y, int width, int height,
                             const lv_font_t *font, uint32_t color,
                             lv_text_align_t align)
{
    lv_obj_t *label = lv_label_create(parent);
    sorane_theme_set_label(label, text, font);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_size(label, width, height);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(label, align, 0);
    lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_SCROLLABLE);
    return label;
}

lv_obj_t *sorane_theme_button(lv_obj_t *parent, const char *text,
                              int x, int y, int width, int height,
                              bool selected, lv_event_cb_t callback,
                              void *user_data)
{
    if(width < SORANE_MIN_HIT_SIZE) width = SORANE_MIN_HIT_SIZE;
    if(height < SORANE_MIN_HIT_SIZE) height = SORANE_MIN_HIT_SIZE;

    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_size(button, width, height);
    lv_obj_set_pos(button, x, y);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(button, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_style_radius(button, 14, 0);
    lv_obj_set_style_bg_color(button,
                              lv_color_hex(selected ? SORANE_COLOR_ACCENT_DK : SORANE_COLOR_SURFACE),
                              0);
    lv_obj_set_style_bg_color(button,
                              lv_color_hex(SORANE_COLOR_SURFACE_2),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(button, lv_color_hex(selected ? SORANE_COLOR_ACCENT : SORANE_COLOR_SURFACE_2), 0);
    lv_obj_set_style_border_width(button, selected ? 2 : 1, 0);
    lv_obj_set_style_outline_color(button, lv_color_hex(SORANE_COLOR_ACCENT), LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(button, 3, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_pad(button, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_text_color(button, lv_color_hex(SORANE_COLOR_TEXT), 0);
    lv_obj_set_style_text_font(button, font_for_text(text, &lv_font_montserrat_16), 0);
    lv_obj_set_style_pad_all(button, 4, 0);

    lv_obj_t *label = lv_label_create(button);
    sorane_theme_set_label(label, text, &lv_font_montserrat_16);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_width(label, width - 8);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(SORANE_COLOR_TEXT), 0);
    lv_obj_center(label);

    if(callback != NULL) lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, user_data);
    lv_group_t *group = lv_group_get_default();
    if(group != NULL) lv_group_add_obj(group, button);
    return button;
}