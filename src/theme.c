#include "theme.h"

typedef struct {
    const lv_point_precise_t *points;
    uint32_t count;
} icon_path_t;

typedef struct {
    icon_path_t paths[4];
    uint32_t count;
} icon_shape_t;

static const lv_point_precise_t back_head_top[] = {{17, 5}, {8, 12}};
static const lv_point_precise_t back_shaft[] = {{8, 12}, {21, 12}};
static const lv_point_precise_t back_head_bottom[] = {{8, 12}, {17, 19}};
static const lv_point_precise_t close_upper[] = {{7, 7}, {17, 17}};
static const lv_point_precise_t close_lower[] = {{17, 7}, {7, 17}};
static const lv_point_precise_t previous_mark[] = {
    {19, 5}, {9, 12}, {19, 19}, {19, 5}
};
static const lv_point_precise_t previous_bar[] = {{6, 5}, {6, 19}};
static const lv_point_precise_t next_mark[] = {
    {5, 5}, {15, 12}, {5, 19}, {5, 5}
};
static const lv_point_precise_t next_bar[] = {{18, 5}, {18, 19}};
static const lv_point_precise_t play_mark[] = {
    {7, 4}, {19, 12}, {7, 20}, {7, 4}
};
static const lv_point_precise_t pause_left[] = {{7, 5}, {7, 19}};
static const lv_point_precise_t pause_right[] = {{17, 5}, {17, 19}};

static icon_shape_t icon_shape(sorane_icon_t icon)
{
    icon_shape_t shape = {0};
#define SET_ICON_PATH(index, point_array) \
    do { \
        shape.paths[(index)].points = (point_array); \
        shape.paths[(index)].count = \
            (uint32_t)(sizeof(point_array) / sizeof((point_array)[0])); \
    } while(0)
    switch(icon) {
        case SORANE_ICON_BACK:
            SET_ICON_PATH(0, back_head_top);
            SET_ICON_PATH(1, back_shaft);
            SET_ICON_PATH(2, back_head_bottom);
            shape.count = 3;
            break;
        case SORANE_ICON_CLOSE:
            SET_ICON_PATH(0, close_upper);
            SET_ICON_PATH(1, close_lower);
            shape.count = 2;
            break;
        case SORANE_ICON_PREVIOUS:
            SET_ICON_PATH(0, previous_mark);
            SET_ICON_PATH(1, previous_bar);
            shape.count = 2;
            break;
        case SORANE_ICON_PLAY:
            SET_ICON_PATH(0, play_mark);
            shape.count = 1;
            break;
        case SORANE_ICON_PAUSE:
            SET_ICON_PATH(0, pause_left);
            SET_ICON_PATH(1, pause_right);
            shape.count = 2;
            break;
        case SORANE_ICON_NEXT:
            SET_ICON_PATH(0, next_mark);
            SET_ICON_PATH(1, next_bar);
            shape.count = 2;
            break;
        default:
            break;
    }
#undef SET_ICON_PATH
    return shape;
}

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

void sorane_theme_icon_button_set_icon(lv_obj_t *button, sorane_icon_t icon)
{
    if(button == NULL) return;
    icon_shape_t shape = icon_shape(icon);
    uint32_t line_count = lv_obj_get_child_count(button);
    for(uint32_t i = 0; i < line_count; ++i) {
        lv_obj_t *line = lv_obj_get_child(button, (int32_t)i);
        if(line == NULL) continue;
        if(i < shape.count) {
            lv_line_set_points(line, shape.paths[i].points, shape.paths[i].count);
        }
        else {
            lv_line_set_points(line, NULL, 0);
        }
    }
}

lv_obj_t *sorane_theme_icon_button(lv_obj_t *parent, sorane_icon_t icon,
                                   int x, int y, int width, int height,
                                   bool selected, lv_event_cb_t callback,
                                   void *user_data)
{
    lv_obj_t *button = sorane_theme_button(parent, "", x, y, width, height,
                                           selected, callback, user_data);
    if(button == NULL) return NULL;

    lv_obj_t *label = lv_obj_get_child(button, 0);
    if(label != NULL) lv_obj_delete(label);

    int icon_size = 24;
    int icon_x = (lv_obj_get_width(button) - icon_size) / 2;
    int icon_y = (lv_obj_get_height(button) - icon_size) / 2;
    for(uint32_t i = 0; i < 4; ++i) {
        lv_obj_t *line = lv_line_create(button);
        if(line == NULL) return button;
        lv_obj_set_pos(line, icon_x, icon_y);
        lv_obj_set_size(line, icon_size, icon_size);
        lv_obj_clear_flag(line, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_line_color(line, lv_color_hex(SORANE_COLOR_TEXT), 0);
        lv_obj_set_style_line_width(line, 2, 0);
        lv_obj_set_style_line_rounded(line, true, 0);
        lv_obj_set_style_bg_opa(line, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(line, 0, 0);
    }
    sorane_theme_icon_button_set_icon(button, icon);
    return button;
}
