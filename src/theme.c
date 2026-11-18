#include "theme.h"

#include <stddef.h>

static const char *icon_symbol(sorane_icon_t icon)
{
    switch(icon) {
        case SORANE_ICON_CLOSE:
            return LV_SYMBOL_CLOSE;
        case SORANE_ICON_BACK:
            return LV_SYMBOL_LEFT;
        case SORANE_ICON_PREVIOUS:
            return LV_SYMBOL_PREV;
        case SORANE_ICON_PLAY:
            return LV_SYMBOL_PLAY;
        case SORANE_ICON_PAUSE:
            return LV_SYMBOL_PAUSE;
        case SORANE_ICON_NEXT:
            return LV_SYMBOL_NEXT;
        default:
            return "";
    }
}

static bool has_non_ascii(const char *text)
{
    if(text == NULL) return false;
    for(const unsigned char *cursor = (const unsigned char *)text; *cursor != '\0'; ++cursor) {
        if(*cursor >= 0x80) return true;
    }
    return false;
}

static const lv_font_t *cjk_font_with_latin_fallback(void)
{
    static lv_font_t font;
    static bool initialized;

    if(!initialized) {
        font = lv_font_simsun_16_cjk;
        font.fallback = &lv_font_montserrat_16;
        initialized = true;
    }
    return &font;
}

const lv_font_t *sorane_theme_font_for_text(const char *text, const lv_font_t *latin_font)
{
    return has_non_ascii(text) ? cjk_font_with_latin_fallback() : latin_font;
}

void sorane_theme_apply_page_variant(lv_obj_t *page,
                                     sorane_theme_variant_t variant)
{
    uint32_t background = variant == SORANE_THEME_DARK
                              ? SORANE_COLOR_DARK_BACKGROUND
                              : SORANE_COLOR_BACKGROUND;
    if(page == NULL) return;
    lv_obj_set_size(page, 360, 360);
    lv_obj_set_pos(page, 0, 0);
    lv_obj_set_scrollbar_mode(page, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(page, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_clip_corner(page, true, 0);
    lv_obj_set_style_bg_color(page, lv_color_hex(background), 0);
    lv_obj_set_style_bg_opa(page, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(page, 0, 0);
    lv_obj_set_style_pad_all(page, 0, 0);
}

void sorane_theme_apply_page(lv_obj_t *page)
{
    sorane_theme_apply_page_variant(page, SORANE_THEME_LIGHT);
}

void sorane_theme_set_label(lv_obj_t *label, const char *text,
                            const lv_font_t *latin_font)
{
    if(label == NULL) return;
    lv_label_set_text(label, text != NULL ? text : "");
    lv_obj_set_style_text_font(label, sorane_theme_font_for_text(text, latin_font), 0);
}

lv_obj_t *sorane_theme_label(lv_obj_t *parent, const char *text,
                             int x, int y, int width, int height,
                             const lv_font_t *font, uint32_t color,
                             lv_text_align_t align)
{
    if(parent == NULL || width <= 0 || height <= 0) return NULL;
    lv_obj_t *label = lv_label_create(parent);
    if(label == NULL) return NULL;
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
    if(parent == NULL) return NULL;
    if(width < SORANE_MIN_HIT_SIZE) width = SORANE_MIN_HIT_SIZE;
    if(height < SORANE_MIN_HIT_SIZE) height = SORANE_MIN_HIT_SIZE;

    lv_obj_t *button = lv_button_create(parent);
    if(button == NULL) return NULL;
    lv_obj_set_size(button, width, height);
    lv_obj_set_pos(button, x, y);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(button, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(button,
                              lv_color_hex(selected ? SORANE_COLOR_SURFACE
                                                    : SORANE_COLOR_SURFACE_2),
                              0);
    lv_obj_set_style_bg_color(button, lv_color_hex(SORANE_COLOR_PRESSED),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(button, 0, 0);
    lv_obj_set_style_outline_color(button, lv_color_hex(SORANE_COLOR_ACCENT_DK),
                                   LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(button, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_pad(button, 1, LV_STATE_FOCUSED);
    lv_obj_set_style_text_color(button, lv_color_hex(SORANE_COLOR_TEXT), 0);
    lv_obj_set_style_text_font(button, sorane_theme_font_for_text(text, &lv_font_montserrat_16), 0);
    lv_obj_set_style_pad_all(button, 4, 0);

    lv_obj_t *label = lv_label_create(button);
    if(label == NULL) return button;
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

void sorane_theme_icon_button_set_icon(lv_obj_t *button, sorane_icon_t icon)
{
    if(button == NULL) return;
    lv_obj_t *label = lv_obj_get_child(button, 0);
    if(label == NULL || !lv_obj_check_type(label, &lv_label_class)) return;
    lv_label_set_text(label, icon_symbol(icon));
    lv_obj_set_style_text_font(label, &lv_font_montserrat_24, 0);
    lv_obj_center(label);
}

lv_obj_t *sorane_theme_icon_button(lv_obj_t *parent, sorane_icon_t icon,
                                   int x, int y, int width, int height,
                                   bool selected, lv_event_cb_t callback,
                                   void *user_data)
{
    if(parent == NULL) return NULL;
    if(width < SORANE_MIN_HIT_SIZE) width = SORANE_MIN_HIT_SIZE;
    if(height < SORANE_MIN_HIT_SIZE) height = SORANE_MIN_HIT_SIZE;
    lv_obj_t *button = sorane_theme_button(parent, "", x, y, width, height,
                                           selected, callback, user_data);
    if(button == NULL) return NULL;
    lv_obj_t *label = lv_obj_get_child(button, 0);
    if(label == NULL) return button;
    lv_obj_set_style_pad_all(button, 0, 0);
    sorane_theme_icon_button_set_icon(button, icon);
    return button;
}

static uint32_t row_color(sorane_theme_variant_t variant, bool selected,
                          bool pressed)
{
    if(variant == SORANE_THEME_DARK) {
        if(pressed) return SORANE_COLOR_DARK_PRESSED;
        return selected ? SORANE_COLOR_DARK_SURFACE : SORANE_COLOR_DARK_BACKGROUND;
    }
    if(pressed) return SORANE_COLOR_PRESSED;
    return selected ? SORANE_COLOR_SURFACE : SORANE_COLOR_BACKGROUND;
}

static lv_obj_t *flat_row(lv_obj_t *parent, int x, int y, int width,
                                int height, const char *title,
                                const char *metadata, const char *trailing,
                                sorane_row_state_t state, bool dark,
                                bool trailing_on_title,
                                lv_event_cb_t callback, void *user_data)
{
    if(parent == NULL || width < SORANE_MIN_HIT_SIZE ||
       height < SORANE_MIN_HIT_SIZE) return NULL;
    sorane_theme_variant_t variant = dark ? SORANE_THEME_DARK : SORANE_THEME_LIGHT;
    lv_obj_t *row = lv_button_create(parent);
    if(row == NULL) return NULL;
    lv_obj_set_pos(row, x, y);
    lv_obj_set_size(row, width, height);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    /* All row children use coordinates relative to the full hit target. */
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_shadow_width(row, 0, 0);
    lv_obj_set_style_transform_width(row, 0, LV_STATE_PRESSED);
    lv_obj_set_style_transform_height(row, 0, LV_STATE_PRESSED);
    lv_obj_set_style_radius(row, 0, 0);
    lv_obj_set_style_bg_color(row,
                              lv_color_hex(row_color(variant,
                                  state == SORANE_ROW_SELECTED, false)), 0);
    lv_obj_set_style_bg_color(row,
                              lv_color_hex(row_color(variant, false, true)),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_outline_color(row,
        lv_color_hex(dark ? SORANE_COLOR_DARK_ACCENT : SORANE_COLOR_ACCENT_DK),
        LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(row, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_pad(row, 1, LV_STATE_FOCUSED);
    lv_obj_add_flag(row, LV_OBJ_FLAG_EVENT_BUBBLE);

    bool disabled = state == SORANE_ROW_DISABLED;
    uint32_t text_color = dark ? SORANE_COLOR_DARK_TEXT : SORANE_COLOR_TEXT;
    uint32_t muted_color = dark ? SORANE_COLOR_DARK_MUTED : SORANE_COLOR_MUTED;
    if(disabled) {
        text_color = dark ? 0xA9A297 : 0x6D6356;
        muted_color = text_color;
        lv_obj_add_state(row, LV_STATE_DISABLED);
    }

    if(state == SORANE_ROW_SELECTED || state == SORANE_ROW_PLAYING) {
        lv_obj_t *indicator = lv_obj_create(row);
        if(indicator != NULL) {
            lv_obj_set_pos(indicator, 0, 10);
            lv_obj_set_size(indicator, 3, height - 20);
            lv_obj_clear_flag(indicator, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_set_style_radius(indicator, 1, 0);
            lv_obj_set_style_bg_color(indicator,
                lv_color_hex(dark ? SORANE_COLOR_DARK_ACCENT : SORANE_COLOR_ACCENT),
                0);
            lv_obj_set_style_bg_opa(indicator, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(indicator, 0, 0);
        }
    }

    const int label_height = 20; /* Includes the 19px CJK fallback line. */
    const int text_x = 12;
    const int right_inset = 8;
    const int column_gap = 6;
    const bool has_metadata = metadata != NULL && metadata[0] != '\0';
    const int trailing_width = trailing != NULL && trailing[0] != '\0'
        ? (trailing_on_title ? 52 : 42) : 0;
    const int trailing_x = width - right_inset - trailing_width;
    const int text_width = trailing_x - text_x - (trailing_width ? column_gap : 0);
    const int center_y = (height - label_height) / 2;
    const int title_y = has_metadata ? (height - 2 * label_height - 1) / 2 : center_y;
    (void)sorane_theme_label(row, title, text_x, title_y,
        text_width, label_height, &lv_font_montserrat_16, text_color,
        LV_TEXT_ALIGN_LEFT);
    if(has_metadata) {
        int metadata_width = trailing_on_title ? width - text_x - right_inset : text_width;
        (void)sorane_theme_label(row, metadata, text_x, title_y + label_height + 1,
            metadata_width, label_height, &lv_font_montserrat_12, muted_color,
            LV_TEXT_ALIGN_LEFT);
    }
    if(trailing_width != 0) {
        int trailing_y = trailing_on_title && has_metadata ? title_y + 1 : center_y + 2;
        (void)sorane_theme_label(row, trailing, trailing_x, trailing_y,
            trailing_width, label_height, &lv_font_montserrat_12,
            muted_color, LV_TEXT_ALIGN_RIGHT);
    }
    lv_obj_t *divider = lv_obj_create(row);
    if(divider != NULL) {
        lv_obj_set_pos(divider, 8, height - 1);
        lv_obj_set_size(divider, width - 16, 1);
        lv_obj_clear_flag(divider, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(divider,
            lv_color_hex(dark ? SORANE_COLOR_DARK_RULE : SORANE_COLOR_RULE), 0);
        lv_obj_set_style_bg_opa(divider, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(divider, 0, 0);
    }
    if(!disabled && callback != NULL)
        lv_obj_add_event_cb(row, callback, LV_EVENT_CLICKED, user_data);
    lv_group_t *group = lv_group_get_default();
    if(group != NULL) lv_group_add_obj(group, row);
    return row;
}

lv_obj_t *sorane_theme_flat_row(lv_obj_t *parent, int x, int y, int width,
                                int height, const char *title,
                                const char *metadata, const char *trailing,
                                sorane_row_state_t state, bool dark,
                                lv_event_cb_t callback, void *user_data)
{
    return flat_row(parent, x, y, width, height, title, metadata, trailing,
                    state, dark, false, callback, user_data);
}

lv_obj_t *sorane_theme_catalog_row(lv_obj_t *parent, int y, const char *title,
                                   const char *metadata, const char *trailing,
                                   lv_event_cb_t callback, void *user_data)
{
    lv_obj_t *row = flat_row(parent, 0, y, 212, 48, title, metadata, trailing,
                            SORANE_ROW_DEFAULT, false, true, callback, user_data);
    if(row != NULL) {
        lv_obj_set_style_bg_color(row, lv_color_hex(SORANE_COLOR_SURFACE_2), 0);
        lv_obj_set_style_outline_pad(row, -2, LV_STATE_FOCUSED);
        lv_obj_set_style_outline_pad(row, -2, LV_STATE_FOCUS_KEY);
        lv_obj_set_style_outline_color(row, lv_color_hex(SORANE_COLOR_ACCENT_DK),
                                       LV_STATE_FOCUS_KEY);
    }
    return row;
}

bool sorane_theme_rect_inside_safe_circle(int x, int y, int width, int height,
                                          int exterior_margin)
{
    if(width < 0 || height < 0 || exterior_margin < 0) return false;
    int64_t left = (int64_t)x - exterior_margin;
    int64_t top = (int64_t)y - exterior_margin;
    int64_t right = (int64_t)x + width + exterior_margin;
    int64_t bottom = (int64_t)y + height + exterior_margin;
    int64_t corners[4][2] = {
        {left, top}, {right, top}, {left, bottom}, {right, bottom}
    };
    const int64_t safe_x = 180;
    const int64_t safe_y = 180;
    const int64_t safe_radius_sq = (int64_t)SORANE_SAFE_RADIUS * SORANE_SAFE_RADIUS;
    for(size_t i = 0; i < 4; ++i) {
        int64_t dx = corners[i][0] - safe_x;
        int64_t dy = corners[i][1] - safe_y;
        if(dx * dx + dy * dy > safe_radius_sq) return false;
    }
    return true;
}
