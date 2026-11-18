#include "screens.h"

#include <stdbool.h>
#include <stdint.h>

#define HOME_DESTINATION_COUNT 4
#define HOME_DRAG_THRESHOLD 18
#define HOME_VERTICAL_CANCEL 14
#define HOME_EDGE_BAND 24
#define HOME_SAFE_RADIUS 156
#define HOME_ICON_PART_COUNT 6

typedef struct {
    const char *title;
    const char *detail;
    sorane_destination_t destination;
} home_destination_t;

typedef struct home_icon {
    lv_obj_t *frame;
    lv_obj_t *parts[HOME_ICON_PART_COUNT];
    bool filled[HOME_ICON_PART_COUNT];
    uint8_t part_count;
    int8_t role;
    uint8_t destination_index;
} home_icon_t;

typedef struct {
    lv_obj_t *page;
    sorane_ui_context_t context;
    home_icon_t icons[HOME_DESTINATION_COUNT];
    lv_obj_t *title;
    lv_obj_t *detail;
    lv_obj_t *position;
    lv_obj_t *track_title;
    lv_obj_t *track_artist;
    uint8_t selected;
    bool pointer_down;
    bool horizontal_drag;
    bool gesture_cancelled;
    bool suppress_click;
    lv_point_t press_point;
} home_view_t;

static const home_destination_t destinations[HOME_DESTINATION_COUNT] = {
    {"Now Playing", "The music, right now", SORANE_DEST_NOW_PLAYING},
    {"Library", "Albums, artists and tracks", SORANE_DEST_LIBRARY},
    {"Queue", "What comes up next", SORANE_DEST_QUEUE},
    {"Collections", "Favorites and playlists", SORANE_DEST_COLLECTIONS}
};

static home_view_t home_view;

static lv_obj_t *add_icon_part(home_icon_t *icon, bool filled)
{
    if(icon == NULL || icon->frame == NULL ||
       icon->part_count >= HOME_ICON_PART_COUNT) return NULL;
    lv_obj_t *part = lv_obj_create(icon->frame);
    if(part == NULL) return NULL;
    lv_obj_clear_flag(part, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE |
                            LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_set_style_pad_all(part, 0, 0);
    icon->parts[icon->part_count] = part;
    icon->filled[icon->part_count] = filled;
    icon->part_count++;
    return part;
}

static void set_part_box(home_icon_t *icon, uint8_t index,
                         uint8_t x, uint8_t y, uint8_t width, uint8_t height,
                         bool circle)
{
    if(icon == NULL || index >= icon->part_count || icon->parts[index] == NULL) return;
    lv_coord_t size = lv_obj_get_width(icon->frame);
    lv_coord_t px = (lv_coord_t)(size * x / 100);
    lv_coord_t py = (lv_coord_t)(size * y / 100);
    lv_coord_t pw = (lv_coord_t)(size * width / 100);
    lv_coord_t ph = (lv_coord_t)(size * height / 100);
    if(pw < 2) pw = 2;
    if(ph < 2) ph = 2;
    lv_obj_set_pos(icon->parts[index], px, py);
    lv_obj_set_size(icon->parts[index], pw, ph);
    lv_obj_set_style_radius(icon->parts[index],
                            circle ? LV_RADIUS_CIRCLE : (pw < ph ? pw / 3 : ph / 3), 0);
}

/* Sorane-owned vector primitives matching the approved carousel illustration:
 * record/note, folder/album, playback queue, and layered collection sleeves. */
static void build_icon_parts(home_icon_t *icon)
{
    for(uint8_t i = 0; i < HOME_ICON_PART_COUNT; ++i) {
        (void)add_icon_part(icon, false);
    }
    switch(icon->destination_index) {
    case 0: /* Record rings and a paired-note mark. */
        set_part_box(icon, 0, 18, 18, 64, 64, true);
        set_part_box(icon, 1, 31, 31, 38, 38, true);
        set_part_box(icon, 2, 57, 27, 5, 38, false);
        set_part_box(icon, 3, 45, 56, 16, 13, true);
        set_part_box(icon, 4, 68, 22, 5, 37, false);
        set_part_box(icon, 5, 56, 51, 16, 13, true);
        icon->filled[2] = true;
        icon->filled[3] = true;
        icon->filled[4] = true;
        icon->filled[5] = true;
        break;
    case 1: /* Album folder with a cover and two metadata rails. */
        set_part_box(icon, 0, 20, 37, 60, 42, false);
        set_part_box(icon, 1, 23, 27, 30, 17, false);
        set_part_box(icon, 2, 29, 46, 20, 25, false);
        set_part_box(icon, 3, 56, 49, 17, 5, false);
        set_part_box(icon, 4, 56, 60, 14, 5, false);
        set_part_box(icon, 5, 34, 51, 10, 13, true);
        icon->filled[5] = true;
        break;
    case 2: /* Three queue positions with compact track-length rails. */
        set_part_box(icon, 0, 22, 28, 11, 11, true);
        set_part_box(icon, 1, 22, 45, 11, 11, true);
        set_part_box(icon, 2, 22, 62, 11, 11, true);
        set_part_box(icon, 3, 42, 31, 38, 5, false);
        set_part_box(icon, 4, 42, 48, 32, 5, false);
        set_part_box(icon, 5, 42, 65, 35, 5, false);
        for(uint8_t i = 0; i < HOME_ICON_PART_COUNT; ++i) icon->filled[i] = true;
        break;
    default: /* Two layered sleeves with an album-center detail. */
        set_part_box(icon, 0, 20, 22, 48, 56, false);
        set_part_box(icon, 1, 33, 34, 48, 56, false);
        set_part_box(icon, 2, 47, 46, 20, 20, true);
        set_part_box(icon, 3, 53, 52, 8, 8, true);
        set_part_box(icon, 4, 39, 73, 31, 4, false);
        set_part_box(icon, 5, 39, 81, 24, 4, false);
        icon->filled[3] = true;
        icon->filled[4] = true;
        icon->filled[5] = true;
        break;
    }
}

static void layout_icon_parts(home_icon_t *icon)
{
    if(icon == NULL || icon->frame == NULL) return;
    switch(icon->destination_index) {
    case 0:
        set_part_box(icon, 0, 18, 18, 64, 64, true);
        set_part_box(icon, 1, 31, 31, 38, 38, true);
        set_part_box(icon, 2, 57, 27, 5, 38, false);
        set_part_box(icon, 3, 45, 56, 16, 13, true);
        set_part_box(icon, 4, 68, 22, 5, 37, false);
        set_part_box(icon, 5, 56, 51, 16, 13, true);
        break;
    case 1:
        set_part_box(icon, 0, 20, 37, 60, 42, false);
        set_part_box(icon, 1, 23, 27, 30, 17, false);
        set_part_box(icon, 2, 29, 46, 20, 25, false);
        set_part_box(icon, 3, 56, 49, 17, 5, false);
        set_part_box(icon, 4, 56, 60, 14, 5, false);
        set_part_box(icon, 5, 34, 51, 10, 13, true);
        break;
    case 2:
        set_part_box(icon, 0, 22, 28, 11, 11, true);
        set_part_box(icon, 1, 22, 45, 11, 11, true);
        set_part_box(icon, 2, 22, 62, 11, 11, true);
        set_part_box(icon, 3, 42, 31, 38, 5, false);
        set_part_box(icon, 4, 42, 48, 32, 5, false);
        set_part_box(icon, 5, 42, 65, 35, 5, false);
        break;
    default:
        set_part_box(icon, 0, 20, 22, 48, 56, false);
        set_part_box(icon, 1, 33, 34, 48, 56, false);
        set_part_box(icon, 2, 47, 46, 20, 20, true);
        set_part_box(icon, 3, 53, 52, 8, 8, true);
        set_part_box(icon, 4, 39, 73, 31, 4, false);
        set_part_box(icon, 5, 39, 81, 24, 4, false);
        break;
    }
}

static bool within_safe_area(const lv_point_t *point)
{
    if(point == NULL) return false;
    int32_t dx = point->x - 180;
    int32_t dy = point->y - 180;
    return (dx * dx) + (dy * dy) <= HOME_SAFE_RADIUS * HOME_SAFE_RADIUS;
}

static void icon_x_exec(void *var, int32_t value)
{
    lv_obj_set_x((lv_obj_t *)var, (lv_coord_t)value);
}

static void icon_y_exec(void *var, int32_t value)
{
    lv_obj_set_y((lv_obj_t *)var, (lv_coord_t)value);
}

static void icon_size_exec(void *var, int32_t value)
{
    home_icon_t *icon = var;
    if(icon == NULL || icon->frame == NULL) return;
    lv_obj_set_size(icon->frame, (lv_coord_t)value, (lv_coord_t)value);
    layout_icon_parts(icon);
}

static void icon_opa_exec(void *var, int32_t value)
{
    lv_obj_set_style_opa((lv_obj_t *)var, (lv_opa_t)value, 0);
}

static void animate_value(void *var, lv_anim_exec_xcb_t exec_cb,
                          int32_t start, int32_t end, uint32_t duration)
{
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, var);
    lv_anim_set_exec_cb(&animation, exec_cb);
    lv_anim_set_values(&animation, start, end);
    lv_anim_set_time(&animation, duration);
    lv_anim_set_path_cb(&animation, lv_anim_path_ease_out);
    lv_anim_start(&animation);
}

static int16_t role_x(int8_t role, lv_coord_t size)
{
    switch(role) {
        case -2: return (int16_t)(-size - 20);
        case -1: return (int16_t)(82 - (size / 2));
        case 0: return (int16_t)(180 - (size / 2));
        case 1: return (int16_t)(278 - (size / 2));
        default: return 380;
    }
}

static int16_t role_y(int8_t role, lv_coord_t size)
{
    (void)role;
    return (int16_t)(147 - (size / 2));
}

static lv_coord_t role_size(int8_t role)
{
    if(role == 0) return 88;
    if(role == -1 || role == 1) return 56;
    return 44;
}

static void style_icon(home_icon_t *icon, bool selected)
{
    if(icon == NULL || icon->frame == NULL) return;

    lv_obj_set_style_radius(icon->frame, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(icon->frame, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(icon->frame,
                              lv_color_hex(selected ? SORANE_COLOR_SURFACE_2
                                                    : SORANE_COLOR_SURFACE),
                              0);
    lv_obj_set_style_border_color(icon->frame,
                                  lv_color_hex(selected ? SORANE_COLOR_ACCENT
                                                        : SORANE_COLOR_RULE),
                                  0);
    lv_obj_set_style_border_width(icon->frame, selected ? 3 : 1, 0);
    lv_obj_set_style_outline_color(icon->frame,
                                   lv_color_hex(SORANE_COLOR_ACCENT_DK),
                                   LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(icon->frame, 3, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_pad(icon->frame, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_bg_color(icon->frame,
                              lv_color_hex(SORANE_COLOR_PRESSED),
                              LV_STATE_PRESSED);
    for(uint8_t i = 0; i < icon->part_count; ++i) {
        lv_obj_t *part = icon->parts[i];
        if(part == NULL) continue;
        uint32_t line_color = selected ? SORANE_COLOR_ACCENT_DK : SORANE_COLOR_MUTED;
        uint32_t fill_color = selected ? SORANE_COLOR_ACCENT : SORANE_COLOR_ACCENT_DK;
        lv_obj_set_style_bg_opa(part, icon->filled[i] ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(part, lv_color_hex(fill_color), 0);
        lv_obj_set_style_border_color(part, lv_color_hex(line_color), 0);
        lv_obj_set_style_border_width(part, icon->filled[i] ? 0 : (selected ? 2 : 1), 0);
    }
}

static void update_positions(bool animate)
{
    for(size_t i = 0; i < HOME_DESTINATION_COUNT; ++i) {
        home_icon_t *icon = &home_view.icons[i];
        lv_coord_t size = role_size(icon->role);
        lv_coord_t x = role_x(icon->role, size);
        lv_coord_t y = role_y(icon->role, size);
        lv_coord_t current_size = lv_obj_get_width(icon->frame);

        lv_anim_delete(icon->frame, icon_x_exec);
        lv_anim_delete(icon->frame, icon_y_exec);
        lv_anim_delete(icon, icon_size_exec);

#if defined(SORANE_REDUCED_MOTION)
        (void)animate;
        lv_obj_set_pos(icon->frame, x, y);
        lv_obj_set_size(icon->frame, size, size);
        layout_icon_parts(icon);
        if(icon->role == 0) {
            lv_obj_set_style_opa(icon->frame, LV_OPA_50, 0);
            animate_value(icon->frame, icon_opa_exec, LV_OPA_50,
                          LV_OPA_COVER, 90);
        } else {
            lv_obj_set_style_opa(icon->frame, LV_OPA_COVER, 0);
        }
#else
        if(!animate) {
            lv_obj_set_pos(icon->frame, x, y);
            lv_obj_set_size(icon->frame, size, size);
            layout_icon_parts(icon);
        } else {
            animate_value(icon->frame, icon_x_exec,
                          lv_obj_get_x(icon->frame), x, 220);
            animate_value(icon->frame, icon_y_exec,
                          lv_obj_get_y(icon->frame), y, 220);
            animate_value(icon, icon_size_exec, current_size, size, 220);
        }
#endif
        style_icon(icon, icon->role == 0);
        if(icon->role == 0) {
            lv_obj_add_flag(icon->frame, LV_OBJ_FLAG_CLICKABLE |
                                         LV_OBJ_FLAG_CLICK_FOCUSABLE);
        } else {
            lv_obj_clear_flag(icon->frame, LV_OBJ_FLAG_CLICKABLE |
                                          LV_OBJ_FLAG_CLICK_FOCUSABLE);
        }
    }
}

static void render_selection(void)
{
    const home_destination_t *current = &destinations[home_view.selected];
    lv_label_set_text(home_view.title, current->title);
    lv_label_set_text(home_view.detail, current->detail);
    lv_label_set_text_fmt(home_view.position, "%u / %u",
                          (unsigned)home_view.selected + 1u,
                          (unsigned)HOME_DESTINATION_COUNT);

    sorane_player_snapshot_t snapshot;
    bool has_track = home_view.context.player != NULL &&
                     sorane_player_snapshot(home_view.context.player,
                                            &snapshot) &&
                     snapshot.current_title[0] != '\0';
    if(has_track) {
        lv_label_set_text(home_view.track_title, snapshot.current_title);
        lv_label_set_text(home_view.track_artist, snapshot.current_artist);
    } else {
        lv_label_set_text(home_view.track_title, "No track loaded");
        lv_label_set_text(home_view.track_artist,
                          "Your music will appear here");
    }

    lv_group_t *group = lv_group_get_default();
    if(group != NULL) {
        home_icon_t *selected_icon = &home_view.icons[home_view.selected];
        lv_obj_t *focused = lv_group_get_focused(group);
        if(focused != selected_icon->frame) {
            if(focused != NULL) lv_group_remove_obj(focused);
            lv_group_add_obj(group, selected_icon->frame);
            lv_group_focus_obj(selected_icon->frame);
        }
    }
}

static void move_selection(int direction)
{
    if(direction == 0) return;

    home_view.selected = (uint8_t)((home_view.selected + HOME_DESTINATION_COUNT +
                                    direction) % HOME_DESTINATION_COUNT);
    for(size_t i = 0; i < HOME_DESTINATION_COUNT; ++i) {
        int8_t role = home_view.icons[i].role;
        if(direction > 0) {
            role--;
            if(role == -2) role = 2;
        } else {
            role++;
            if(role == 2) role = -2;
        }
        home_view.icons[i].role = role;
    }

    update_positions(true);
    render_selection();
}

static void activate_selection(void)
{
    if(home_view.context.navigate == NULL) return;
    home_view.context.navigate(
        home_view.context.user_data,
        destinations[home_view.selected].destination);
}

static void read_pointer_point(lv_point_t *point)
{
    lv_indev_t *input = lv_indev_get_act();
    if(input != NULL) lv_indev_get_point(input, point);
}

static void cancel_pointer_gesture(void)
{
    if(home_view.gesture_cancelled) return;
    home_view.gesture_cancelled = true;
    home_view.suppress_click = true;
    lv_indev_t *input = lv_indev_get_act();
    if(input != NULL) lv_indev_wait_release(input);
}

static void on_pointer_event(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_PRESSED) {
        lv_point_t point = {0, 0};
        read_pointer_point(&point);
        int32_t distance_x = point.x - 180;
        int32_t distance_y = point.y - 180;
        home_view.pointer_down = within_safe_area(&point) &&
                                 point.x > HOME_EDGE_BAND &&
                                 point.x < (360 - HOME_EDGE_BAND) &&
                                 (distance_x * distance_x) +
                                     (distance_y * distance_y) <=
                                     HOME_SAFE_RADIUS * HOME_SAFE_RADIUS;
        home_view.horizontal_drag = false;
        home_view.gesture_cancelled = false;
        home_view.suppress_click = false;
        home_view.press_point = point;
        return;
    }

    if(!home_view.pointer_down) return;

    lv_point_t point = {0, 0};
    read_pointer_point(&point);
    int dx = point.x - home_view.press_point.x;
    int dy = point.y - home_view.press_point.y;
    int abs_dx = dx < 0 ? -dx : dx;
    int abs_dy = dy < 0 ? -dy : dy;

    if(code == LV_EVENT_PRESSING) {
        if(!home_view.horizontal_drag && !home_view.gesture_cancelled) {
            if(abs_dy >= HOME_VERTICAL_CANCEL && abs_dy > abs_dx) {
                cancel_pointer_gesture();
            } else if(abs_dx >= HOME_DRAG_THRESHOLD && abs_dx > abs_dy) {
                home_view.horizontal_drag = true;
                home_view.suppress_click = true;
            }
        }
    } else if(code == LV_EVENT_RELEASED) {
        if(home_view.horizontal_drag && abs_dx >= HOME_DRAG_THRESHOLD) {
            move_selection(dx < 0 ? 1 : -1);
            home_view.suppress_click = true;
        }
        home_view.pointer_down = false;
        home_view.horizontal_drag = false;
        home_view.gesture_cancelled = false;
    } else if(code == LV_EVENT_PRESS_LOST) {
        home_view.pointer_down = false;
        home_view.horizontal_drag = false;
        home_view.gesture_cancelled = false;
        home_view.suppress_click = true;
    }
}

static void on_icon_clicked(lv_event_t *event)
{
    home_icon_t *icon = lv_event_get_user_data(event);
    if(icon == NULL || icon->role != 0 ||
       icon->destination_index != home_view.selected) return;
    if(home_view.suppress_click) {
        home_view.suppress_click = false;
        return;
    }
    activate_selection();
}

static void on_key(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_KEY) return;
    uint32_t key = lv_event_get_key(event);
    if(key == LV_KEY_LEFT) {
        move_selection(-1);
        lv_event_stop_bubbling(event);
    } else if(key == LV_KEY_RIGHT) {
        move_selection(1);
        lv_event_stop_bubbling(event);
    } else if(key == LV_KEY_ENTER) {
        activate_selection();
        lv_event_stop_bubbling(event);
    }
}

static home_icon_t *create_icon(lv_obj_t *page, uint8_t destination_index)
{
    home_icon_t *icon = &home_view.icons[destination_index];
    icon->destination_index = destination_index;
    icon->frame = lv_obj_create(page);
    if(icon->frame == NULL) return icon;
    lv_obj_clear_flag(icon->frame, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(icon->frame, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_style_pad_all(icon->frame, 0, 0);

    build_icon_parts(icon);
    layout_icon_parts(icon);

    lv_obj_add_event_cb(icon->frame, on_pointer_event, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(icon->frame, on_pointer_event, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(icon->frame, on_pointer_event, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(icon->frame, on_pointer_event, LV_EVENT_PRESS_LOST, NULL);
    lv_obj_add_event_cb(icon->frame, on_icon_clicked, LV_EVENT_CLICKED, icon);
    lv_obj_add_event_cb(icon->frame, on_key, LV_EVENT_KEY, icon);
    return icon;
}

void sorane_home_create(lv_obj_t *page, const sorane_ui_context_t *context)
{
    if(page == NULL || lv_obj_get_child_count(page) != 0) return;

    home_view.page = page;
    home_view.context = context != NULL ? *context : (sorane_ui_context_t){0};
    home_view.selected = 0;
    home_view.pointer_down = false;
    home_view.horizontal_drag = false;
    home_view.gesture_cancelled = false;
    home_view.suppress_click = false;

    sorane_theme_apply_page(page);
    lv_obj_add_flag(page, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(page, on_pointer_event, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(page, on_pointer_event, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(page, on_pointer_event, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(page, on_pointer_event, LV_EVENT_PRESS_LOST, NULL);

    (void)sorane_theme_label(page, "S O R A N E", 120, 61, 120, 18,
                             &lv_font_montserrat_12, SORANE_COLOR_MUTED,
                             LV_TEXT_ALIGN_CENTER);
    (void)sorane_theme_label(page, "HOME", 145, 80, 70, 16,
                             &lv_font_montserrat_12, SORANE_COLOR_ACCENT_DK,
                             LV_TEXT_ALIGN_CENTER);

    /* Initial roles: previous, selected, next, and the entering off-screen item. */
    home_view.icons[0].role = 0;
    home_view.icons[1].role = 1;
    home_view.icons[2].role = 2;
    home_view.icons[3].role = -1;
    for(uint8_t i = 0; i < HOME_DESTINATION_COUNT; ++i) {
        home_icon_t *icon = create_icon(page, i);
        lv_coord_t size = role_size(icon->role);
        lv_obj_set_size(icon->frame, size, size);
        lv_obj_set_pos(icon->frame, role_x(icon->role, size),
                       role_y(icon->role, size));
        style_icon(icon, icon->role == 0);
    }

    home_view.title = sorane_theme_label(
        page, "", 80, 205, 200, 30, &lv_font_montserrat_24,
        SORANE_COLOR_TEXT, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_style_text_font(home_view.title, &lv_font_montserrat_24, 0);
    home_view.detail = sorane_theme_label(
        page, "", 82, 234, 196, 20, &lv_font_montserrat_14,
        SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    home_view.position = sorane_theme_label(
        page, "", 151, 313, 58, 16, &lv_font_montserrat_12,
        SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    home_view.track_title = sorane_theme_label(
        page, "", 88, 270, 184, 18, &lv_font_montserrat_14,
        SORANE_COLOR_TEXT, LV_TEXT_ALIGN_CENTER);
    home_view.track_artist = sorane_theme_label(
        page, "", 88, 288, 184, 16, &lv_font_montserrat_12,
        SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);

    update_positions(false);
    render_selection();
}

void sorane_home_refresh(lv_obj_t *page,
                         const sorane_ui_context_t *context)
{
    if(page == NULL) return;
    if(home_view.page != page) {
        sorane_home_create(page, context);
        return;
    }
    if(context != NULL) home_view.context = *context;
    render_selection();
}
