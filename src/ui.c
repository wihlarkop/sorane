#include "ui.h"

#include "screens.h"
#include "theme.h"
#include "ui_shared.h"

#include "lvgl.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    lv_obj_t *canvas;
    lv_obj_t *pages[SORANE_DEST_COLLECTIONS + 1];
    lv_obj_t *menu_overlay;
    lv_obj_t *menu_buttons[5];
    lv_group_t *groups[SORANE_DEST_COLLECTIONS + 2];
    lv_indev_t *keyboard;
    lv_timer_t *playback_timer;
    sorane_ui_context_t context;
    sorane_destination_t active_destination;
    sorane_destination_t menu_origin_destination;
    uint32_t last_player_revision;
    char last_current_track_id[SORANE_PLAYER_TRACK_ID_CAP];
} sorane_ui_app_t;

static sorane_ui_app_t app;
static const sorane_destination_t menu_destinations[] = {
    SORANE_DEST_HOME,
    SORANE_DEST_NOW_PLAYING,
    SORANE_DEST_LIBRARY,
    SORANE_DEST_QUEUE,
    SORANE_DEST_COLLECTIONS
};

enum { MENU_GROUP = SORANE_DEST_COLLECTIONS + 1 };

static const sorane_destination_t page_destinations[] = {
    SORANE_DEST_NOW_PLAYING,
    SORANE_DEST_LIBRARY,
    SORANE_DEST_QUEUE,
    SORANE_DEST_HOME,
    SORANE_DEST_ARTWORK_FOCUS,
    SORANE_DEST_COLLECTIONS
};

static bool is_page_destination(sorane_destination_t destination)
{
    for(size_t i = 0; i < sizeof(page_destinations) / sizeof(page_destinations[0]); ++i) {
        if(page_destinations[i] == destination) return true;
    }
    return false;
}

static lv_indev_t *find_keypad_input(void)
{
    lv_indev_t *input = lv_indev_get_next(NULL);
    while(input != NULL) {
        if(lv_indev_get_type(input) == LV_INDEV_TYPE_KEYPAD) return input;
        input = lv_indev_get_next(input);
    }
    return NULL;
}

static void refresh_active_page(void)
{
    switch(app.active_destination) {
    case SORANE_DEST_NOW_PLAYING:
        sorane_now_playing_refresh(app.pages[SORANE_DEST_NOW_PLAYING], &app.context);
        break;
    case SORANE_DEST_LIBRARY:
        sorane_library_refresh(app.pages[SORANE_DEST_LIBRARY], &app.context);
        break;
    case SORANE_DEST_QUEUE:
        sorane_queue_refresh(app.pages[SORANE_DEST_QUEUE], &app.context);
        break;
    case SORANE_DEST_HOME:
        sorane_home_refresh(app.pages[SORANE_DEST_HOME], &app.context);
        break;
    case SORANE_DEST_ARTWORK_FOCUS:
        sorane_artwork_focus_refresh(app.pages[SORANE_DEST_ARTWORK_FOCUS],
                                     &app.context);
        break;
    case SORANE_DEST_COLLECTIONS:
        sorane_library_extras_refresh(app.pages[SORANE_DEST_COLLECTIONS],
                                      &app.context);
        break;
    default:
        break;
    }
}

static void set_active_destination(sorane_destination_t destination)
{
    if(!is_page_destination(destination)) {
        destination = SORANE_DEST_HOME;
    }
    app.active_destination = destination;
    lv_obj_add_flag(app.menu_overlay, LV_OBJ_FLAG_HIDDEN);

    for(size_t i = 0; i < sizeof(page_destinations) / sizeof(page_destinations[0]); ++i) {
        sorane_destination_t page_destination = page_destinations[i];
        if(page_destination == destination) {
            lv_obj_clear_flag(app.pages[page_destination], LV_OBJ_FLAG_HIDDEN);
        }
        else {
            lv_obj_add_flag(app.pages[page_destination], LV_OBJ_FLAG_HIDDEN);
        }
    }

    lv_group_set_default(app.groups[(size_t)destination]);
    if(app.keyboard != NULL) lv_indev_set_group(app.keyboard, app.groups[(size_t)destination]);
    refresh_active_page();
}

static void navigate(void *user_data, sorane_destination_t destination)
{
    (void)user_data;
    if(destination == SORANE_DEST_MENU) {
        if(lv_obj_has_flag(app.menu_overlay, LV_OBJ_FLAG_HIDDEN)) {
            app.menu_origin_destination = app.active_destination;
        }
        lv_obj_clear_flag(app.menu_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_group_set_default(app.groups[MENU_GROUP]);
        if(app.keyboard != NULL) lv_indev_set_group(app.keyboard, app.groups[MENU_GROUP]);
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
    else if(app.active_destination == SORANE_DEST_NOW_PLAYING) {
        set_active_destination(SORANE_DEST_HOME);
    }
    else if(app.active_destination == SORANE_DEST_ARTWORK_FOCUS) {
        set_active_destination(SORANE_DEST_NOW_PLAYING);
    }
}

static lv_obj_t *create_page(lv_group_t *group)
{
    lv_group_set_default(group);
    lv_obj_t *page = lv_obj_create(app.canvas);
    sorane_theme_apply_page(page);
    lv_obj_add_flag(page, LV_OBJ_FLAG_EVENT_BUBBLE);
    return page;
}

static void on_playback_tick(lv_timer_t *timer)
{
    (void)timer;
    sorane_player_advance_mock_time(app.context.player, 250);

    sorane_player_snapshot_t snapshot;
    if(!sorane_player_snapshot(app.context.player, &snapshot)) return;

    bool state_changed = snapshot.revision != app.last_player_revision;
    bool track_changed = strcmp(snapshot.current_track_id,
                                app.last_current_track_id) != 0;
    if(state_changed || track_changed) {
        app.last_player_revision = snapshot.revision;
        (void)snprintf(app.last_current_track_id,
                       sizeof(app.last_current_track_id), "%s",
                       snapshot.current_track_id);
        if(app.active_destination == SORANE_DEST_NOW_PLAYING &&
           (state_changed || track_changed)) {
            sorane_now_playing_refresh(app.pages[SORANE_DEST_NOW_PLAYING],
                                       &app.context);
        }
        else if(app.active_destination == SORANE_DEST_QUEUE && track_changed) {
            sorane_queue_refresh(app.pages[SORANE_DEST_QUEUE], &app.context);
        }
    }
    if(app.active_destination == SORANE_DEST_ARTWORK_FOCUS) {
        sorane_artwork_focus_refresh(app.pages[SORANE_DEST_ARTWORK_FOCUS],
                                     &app.context);
    }
}

static void make_menu(void)
{
    lv_group_set_default(app.groups[MENU_GROUP]);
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
    sorane_theme_label(app.menu_overlay, "MENU", 120, 92, 120, 26,
                       &lv_font_montserrat_20, SORANE_COLOR_TEXT, LV_TEXT_ALIGN_CENTER);

    const char *labels[] = { "Home", "Now Playing", "Library", "Queue", "Collections" };
    const int positions_x[] = { 74, 186 };
    for(size_t i = 0; i < 5; ++i) {
        app.menu_buttons[i] = sorane_theme_button(app.menu_overlay, labels[i],
                                                   positions_x[i % 2],
                                                   124 + (int)(i / 2) * 56,
                                                   100, 48,
                                                   false, on_menu_route,
                                                   (void *)&menu_destinations[i]);
    }

    (void)sorane_theme_icon_button(app.menu_overlay, SORANE_ICON_CLOSE,
                                   156, 32, 48, 48, false,
                                   on_menu_close, NULL);
    lv_obj_add_flag(app.menu_overlay, LV_OBJ_FLAG_HIDDEN);
}

void sorane_ui_init(sorane_player_t *player)
{
    memset(&app, 0, sizeof(app));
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

    for(size_t i = 0; i <= MENU_GROUP; ++i) app.groups[i] = lv_group_create();

    app.context.player = player;
    app.context.navigate = navigate;
    app.context.user_data = &app;

    app.pages[SORANE_DEST_NOW_PLAYING] = create_page(app.groups[SORANE_DEST_NOW_PLAYING]);
    sorane_now_playing_create(app.pages[SORANE_DEST_NOW_PLAYING], &app.context);
    lv_obj_add_event_cb(app.pages[SORANE_DEST_NOW_PLAYING], on_escape,
                        LV_EVENT_KEY, NULL);
    sorane_theme_button(app.pages[SORANE_DEST_NOW_PLAYING], "MENU",
                        148, 34, 64, 48, false, on_menu, &app.context);
    lv_obj_add_flag(app.pages[SORANE_DEST_NOW_PLAYING], LV_OBJ_FLAG_HIDDEN);

    app.pages[SORANE_DEST_LIBRARY] = create_page(app.groups[SORANE_DEST_LIBRARY]);
    sorane_library_create(app.pages[SORANE_DEST_LIBRARY], &app.context);
    lv_obj_add_flag(app.pages[SORANE_DEST_LIBRARY], LV_OBJ_FLAG_HIDDEN);

    app.pages[SORANE_DEST_QUEUE] = create_page(app.groups[SORANE_DEST_QUEUE]);
    sorane_queue_create(app.pages[SORANE_DEST_QUEUE], &app.context);
    lv_obj_add_flag(app.pages[SORANE_DEST_QUEUE], LV_OBJ_FLAG_HIDDEN);

    app.pages[SORANE_DEST_HOME] = create_page(app.groups[SORANE_DEST_HOME]);
    sorane_home_create(app.pages[SORANE_DEST_HOME], &app.context);
    lv_obj_add_flag(app.pages[SORANE_DEST_HOME], LV_OBJ_FLAG_HIDDEN);

    app.pages[SORANE_DEST_ARTWORK_FOCUS] = create_page(app.groups[SORANE_DEST_ARTWORK_FOCUS]);
    sorane_artwork_focus_create(app.pages[SORANE_DEST_ARTWORK_FOCUS], &app.context);
    lv_obj_add_event_cb(app.pages[SORANE_DEST_ARTWORK_FOCUS], on_escape,
                        LV_EVENT_KEY, NULL);
    lv_obj_add_flag(app.pages[SORANE_DEST_ARTWORK_FOCUS], LV_OBJ_FLAG_HIDDEN);

    app.pages[SORANE_DEST_COLLECTIONS] = create_page(app.groups[SORANE_DEST_COLLECTIONS]);
    sorane_library_extras_create(app.pages[SORANE_DEST_COLLECTIONS], &app.context);
    lv_obj_add_flag(app.pages[SORANE_DEST_COLLECTIONS], LV_OBJ_FLAG_HIDDEN);

    make_menu();

    app.active_destination = SORANE_DEST_HOME;
    app.menu_origin_destination = SORANE_DEST_HOME;
    lv_obj_clear_flag(app.pages[SORANE_DEST_HOME], LV_OBJ_FLAG_HIDDEN);
    lv_group_set_default(app.groups[SORANE_DEST_HOME]);
    app.keyboard = find_keypad_input();
    if(app.keyboard != NULL) lv_indev_set_group(app.keyboard, app.groups[SORANE_DEST_HOME]);

    sorane_player_snapshot_t snapshot;
    if(sorane_player_snapshot(player, &snapshot)) {
        app.last_player_revision = snapshot.revision;
        (void)snprintf(app.last_current_track_id,
                       sizeof(app.last_current_track_id), "%s",
                       snapshot.current_track_id);
    }
    app.playback_timer = lv_timer_create(on_playback_tick, 250, NULL);
}
