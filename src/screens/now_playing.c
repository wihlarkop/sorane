#include "screens.h"

#include <stdio.h>
#include <string.h>

#include "theme.h"

enum {
    PERIMETER_INSET = 8,
    COVER_X = 104,
    COVER_Y = 64,
    COVER_WIDTH = 152,
    COVER_HEIGHT = 76,
    TITLE_X = 46,
    TITLE_Y = 140,
    TITLE_WIDTH = 268,
    TITLE_HEIGHT = 26,
    CONTEXT_X = 46,
    CONTEXT_Y = 166,
    CONTEXT_WIDTH = 268,
    CONTEXT_HEIGHT = 20,
    META_Y = 186,
    META_HEIGHT = 18,
    SEEK_X = 64,
    SEEK_Y = 204,
    SEEK_WIDTH = 232,
    SEEK_HEIGHT = 48,
    PREVIOUS_X = 102,
    SIDE_CONTROL_Y = 259,
    SIDE_CONTROL_SIZE = 48,
    PLAY_X = 152,
    PLAY_Y = 262,
    PLAY_SIZE = 56,
    NEXT_X = 210
};

typedef struct now_playing_view {
    struct now_playing_view *next;
    lv_obj_t *page;
    sorane_ui_context_t ui_context;
    sorane_player_t *player;
    sorane_player_snapshot_t snapshot;
    bool has_snapshot;
    lv_obj_t *perimeter;
    lv_obj_t *cover;
    lv_obj_t *cover_field;
    lv_obj_t *cover_orbit;
    lv_obj_t *cover_ring;
    lv_obj_t *cover_core;
    lv_obj_t *cover_core_center;
    lv_obj_t *title;
    lv_obj_t *context;
    lv_obj_t *meta;
    lv_obj_t *seek;
    lv_obj_t *previous_button;
    lv_obj_t *play_button;
    lv_obj_t *next_button;
} now_playing_view_t;

static now_playing_view_t *views;

static now_playing_view_t *find_view(lv_obj_t *page)
{
    for(now_playing_view_t *view = views; view != NULL; view = view->next) {
        if(view->page == page) return view;
    }
    return NULL;
}

static void unlink_view(now_playing_view_t *view)
{
    now_playing_view_t **cursor = &views;
    while(*cursor != NULL) {
        if(*cursor == view) {
            *cursor = view->next;
            return;
        }
        cursor = &(*cursor)->next;
    }
}

static void on_view_delete(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_DELETE) return;
    now_playing_view_t *view = lv_event_get_user_data(event);
    if(view == NULL) return;
    unlink_view(view);
    lv_free(view);
}

static void on_artwork_clicked(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    now_playing_view_t *view = lv_event_get_user_data(event);
    if(view != NULL && view->ui_context.navigate != NULL) {
        view->ui_context.navigate(view->ui_context.user_data,
                               SORANE_DEST_ARTWORK_FOCUS);
    }
}

static lv_obj_t *make_shape(lv_obj_t *parent, int x, int y, int width, int height,
                            uint32_t color, int radius)
{
    lv_obj_t *shape = lv_obj_create(parent);
    if(shape == NULL) return NULL;
    lv_obj_set_pos(shape, x, y);
    lv_obj_set_size(shape, width, height);
    lv_obj_clear_flag(shape, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(shape, radius, 0);
    lv_obj_set_style_bg_color(shape, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(shape, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(shape, 0, 0);
    lv_obj_set_style_pad_all(shape, 0, 0);
    return shape;
}

static lv_obj_t *make_perimeter(lv_obj_t *page)
{
    lv_obj_t *perimeter = lv_obj_create(page);
    if(perimeter == NULL) return NULL;
    lv_obj_set_pos(perimeter, PERIMETER_INSET, PERIMETER_INSET);
    lv_obj_set_size(perimeter, 360 - PERIMETER_INSET * 2,
                    360 - PERIMETER_INSET * 2);
    lv_obj_clear_flag(perimeter, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(perimeter, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(perimeter, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(perimeter, lv_color_hex(SORANE_COLOR_SURFACE_2), 0);
    lv_obj_set_style_border_width(perimeter, 2, 0);
    lv_obj_set_style_pad_all(perimeter, 0, 0);
    return perimeter;
}

static void update_artwork(now_playing_view_t *view, uint32_t seed)
{
    static const uint32_t field_colors[] = {
        0x315451, 0x334F60, 0x514965, 0x3A5A5B
    };
    static const uint32_t orbit_colors[] = {
        0x24413F, 0x263D4A, 0x403B50, 0x2D4748
    };
    static const uint32_t core_colors[] = {
        SORANE_COLOR_ACCENT, 0x9CCED5, 0xB7C8E0, 0xA7D9D2
    };
    size_t palette = seed % (sizeof(field_colors) / sizeof(field_colors[0]));
    int field_width = 40 + (int)(seed % 9u);
    int orbit_size = 60 + (int)((seed >> 4) % 7u);
    int orbit_x = 77;
    int orbit_y = (COVER_HEIGHT - orbit_size) / 2;
    int core_size = 24 + (int)((seed >> 12) % 9u);
    int core_x = orbit_x + (orbit_size - core_size) / 2;
    int core_y = orbit_y + (orbit_size - core_size) / 2;
    int center_size = 8;
    int center_x = core_x + (core_size - center_size) / 2;
    int center_y = core_y + (core_size - center_size) / 2;

    if(view->cover_field != NULL) {
        lv_obj_set_size(view->cover_field, field_width, COVER_HEIGHT);
        lv_obj_set_style_bg_color(view->cover_field,
                                  lv_color_hex(field_colors[palette]), 0);
    }
    if(view->cover_orbit != NULL) {
        lv_obj_set_pos(view->cover_orbit, orbit_x, orbit_y);
        lv_obj_set_size(view->cover_orbit, orbit_size, orbit_size);
        lv_obj_set_style_bg_color(view->cover_orbit,
                                  lv_color_hex(orbit_colors[palette]), 0);
    }
    if(view->cover_ring != NULL) {
        lv_obj_set_pos(view->cover_ring, orbit_x, orbit_y);
        lv_obj_set_size(view->cover_ring, orbit_size, orbit_size);
        lv_obj_set_style_border_color(view->cover_ring,
                                      lv_color_hex(core_colors[palette]), 0);
    }
    if(view->cover_core != NULL) {
        lv_obj_set_pos(view->cover_core, core_x, core_y);
        lv_obj_set_size(view->cover_core, core_size, core_size);
        lv_obj_set_style_bg_color(view->cover_core,
                                  lv_color_hex(core_colors[palette]), 0);
    }
    if(view->cover_core_center != NULL) {
        lv_obj_set_pos(view->cover_core_center, center_x, center_y);
        lv_obj_set_size(view->cover_core_center, center_size, center_size);
    }
}

static void set_visible(lv_obj_t *object, bool visible)
{
    if(object == NULL) return;
    if(visible) lv_obj_clear_flag(object, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
}

static bool player_can_play(const now_playing_view_t *view)
{
    return view->player != NULL && view->player->ops != NULL &&
           view->has_snapshot &&
           (view->snapshot.playing ? view->player->ops->pause != NULL
                                  : view->player->ops->play != NULL);
}

static void set_playback_style(now_playing_view_t *view)
{
    if(view->play_button == NULL) return;
    bool playing = view->has_snapshot && view->snapshot.playing;
    lv_obj_set_style_bg_color(view->play_button,
                              lv_color_hex(playing ? SORANE_COLOR_ACCENT_DK
                                                   : SORANE_COLOR_SURFACE), 0);
    lv_obj_set_style_border_color(view->play_button,
                                  lv_color_hex(SORANE_COLOR_ACCENT), 0);
    lv_obj_set_style_border_width(view->play_button, 2, 0);
    sorane_theme_icon_button_set_icon(view->play_button,
                                      playing ? SORANE_ICON_PAUSE : SORANE_ICON_PLAY);
}

static void format_time(uint32_t milliseconds, char *out, size_t capacity)
{
    uint32_t seconds = milliseconds / 1000u;
    (void)snprintf(out, capacity, "%u:%02u",
                   (unsigned)(seconds / 60u), (unsigned)(seconds % 60u));
}

static void refresh_view(now_playing_view_t *view)
{
    sorane_player_snapshot_t snapshot;
    view->has_snapshot = sorane_player_snapshot(view->player, &snapshot);
    if(view->has_snapshot) view->snapshot = snapshot;
    bool has_track = view->has_snapshot &&
        view->snapshot.current_track_id[0] != '\0';

    if(has_track) {
        const char *title = view->snapshot.current_title[0] != '\0'
            ? view->snapshot.current_title : "Untitled track";
        const char *artist = view->snapshot.current_artist[0] != '\0'
            ? view->snapshot.current_artist : "Unknown artist";
        char context_text[SORANE_PLAYER_ARTIST_CAP + SORANE_PLAYER_ALBUM_CAP + 8];
        if(view->snapshot.current_album[0] != '\0') {
            (void)snprintf(context_text, sizeof(context_text), "%s / %s",
                           artist, view->snapshot.current_album);
        }
        else {
            (void)snprintf(context_text, sizeof(context_text), "%s", artist);
        }
        sorane_theme_set_label(view->title, title, &lv_font_montserrat_20);
        sorane_theme_set_label(view->context, context_text, &lv_font_montserrat_16);
        set_visible(view->title, true);
        set_visible(view->context, true);
        update_artwork(view, view->snapshot.current_artwork_seed);
    }
    else {
        const char *title = view->has_snapshot && view->snapshot.queue_count == 0u
            ? "Queue is empty" : "No track selected";
        const char *context = view->has_snapshot && view->snapshot.queue_count == 0u
            ? "Choose a track from Library" : "Player state unavailable";
        sorane_theme_set_label(view->title, title, &lv_font_montserrat_20);
        sorane_theme_set_label(view->context, context, &lv_font_montserrat_14);
        set_visible(view->title, true);
        set_visible(view->context, true);
        update_artwork(view, 0u);
    }

    bool can_progress = view->has_snapshot &&
        (view->snapshot.capabilities & SORANE_PLAYER_CAP_PROGRESS) != 0u &&
        view->snapshot.duration_ms > 0u;
    bool can_seek = can_progress &&
        (view->snapshot.capabilities & SORANE_PLAYER_CAP_SEEK) != 0u &&
        view->player != NULL && view->player->ops != NULL &&
        view->player->ops->seek != NULL;
    set_visible(view->seek, can_progress);
    if(view->seek != NULL) {
        if(can_seek) lv_obj_clear_state(view->seek, LV_STATE_DISABLED);
        else lv_obj_add_state(view->seek, LV_STATE_DISABLED);
    }
    set_visible(view->meta, can_progress ||
                (view->has_snapshot &&
                 (view->snapshot.capabilities & SORANE_PLAYER_CAP_VOLUME) != 0u));

    if(can_progress) {
        uint32_t position = view->snapshot.position_ms;
        if(position > view->snapshot.duration_ms) position = view->snapshot.duration_ms;
        int32_t slider_value = (int32_t)(((uint64_t)position * 1000u) /
                                        view->snapshot.duration_ms);
        lv_slider_set_value(view->seek, slider_value, LV_ANIM_OFF);
        char elapsed[16];
        char duration[16];
        format_time(position, elapsed, sizeof(elapsed));
        format_time(view->snapshot.duration_ms, duration, sizeof(duration));
        if((view->snapshot.capabilities & SORANE_PLAYER_CAP_VOLUME) != 0u) {
            char metadata[64];
            (void)snprintf(metadata, sizeof(metadata), "%s   DEMO VOL %u%%   %s",
                           elapsed, (unsigned)view->snapshot.volume_percent, duration);
            sorane_theme_set_label(view->meta, metadata, &lv_font_montserrat_14);
        }
        else {
            char metadata[40];
            (void)snprintf(metadata, sizeof(metadata), "%s                         %s",
                           elapsed, duration);
            sorane_theme_set_label(view->meta, metadata, &lv_font_montserrat_14);
        }
    }
    else if(view->has_snapshot &&
            (view->snapshot.capabilities & SORANE_PLAYER_CAP_VOLUME) != 0u) {
        char metadata[32];
        (void)snprintf(metadata, sizeof(metadata), "DEMO VOLUME %u%%",
                       (unsigned)view->snapshot.volume_percent);
        sorane_theme_set_label(view->meta, metadata, &lv_font_montserrat_14);
    }

    bool has_previous = view->has_snapshot && view->player != NULL &&
        view->player->ops != NULL && view->player->ops->previous != NULL;
    bool has_next = view->has_snapshot && view->player != NULL &&
        view->player->ops != NULL && view->player->ops->next != NULL;
    set_visible(view->previous_button, has_previous);
    set_visible(view->next_button, has_next);
    set_visible(view->play_button, player_can_play(view));
    set_playback_style(view);
}

static void on_previous(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    now_playing_view_t *view = lv_event_get_user_data(event);
    if(view != NULL && view->player != NULL) {
        (void)sorane_player_previous(view->player);
        refresh_view(view);
    }
}

static void on_play_pause(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    now_playing_view_t *view = lv_event_get_user_data(event);
    if(view != NULL && view->player != NULL) {
        (void)sorane_player_toggle(view->player);
        refresh_view(view);
    }
}

static void on_next(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    now_playing_view_t *view = lv_event_get_user_data(event);
    if(view != NULL && view->player != NULL) {
        (void)sorane_player_next(view->player);
        refresh_view(view);
    }
}

static void on_seek(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED) return;
    now_playing_view_t *view = lv_event_get_user_data(event);
    if(view == NULL || !view->has_snapshot || view->player == NULL ||
       view->snapshot.duration_ms == 0u) return;
    int32_t value = lv_slider_get_value(view->seek);
    uint32_t position = (uint32_t)(((uint64_t)value *
                                    view->snapshot.duration_ms) / 1000u);
    (void)sorane_player_seek(view->player, position);
    refresh_view(view);
}

static void create_view(lv_obj_t *page, const sorane_ui_context_t *context)
{
    sorane_theme_apply_page(page);
    now_playing_view_t *view = lv_malloc(sizeof(*view));
    if(view == NULL) return;
    (void)memset(view, 0, sizeof(*view));
    view->page = page;
    if(context != NULL) view->ui_context = *context;
    view->player = context == NULL ? NULL : context->player;
    view->next = views;
    views = view;

    lv_obj_t *lifetime_anchor = lv_obj_create(page);
    if(lifetime_anchor == NULL) {
        unlink_view(view);
        lv_free(view);
        return;
    }
    lv_obj_set_size(lifetime_anchor, 1, 1);
    lv_obj_set_pos(lifetime_anchor, 0, 0);
    lv_obj_set_style_bg_opa(lifetime_anchor, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(lifetime_anchor, 0, 0);
    lv_obj_add_flag(lifetime_anchor, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(lifetime_anchor, on_view_delete, LV_EVENT_DELETE, view);

    view->perimeter = make_perimeter(page);
    view->cover = make_shape(page, COVER_X, COVER_Y, COVER_WIDTH, COVER_HEIGHT,
                             SORANE_COLOR_SURFACE, 12);
    if(view->cover != NULL) {
        lv_obj_add_flag(view->cover, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(view->cover, on_artwork_clicked, LV_EVENT_CLICKED, view);
        lv_obj_set_style_clip_corner(view->cover, true, 0);
        lv_obj_set_style_border_color(view->cover,
                                      lv_color_hex(SORANE_COLOR_SURFACE_2), 0);
        lv_obj_set_style_border_width(view->cover, 1, 0);
        view->cover_field = make_shape(view->cover, 0, 0, 44, COVER_HEIGHT,
                                       0x315451, 0);
        (void)make_shape(view->cover, 14, 15, 27, 3,
                         SORANE_COLOR_ACCENT, 2);
        (void)make_shape(view->cover, 14, 23, 20, 2,
                         SORANE_COLOR_MUTED, 1);
        (void)make_shape(view->cover, 14, 57, 31, 4,
                         SORANE_COLOR_ACCENT, 2);
        (void)make_shape(view->cover, 53, 9, 1, 58,
                         SORANE_COLOR_SURFACE_2, 1);
        view->cover_orbit = make_shape(view->cover, 77, 8, 60, 60,
                                       0x24413F, LV_RADIUS_CIRCLE);
        view->cover_ring = lv_obj_create(view->cover);
        if(view->cover_ring != NULL) {
            lv_obj_set_pos(view->cover_ring, 77, 8);
            lv_obj_set_size(view->cover_ring, 60, 60);
            lv_obj_clear_flag(view->cover_ring,
                              LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_style_radius(view->cover_ring, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(view->cover_ring, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_color(view->cover_ring,
                                          lv_color_hex(SORANE_COLOR_ACCENT), 0);
            lv_obj_set_style_border_width(view->cover_ring, 2, 0);
            lv_obj_set_style_pad_all(view->cover_ring, 0, 0);
        }
        view->cover_core = make_shape(view->cover, 95, 26, 24, 24,
                                      SORANE_COLOR_ACCENT, LV_RADIUS_CIRCLE);
        view->cover_core_center = make_shape(view->cover, 103, 34, 8, 8,
                                             SORANE_COLOR_ACCENT_DK,
                                             LV_RADIUS_CIRCLE);
    }

    view->title = sorane_theme_label(page, "No track selected",
                                     TITLE_X, TITLE_Y, TITLE_WIDTH, TITLE_HEIGHT,
                                     &lv_font_montserrat_20,
                                     SORANE_COLOR_TEXT, LV_TEXT_ALIGN_CENTER);
    view->context = sorane_theme_label(page, "",
                                       CONTEXT_X, CONTEXT_Y, CONTEXT_WIDTH,
                                       CONTEXT_HEIGHT, &lv_font_montserrat_16,
                                       SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    view->meta = sorane_theme_label(page, "",
                                    46, META_Y, 268, META_HEIGHT,
                                    &lv_font_montserrat_14,
                                    SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    view->seek = lv_slider_create(page);
    if(view->seek != NULL) {
        lv_obj_set_pos(view->seek, SEEK_X, SEEK_Y);
        lv_obj_set_size(view->seek, SEEK_WIDTH, SEEK_HEIGHT);
        lv_slider_set_range(view->seek, 0, 1000);
        lv_slider_set_value(view->seek, 0, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(view->seek,
                                  lv_color_hex(SORANE_COLOR_SURFACE_2),
                                  LV_PART_MAIN);
        lv_obj_set_style_bg_opa(view->seek, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_transform_height(view->seek, -20, LV_PART_MAIN);
        lv_obj_set_style_pad_top(view->seek, 20, LV_PART_MAIN);
        lv_obj_set_style_pad_bottom(view->seek, 20, LV_PART_MAIN);
        lv_obj_set_style_radius(view->seek, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        lv_obj_set_style_bg_color(view->seek,
                                  lv_color_hex(SORANE_COLOR_ACCENT),
                                  LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(view->seek, LV_OPA_COVER, LV_PART_INDICATOR);
        lv_obj_set_style_radius(view->seek, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(view->seek,
                                  lv_color_hex(SORANE_COLOR_BACKGROUND), LV_PART_KNOB);
        lv_obj_set_style_border_color(view->seek,
                                      lv_color_hex(SORANE_COLOR_ACCENT), LV_PART_KNOB);
        lv_obj_set_style_border_width(view->seek, 2, LV_PART_KNOB);
        lv_obj_set_style_pad_all(view->seek, 0, LV_PART_KNOB);
        lv_obj_set_style_radius(view->seek, LV_RADIUS_CIRCLE, LV_PART_KNOB);
        lv_obj_add_event_cb(view->seek, on_seek, LV_EVENT_VALUE_CHANGED, view);
    }

    view->previous_button = sorane_theme_icon_button(page, SORANE_ICON_PREVIOUS,
                                                      PREVIOUS_X, SIDE_CONTROL_Y,
                                                      SIDE_CONTROL_SIZE,
                                                      SIDE_CONTROL_SIZE,
                                                      false, on_previous, view);
    view->play_button = sorane_theme_icon_button(page, SORANE_ICON_PLAY,
                                                  PLAY_X, PLAY_Y, PLAY_SIZE,
                                                  PLAY_SIZE, false,
                                                  on_play_pause, view);
    view->next_button = sorane_theme_icon_button(page, SORANE_ICON_NEXT,
                                                  NEXT_X, SIDE_CONTROL_Y,
                                                  SIDE_CONTROL_SIZE,
                                                  SIDE_CONTROL_SIZE,
                                                  false, on_next, view);
    refresh_view(view);
}

void sorane_now_playing_create(lv_obj_t *page, const sorane_ui_context_t *context)
{
    if(page == NULL) return;
    now_playing_view_t *view = find_view(page);
    if(view == NULL) {
        create_view(page, context);
        return;
    }
    view->player = context == NULL ? NULL : context->player;
    if(context != NULL) view->ui_context = *context;
    refresh_view(view);
}

void sorane_now_playing_refresh(lv_obj_t *page, const sorane_ui_context_t *context)
{
    if(page == NULL) return;
    now_playing_view_t *view = find_view(page);
    if(view == NULL) {
        create_view(page, context);
        return;
    }
    view->player = context == NULL ? NULL : context->player;
    if(context != NULL) view->ui_context = *context;
    refresh_view(view);
}
