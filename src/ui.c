#include "ui.h"

#include "screens.h"
#include "theme.h"
#include "ui_shared.h"

#include "lvgl.h"

typedef struct {
    lv_obj_t *canvas;
    lv_obj_t *pages[2];
    lv_obj_t *menu_overlay;
    lv_obj_t *menu_buttons[2];
    lv_group_t *groups[3];
    lv_indev_t *keyboard;
    sorane_ui_state_t state;
    sorane_ui_context_t context;
    sorane_destination_t active_destination;
    sorane_destination_t menu_origin_destination;
} sorane_ui_app_t;

static sorane_ui_app_t app;
static const sorane_destination_t menu_destinations[] = {
    SORANE_DEST_NOW_PLAYING,
    SORANE_DEST_LIBRARY
};

static void set_active_destination(sorane_destination_t destination)
{
    if(destination != SORANE_DEST_NOW_PLAYING &&
       destination != SORANE_DEST_LIBRARY) {
        destination = SORANE_DEST_NOW_PLAYING;
    }
    app.active_destination = destination;
    lv_obj_add_flag(app.menu_overlay, LV_OBJ_FLAG_HIDDEN);

    for(size_t i = 0; i < 2; ++i) {
        if(i == (size_t)destination) lv_obj_clear_flag(app.pages[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(app.pages[i], LV_OBJ_FLAG_HIDDEN);
    }

    lv_group_set_default(app.groups[(size_t)destination]);
    if(app.keyboard != NULL) lv_indev_set_group(app.keyboard, app.groups[(size_t)destination]);

    if(destination == SORANE_DEST_NOW_PLAYING) {
        sorane_now_playing_refresh(app.pages[SORANE_DEST_NOW_PLAYING], &app.context);
    }
    else {
        sorane_library_refresh(app.pages[SORANE_DEST_LIBRARY], &app.context);
    }
}

static void navigate(void *user_data, sorane_destination_t destination)
{
    (void)user_data;
    if(destination == SORANE_DEST_MENU) {
        if(lv_obj_has_flag(app.menu_overlay, LV_OBJ_FLAG_HIDDEN)) {
            app.menu_origin_destination = app.active_destination;
        }
        lv_obj_clear_flag(app.menu_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_group_set_default(app.groups[2]);
        if(app.keyboard != NULL) lv_indev_set_group(app.keyboard, app.groups[2]);
        if(app.menu_buttons[0] != NULL) lv_group_focus_obj(app.menu_buttons[0]);
        return;
    }
    set_active_destination(destination);
}

static void on_menu(lv_event_t *event)
{
    const sorane_ui_context_t *context = lv_event_get_user_data(event);
    if(context != NULL && context->navigate != NULL) {
        context->navigate(context->user_data, SORANE_DEST_MENU);
    }
}

static void on_menu_route(lv_event_t *event)
{
    const sorane_destination_t *destination = lv_event_get_user_data(event);
    if(destination != NULL) set_active_destination(*destination);
}

static void on_menu_close(lv_event_t *event)
{
    (void)event;
    set_active_destination(app.menu_origin_destination);
}

static void on_escape(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_KEY) return;
    uint32_t key = lv_event_get_key(event);
    if(key != LV_KEY_ESC && key != LV_KEY_BACKSPACE) return;

    if(!lv_obj_has_flag(app.menu_overlay, LV_OBJ_FLAG_HIDDEN)) {
        set_active_destination(app.menu_origin_destination);
    }
    else if(app.active_destination == SORANE_DEST_LIBRARY) {
        /* Library owns Escape to cancel scrub, close detail, then leave. */
        return;
    }
}

static lv_obj_t *create_page(lv_group_t *group)
{
    lv_group_set_default(group);
    lv_obj_t *page = lv_obj_create(app.canvas);
    sorane_theme_apply_page(page);
    lv_obj_add_flag(page, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(page, on_escape, LV_EVENT_KEY, NULL);
    return page;
}

void sorane_ui_init(void)
{
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(SORANE_COLOR_BACKGROUND), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

    app.canvas = lv_obj_create(screen);
    lv_obj_set_size(app.canvas, 360, 360);
    lv_obj_center(app.canvas);
    lv_obj_set_scrollbar_mode(app.canvas, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(app.canvas, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(app.canvas, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_clip_corner(app.canvas, true, 0);
    lv_obj_set_style_bg_color(app.canvas, lv_color_hex(SORANE_COLOR_BACKGROUND), 0);
    lv_obj_set_style_bg_opa(app.canvas, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(app.canvas, 0, 0);
    lv_obj_set_style_pad_all(app.canvas, 0, 0);

    for(size_t i = 0; i < 3; ++i) app.groups[i] = lv_group_create();

    app.state.current_track_index = 0;
    app.state.playing = false;
    app.context.state = &app.state;
    app.context.navigate = navigate;
    app.context.user_data = &app;

    app.pages[SORANE_DEST_NOW_PLAYING] = create_page(app.groups[SORANE_DEST_NOW_PLAYING]);
    sorane_now_playing_create(app.pages[SORANE_DEST_NOW_PLAYING], &app.context);
    sorane_theme_button(app.pages[SORANE_DEST_NOW_PLAYING], "MENU",
                        148, 34, 64, 48, false, on_menu, &app.context);

    app.pages[SORANE_DEST_LIBRARY] = create_page(app.groups[SORANE_DEST_LIBRARY]);
    sorane_library_create(app.pages[SORANE_DEST_LIBRARY], &app.context);
    lv_obj_add_flag(app.pages[SORANE_DEST_LIBRARY], LV_OBJ_FLAG_HIDDEN);

    lv_group_set_default(app.groups[2]);
    app.menu_overlay = lv_obj_create(app.canvas);
    lv_obj_set_size(app.menu_overlay, 360, 360);
    lv_obj_set_pos(app.menu_overlay, 0, 0);
    lv_obj_clear_flag(app.menu_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(app.menu_overlay, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_clip_corner(app.menu_overlay, true, 0);
    lv_obj_set_style_bg_color(app.menu_overlay, lv_color_hex(SORANE_COLOR_BACKGROUND), 0);
    lv_obj_set_style_bg_opa(app.menu_overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(app.menu_overlay,
                                  lv_color_hex(SORANE_COLOR_SURFACE_2), 0);
    lv_obj_set_style_border_width(app.menu_overlay, 1, 0);
    lv_obj_set_style_pad_all(app.menu_overlay, 0, 0);
    lv_obj_add_flag(app.menu_overlay, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(app.menu_overlay, on_escape, LV_EVENT_KEY, NULL);
    sorane_theme_label(app.menu_overlay, "MENU", 88, 98, 184, 26,
                       &lv_font_montserrat_20, SORANE_COLOR_TEXT, LV_TEXT_ALIGN_CENTER);

    const char *labels[] = { "Now Playing", "Library" };
    const int positions[] = { 136, 190 };
    for(size_t i = 0; i < 2; ++i) {
        app.menu_buttons[i] = sorane_theme_button(app.menu_overlay, labels[i],
                                                   88, positions[i], 184, 48,
                                                   false, on_menu_route,
                                                   (void *)&menu_destinations[i]);
    }

    lv_obj_t *queue_status = lv_obj_create(app.menu_overlay);
    lv_obj_set_pos(queue_status, 88, 244);
    lv_obj_set_size(queue_status, 184, 52);
    lv_obj_clear_flag(queue_status,
                      LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(queue_status, 14, 0);
    lv_obj_set_style_bg_color(queue_status, lv_color_hex(SORANE_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_opa(queue_status, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(queue_status,
                                  lv_color_hex(SORANE_COLOR_SURFACE_2), 0);
    lv_obj_set_style_border_width(queue_status, 1, 0);
    lv_obj_set_style_pad_all(queue_status, 0, 0);
    sorane_theme_label(queue_status, "Queue", 12, 6, 160, 20,
                       &lv_font_montserrat_16, SORANE_COLOR_TEXT,
                       LV_TEXT_ALIGN_LEFT);
    sorane_theme_label(queue_status, "Unavailable until S2", 12, 28, 160, 17,
                       &lv_font_montserrat_14, SORANE_COLOR_MUTED,
                       LV_TEXT_ALIGN_LEFT);
    (void)sorane_theme_icon_button(app.menu_overlay, SORANE_ICON_CLOSE,
                                   156, 38, 48, 48, false,
                                   on_menu_close, NULL);
    lv_obj_add_flag(app.menu_overlay, LV_OBJ_FLAG_HIDDEN);

    app.active_destination = SORANE_DEST_NOW_PLAYING;
    app.menu_origin_destination = SORANE_DEST_NOW_PLAYING;
    lv_group_set_default(app.groups[SORANE_DEST_NOW_PLAYING]);
    app.keyboard = lv_sdl_keyboard_create();
    if(app.keyboard != NULL) lv_indev_set_group(app.keyboard, app.groups[SORANE_DEST_NOW_PLAYING]);
}
