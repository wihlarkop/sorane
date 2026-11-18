#include "ui.h"

#include "screens.h"
#include "theme.h"
#include "ui_shared.h"
#include "platform/search_input.h"

#include "lvgl.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    lv_obj_t *canvas;
    lv_obj_t *pages[SORANE_DEST_COLLECTIONS + 1];
    lv_group_t *groups[SORANE_DEST_COLLECTIONS + 1];
    lv_indev_t *keyboard;
    lv_timer_t *playback_timer;
    sorane_ui_context_t context;
    sorane_destination_t active_destination;
    sorane_destination_t previous_destination;
    lv_point_t edge_press;
    bool edge_press_active;
    uint32_t last_player_revision;
    char last_current_track_id[SORANE_PLAYER_TRACK_ID_CAP];
} sorane_ui_app_t;

static sorane_ui_app_t app;

static bool search_visible(void)
{
    return app.active_destination == SORANE_DEST_LIBRARY &&
           sorane_library_search_visible();
}

static const sorane_host_search_input_t search_input = {
    .visible = search_visible,
    .editing = sorane_library_search_query_focused,
    .commit = sorane_library_search_commit_text,
    .composition = sorane_library_search_set_composing,
    .wheel = sorane_library_search_wheel
};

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

static sorane_destination_t return_destination(void)
{
    switch(app.active_destination) {
    case SORANE_DEST_NOW_PLAYING:
        return is_page_destination(app.previous_destination) &&
                       app.previous_destination != SORANE_DEST_NOW_PLAYING
                   ? app.previous_destination
                   : SORANE_DEST_HOME;
    case SORANE_DEST_QUEUE:
    case SORANE_DEST_ARTWORK_FOCUS:
        return SORANE_DEST_NOW_PLAYING;
    case SORANE_DEST_LIBRARY:
    case SORANE_DEST_COLLECTIONS:
        return SORANE_DEST_HOME;
    default:
        return SORANE_DEST_HOME;
    }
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
    /* Global Menu is retired; Lyrics is a presentation state on Artwork Focus. */
    if(destination == SORANE_DEST_MENU) return;
    if(destination == SORANE_DEST_LYRICS) destination = SORANE_DEST_ARTWORK_FOCUS;
    if(!is_page_destination(destination)) destination = SORANE_DEST_HOME;

    app.active_destination = destination;
    app.edge_press_active = false;
    for(size_t i = 0; i < sizeof(page_destinations) / sizeof(page_destinations[0]); ++i) {
        sorane_destination_t page_destination = page_destinations[i];
        if(page_destination == destination) {
            lv_obj_clear_flag(app.pages[page_destination], LV_OBJ_FLAG_HIDDEN);
#if !defined(SORANE_REDUCED_MOTION)
            lv_obj_fade_in(app.pages[page_destination], 180, 0);
#else
            lv_obj_set_style_opa(app.pages[page_destination], LV_OPA_COVER, 0);
#endif
        }
        else {
            lv_obj_add_flag(app.pages[page_destination], LV_OBJ_FLAG_HIDDEN);
        }
    }

    lv_group_set_default(app.groups[(size_t)destination]);
    if(app.keyboard != NULL) {
        lv_indev_set_group(app.keyboard, app.groups[(size_t)destination]);
    }
    refresh_active_page();
}

static void navigate(void *user_data, sorane_destination_t destination)
{
    (void)user_data;
    /* Artwork Focus returns to Now Playing. Preserve Now Playing's own
     * origin so a round trip through artwork can still return to Search. */
    if(destination != SORANE_DEST_ARTWORK_FOCUS &&
       destination != SORANE_DEST_MENU && destination != SORANE_DEST_LYRICS &&
       destination != app.active_destination && is_page_destination(destination)) {
        app.previous_destination = app.active_destination;
    }
    set_active_destination(destination);
}

static void on_escape(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_KEY) return;
    uint32_t key = lv_event_get_key(event);
    if(key != LV_KEY_ESC && key != LV_KEY_BACKSPACE) return;
    if(app.active_destination == SORANE_DEST_HOME) return;
    /* Library and Collections own nested return state (detail/category, scroll
     * position, and selection); let their page handlers consume keyboard Back. */
    if(app.active_destination == SORANE_DEST_LIBRARY ||
       app.active_destination == SORANE_DEST_COLLECTIONS) return;
    set_active_destination(return_destination());
}

/* Global return is deliberately limited to the rightmost 24 px. Nested
 * Library/Collections pages own their return gesture so they can restore
 * their internal selection and scroll position before leaving the root. */
static void on_route_gesture(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_PRESS_LOST) {
        app.edge_press_active = false;
        return;
    }

    lv_indev_t *input = lv_indev_active();
    if(input == NULL || lv_indev_get_type(input) != LV_INDEV_TYPE_POINTER) return;
    lv_point_t point;
    lv_indev_get_point(input, &point);

    if(code == LV_EVENT_PRESSED) {
        app.edge_press_active = point.x >= 336;
        if(app.edge_press_active) app.edge_press = point;
        return;
    }
    if(code != LV_EVENT_RELEASED || !app.edge_press_active) return;

    app.edge_press_active = false;
    int dx = point.x - app.edge_press.x;
    int dy = point.y - app.edge_press.y;
    int abs_dy = dy < 0 ? -dy : dy;
    if(dx <= -48 && -dx > abs_dy && app.active_destination != SORANE_DEST_HOME) {
        set_active_destination(return_destination());
        lv_event_stop_bubbling(event);
    }
}

static lv_obj_t *create_page(lv_group_t *group)
{
    lv_group_set_default(group);
    lv_obj_t *page = lv_obj_create(app.canvas);
    sorane_theme_apply_page(page);
    lv_obj_add_flag(page, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(page, on_escape, LV_EVENT_KEY, NULL);
    if(group == app.groups[SORANE_DEST_NOW_PLAYING] ||
       group == app.groups[SORANE_DEST_QUEUE] ||
       group == app.groups[SORANE_DEST_ARTWORK_FOCUS]) {
        lv_obj_add_event_cb(page, on_route_gesture, LV_EVENT_PRESSED, NULL);
        lv_obj_add_event_cb(page, on_route_gesture, LV_EVENT_RELEASED, NULL);
        lv_obj_add_event_cb(page, on_route_gesture, LV_EVENT_PRESS_LOST, NULL);
    }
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
        if(app.active_destination == SORANE_DEST_NOW_PLAYING) {
            sorane_now_playing_refresh(app.pages[SORANE_DEST_NOW_PLAYING],
                                       &app.context);
        }
        else if(app.active_destination == SORANE_DEST_QUEUE && track_changed) {
            sorane_queue_refresh(app.pages[SORANE_DEST_QUEUE], &app.context);
        }
        else if(app.active_destination == SORANE_DEST_HOME && track_changed) {
            sorane_home_refresh(app.pages[SORANE_DEST_HOME], &app.context);
        }
    }
    if(app.active_destination == SORANE_DEST_ARTWORK_FOCUS) {
        sorane_artwork_focus_refresh(app.pages[SORANE_DEST_ARTWORK_FOCUS],
                                     &app.context);
    }
}

void sorane_ui_init(sorane_player_t *player)
{
    sorane_host_bind_search_input(&search_input);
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

    for(size_t i = 0; i <= SORANE_DEST_COLLECTIONS; ++i) {
        app.groups[i] = lv_group_create();
    }

    app.context.player = player;
    app.context.navigate = navigate;
    app.context.user_data = &app;

    app.pages[SORANE_DEST_NOW_PLAYING] = create_page(app.groups[SORANE_DEST_NOW_PLAYING]);
    sorane_now_playing_create(app.pages[SORANE_DEST_NOW_PLAYING], &app.context);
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
    lv_obj_add_flag(app.pages[SORANE_DEST_ARTWORK_FOCUS], LV_OBJ_FLAG_HIDDEN);

    app.pages[SORANE_DEST_COLLECTIONS] = create_page(app.groups[SORANE_DEST_COLLECTIONS]);
    sorane_library_extras_create(app.pages[SORANE_DEST_COLLECTIONS], &app.context);
    lv_obj_add_flag(app.pages[SORANE_DEST_COLLECTIONS], LV_OBJ_FLAG_HIDDEN);

    app.active_destination = SORANE_DEST_HOME;
    app.previous_destination = SORANE_DEST_HOME;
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
