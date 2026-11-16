#include "screens.h"

#include <stdbool.h>
#include <stdint.h>

#define HOME_CARD_COUNT 4
#define HOME_DRAG_THRESHOLD 18
#define HOME_VERTICAL_CANCEL 14
#define HOME_CARD_CENTER_X 92
#define HOME_CARD_CENTER_Y 116
#define HOME_CARD_CENTER_W 176
#define HOME_CARD_CENTER_H 128
#define HOME_CARD_SIDE_Y 138
#define HOME_CARD_SIDE_W 68
#define HOME_CARD_SIDE_H 84

typedef struct {
    const char *title;
    const char *detail;
    const char *hint;
    sorane_destination_t destination;
} home_destination_t;

typedef struct {
    lv_obj_t *page;
    sorane_ui_context_t context;
    lv_obj_t *center_card;
    lv_obj_t *center_title;
    lv_obj_t *center_detail;
    lv_obj_t *left_card;
    lv_obj_t *left_title;
    lv_obj_t *right_card;
    lv_obj_t *right_title;
    lv_obj_t *position_label;
    uint8_t selected;
    bool pointer_down;
    bool horizontal_drag;
    bool gesture_cancelled;
    bool suppress_click;
    bool suppress_side_click;
    lv_point_t press_point;
} home_view_t;

typedef struct {
    home_view_t *view;
    int8_t side;
} home_side_input_t;

static const home_destination_t destinations[HOME_CARD_COUNT] = {
    {"Now Playing", "A quiet place for the current track", "NOW PLAY",
     SORANE_DEST_NOW_PLAYING},
    {"Library", "Browse albums, artists and tracks", "LIBRARY",
     SORANE_DEST_LIBRARY},
    {"Queue", "See what is coming up next", "QUEUE", SORANE_DEST_QUEUE},
    {"Collections", "Favorites and curated playlists", "MIXES",
     SORANE_DEST_COLLECTIONS}
};

static home_view_t home_view;
static home_side_input_t left_input;
static home_side_input_t right_input;

static uint8_t wrap_index(int index)
{
    while(index < 0) index += HOME_CARD_COUNT;
    return (uint8_t)(index % HOME_CARD_COUNT);
}

static void render_selection(home_view_t *view)
{
    if(view == NULL || view->center_card == NULL) return;

    const home_destination_t *current = &destinations[view->selected];
    const home_destination_t *previous =
        &destinations[wrap_index((int)view->selected - 1)];
    const home_destination_t *next =
        &destinations[wrap_index((int)view->selected + 1)];

    lv_label_set_text(view->center_title, current->title);
    lv_label_set_text(view->center_detail, current->detail);
    lv_label_set_text(view->left_title, previous->hint);
    lv_label_set_text(view->right_title, next->hint);
    lv_label_set_text_fmt(view->position_label, "%u / %u",
                          (unsigned)view->selected + 1u,
                          (unsigned)HOME_CARD_COUNT);
    lv_obj_set_style_border_color(view->center_card,
                                  lv_color_hex(SORANE_COLOR_ACCENT), 0);
    lv_obj_set_style_border_width(view->center_card, 3, 0);
}

static void move_selection(home_view_t *view, int direction)
{
    if(view == NULL || direction == 0) return;
    view->selected = wrap_index((int)view->selected + direction);
    render_selection(view);
}

static void activate_selection(home_view_t *view)
{
    if(view == NULL || view->context.navigate == NULL) return;
    view->context.navigate(view->context.user_data,
                           destinations[view->selected].destination);
}

static void read_pointer_point(lv_point_t *point)
{
    lv_indev_t *input = lv_indev_get_act();
    if(input != NULL) lv_indev_get_point(input, point);
}

static void cancel_pointer_gesture(home_view_t *view)
{
    if(view == NULL || view->gesture_cancelled) return;
    view->gesture_cancelled = true;
    view->suppress_click = true;
    view->suppress_side_click = true;
    lv_indev_t *input = lv_indev_get_act();
    if(input != NULL) lv_indev_wait_release(input);
}

static void on_pointer_event(lv_event_t *event)
{
    home_view_t *view = lv_event_get_user_data(event);
    if(view == NULL) return;

    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_PRESSED) {
        view->pointer_down = true;
        view->horizontal_drag = false;
        view->gesture_cancelled = false;
        view->suppress_click = false;
        view->suppress_side_click = false;
        read_pointer_point(&view->press_point);
        return;
    }

    if(!view->pointer_down) return;

    lv_point_t point;
    read_pointer_point(&point);
    int dx = point.x - view->press_point.x;
    int dy = point.y - view->press_point.y;
    int abs_dx = dx < 0 ? -dx : dx;
    int abs_dy = dy < 0 ? -dy : dy;

    if(code == LV_EVENT_PRESSING) {
        if(!view->horizontal_drag && !view->gesture_cancelled) {
            if(abs_dy >= HOME_VERTICAL_CANCEL && abs_dy > abs_dx) {
                cancel_pointer_gesture(view);
            } else if(abs_dx >= HOME_DRAG_THRESHOLD && abs_dx > abs_dy) {
                view->horizontal_drag = true;
                view->suppress_click = true;
                view->suppress_side_click = true;
            }
        }
        return;
    }

    if(code == LV_EVENT_RELEASED) {
        if(view->horizontal_drag && abs_dx >= HOME_DRAG_THRESHOLD) {
            move_selection(view, dx < 0 ? 1 : -1);
            view->suppress_click = true;
        }
        view->pointer_down = false;
        view->horizontal_drag = false;
        view->gesture_cancelled = false;
        return;
    }

    if(code == LV_EVENT_PRESS_LOST) {
        view->pointer_down = false;
        view->horizontal_drag = false;
        view->gesture_cancelled = false;
        view->suppress_click = true;
        view->suppress_side_click = true;
    }
}

static void on_center_clicked(lv_event_t *event)
{
    home_view_t *view = lv_event_get_user_data(event);
    if(view == NULL) return;
    if(view->suppress_click) {
        view->suppress_click = false;
        return;
    }
    activate_selection(view);
}

static void on_side_clicked(lv_event_t *event)
{
    home_side_input_t *input = lv_event_get_user_data(event);
    if(input == NULL || input->view == NULL) return;
    if(input->view->suppress_side_click) {
        input->view->suppress_side_click = false;
        return;
    }
    move_selection(input->view, input->side);
}

static void on_key(lv_event_t *event)
{
    home_view_t *view = lv_event_get_user_data(event);
    if(view == NULL || lv_event_get_code(event) != LV_EVENT_KEY) return;

    uint32_t key = lv_event_get_key(event);
    if(key == LV_KEY_LEFT) {
        move_selection(view, -1);
        lv_event_stop_bubbling(event);
    } else if(key == LV_KEY_RIGHT) {
        move_selection(view, 1);
        lv_event_stop_bubbling(event);
    }
}

static lv_obj_t *create_side_hint(lv_obj_t *page, int x,
                                  home_side_input_t *input,
                                  lv_obj_t **title_out)
{
    lv_obj_t *card = lv_obj_create(page);
    lv_obj_set_size(card, HOME_CARD_SIDE_W, HOME_CARD_SIDE_H);
    lv_obj_set_pos(card, x, HOME_CARD_SIDE_Y);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_EVENT_BUBBLE |
                    LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_set_style_radius(card, 18, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(SORANE_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(SORANE_COLOR_SURFACE_2), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_pad_all(card, 2, 0);

    lv_obj_t *title = lv_label_create(card);
    lv_label_set_text(title, "");
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_set_width(title, HOME_CARD_SIDE_W - 8);
    lv_obj_set_style_text_color(title, lv_color_hex(SORANE_COLOR_MUTED), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(title);
    *title_out = title;

    lv_obj_add_event_cb(card, on_side_clicked, LV_EVENT_CLICKED, input);
    lv_obj_add_event_cb(card, on_pointer_event, LV_EVENT_PRESSED, input->view);
    lv_obj_add_event_cb(card, on_pointer_event, LV_EVENT_PRESSING, input->view);
    lv_obj_add_event_cb(card, on_pointer_event, LV_EVENT_RELEASED, input->view);
    lv_obj_add_event_cb(card, on_pointer_event, LV_EVENT_PRESS_LOST, input->view);
    return card;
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
    home_view.suppress_side_click = false;

    sorane_theme_apply_page(page);

    (void)sorane_theme_label(page, "QUIET SIGNAL", 100, 53, 160, 18,
                             &lv_font_montserrat_14, SORANE_COLOR_MUTED,
                             LV_TEXT_ALIGN_CENTER);
    (void)sorane_theme_label(page, "Home", 92, 72, 176, 30,
                             &lv_font_montserrat_20, SORANE_COLOR_TEXT,
                             LV_TEXT_ALIGN_CENTER);

    left_input.view = &home_view;
    left_input.side = -1;
    right_input.view = &home_view;
    right_input.side = 1;
    home_view.left_card = create_side_hint(page, 32, &left_input,
                                            &home_view.left_title);
    home_view.right_card = create_side_hint(page, 260, &right_input,
                                             &home_view.right_title);

    home_view.center_card = lv_button_create(page);
    lv_obj_set_size(home_view.center_card, HOME_CARD_CENTER_W,
                    HOME_CARD_CENTER_H);
    lv_obj_set_pos(home_view.center_card, HOME_CARD_CENTER_X,
                   HOME_CARD_CENTER_Y);
    lv_obj_clear_flag(home_view.center_card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(home_view.center_card, LV_OBJ_FLAG_EVENT_BUBBLE |
                    LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_set_style_radius(home_view.center_card, 24, 0);
    lv_obj_set_style_bg_color(home_view.center_card,
                              lv_color_hex(SORANE_COLOR_ACCENT_DK), 0);
    lv_obj_set_style_bg_color(home_view.center_card,
                              lv_color_hex(SORANE_COLOR_SURFACE_2),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(home_view.center_card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(home_view.center_card,
                                  lv_color_hex(SORANE_COLOR_ACCENT), 0);
    lv_obj_set_style_border_width(home_view.center_card, 3, 0);
    lv_obj_set_style_outline_color(home_view.center_card,
                                   lv_color_hex(SORANE_COLOR_ACCENT),
                                   LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(home_view.center_card, 3,
                                   LV_STATE_FOCUSED);
    lv_obj_set_style_outline_pad(home_view.center_card, 2,
                                 LV_STATE_FOCUSED);
    lv_obj_set_style_pad_all(home_view.center_card, 8, 0);

    home_view.center_title = lv_label_create(home_view.center_card);
    lv_label_set_text(home_view.center_title, "");
    lv_label_set_long_mode(home_view.center_title, LV_LABEL_LONG_DOT);
    lv_obj_set_width(home_view.center_title, HOME_CARD_CENTER_W - 24);
    lv_obj_set_style_text_color(home_view.center_title,
                                lv_color_hex(SORANE_COLOR_TEXT), 0);
    lv_obj_set_style_text_font(home_view.center_title,
                               &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_align(home_view.center_title,
                                LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(home_view.center_title, LV_ALIGN_CENTER, 0, -12);

    home_view.center_detail = lv_label_create(home_view.center_card);
    lv_label_set_text(home_view.center_detail, "");
    lv_label_set_long_mode(home_view.center_detail, LV_LABEL_LONG_DOT);
    lv_obj_set_width(home_view.center_detail, HOME_CARD_CENTER_W - 28);
    lv_obj_set_style_text_color(home_view.center_detail,
                                lv_color_hex(SORANE_COLOR_MUTED), 0);
    lv_obj_set_style_text_font(home_view.center_detail,
                               &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_align(home_view.center_detail,
                                LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(home_view.center_detail, LV_ALIGN_CENTER, 0, 18);

    lv_obj_add_event_cb(home_view.center_card, on_center_clicked,
                        LV_EVENT_CLICKED, &home_view);
    lv_obj_add_event_cb(home_view.center_card, on_pointer_event,
                        LV_EVENT_PRESSED, &home_view);
    lv_obj_add_event_cb(home_view.center_card, on_pointer_event,
                        LV_EVENT_PRESSING, &home_view);
    lv_obj_add_event_cb(home_view.center_card, on_pointer_event,
                        LV_EVENT_RELEASED, &home_view);
    lv_obj_add_event_cb(home_view.center_card, on_pointer_event,
                        LV_EVENT_PRESS_LOST, &home_view);
    lv_obj_add_event_cb(home_view.center_card, on_key, LV_EVENT_KEY,
                        &home_view);

    home_view.position_label = sorane_theme_label(
        page, "", 132, 254, 96, 20, &lv_font_montserrat_14,
        SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    (void)sorane_theme_label(page, "Swipe or Left / Right; Enter opens", 74,
                             274, 212, 18, &lv_font_montserrat_14,
                             SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);

    render_selection(&home_view);
    lv_group_t *group = lv_group_get_default();
    if(group != NULL) {
        lv_group_add_obj(group, home_view.center_card);
        lv_group_focus_obj(home_view.center_card);
    }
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
    render_selection(&home_view);
}
