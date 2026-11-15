#include "screens.h"

#include <stdio.h>
#include <string.h>

#include "demo_library.h"
#include "theme.h"

enum {
    PERIMETER_INSET = 8,
    COVER_X = 104,
    COVER_Y = 76,
    COVER_WIDTH = 152,
    COVER_HEIGHT = 76,
    TITLE_X = 46,
    TITLE_Y = 160,
    TITLE_Y_WITHOUT_CONTEXT = 176,
    TITLE_WIDTH = 268,
    TITLE_HEIGHT = 26,
    CONTEXT_X = 46,
    CONTEXT_Y = 190,
    CONTEXT_WIDTH = 268,
    CONTEXT_HEIGHT = 18,
    PREVIOUS_X = 100,
    SIDE_CONTROL_Y = 240,
    SIDE_CONTROL_SIZE = 48,
    PLAY_X = 152,
    PLAY_Y = 236,
    PLAY_SIZE = 56,
    NEXT_X = 212,
    CAPTION_Y = 298,
    CAPTION_HEIGHT = 18
};

typedef struct now_playing_view {
    struct now_playing_view *next;
    lv_obj_t *page;
    sorane_ui_state_t *state;
    lv_obj_t *perimeter;
    lv_obj_t *cover;
    lv_obj_t *cover_field;
    lv_obj_t *cover_orbit;
    lv_obj_t *cover_ring;
    lv_obj_t *cover_core;
    lv_obj_t *cover_core_center;
    lv_obj_t *title;
    lv_obj_t *context;
    lv_obj_t *previous_button;
    lv_obj_t *play_button;
    lv_obj_t *next_button;
    lv_obj_t *previous_caption;
    lv_obj_t *play_caption;
    lv_obj_t *next_caption;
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

static void set_playback_style(now_playing_view_t *view, bool playing)
{
    if(view->play_button == NULL) return;
    lv_obj_set_style_bg_color(view->play_button,
                              lv_color_hex(playing ? SORANE_COLOR_ACCENT_DK
                                                   : SORANE_COLOR_SURFACE), 0);
    lv_obj_set_style_border_color(view->play_button,
                                  lv_color_hex(SORANE_COLOR_ACCENT), 0);
    lv_obj_set_style_border_width(view->play_button, 2, 0);
    sorane_theme_icon_button_set_icon(view->play_button,
                                      playing ? SORANE_ICON_PAUSE : SORANE_ICON_PLAY);
    sorane_theme_set_label(view->play_caption, playing ? "PAUSE" : "PLAY",
                           &lv_font_montserrat_14);
}

static bool set_context(now_playing_view_t *view, const sorane_demo_track_t *track)
{
    if(view->context == NULL) return false;
    const char *artist = track != NULL && track->artist != NULL ? track->artist : "";
    const char *album = track != NULL && track->album != NULL ? track->album : "";
    bool has_artist = artist[0] != '\0';
    bool has_album = album[0] != '\0';
    char context_text[192];

    if(has_artist && has_album) {
        (void)snprintf(context_text, sizeof(context_text), "%s \xC2\xB7 %s",
                       artist, album);
    }
    else if(has_artist) {
        (void)snprintf(context_text, sizeof(context_text), "%s", artist);
    }
    else if(has_album) {
        (void)snprintf(context_text, sizeof(context_text), "%s", album);
    }
    else {
        context_text[0] = '\0';
    }

    sorane_theme_set_label(view->context, context_text, &lv_font_montserrat_14);
    set_visible(view->context, context_text[0] != '\0');
    return context_text[0] != '\0';
}

static void refresh_view(now_playing_view_t *view)
{
    size_t track_count = sorane_demo_count(SORANE_DEMO_TRACKS);
    const sorane_demo_track_t *track = NULL;
    if(view->state != NULL && track_count > 0u) {
        size_t index = view->state->current_track_index % track_count;
        track = sorane_demo_track_at(index);
    }

    if(track != NULL) {
        const char *title = track->title != NULL && track->title[0] != '\0'
            ? track->title : "Untitled track";
        sorane_theme_set_label(view->title, title, &lv_font_montserrat_20);
        set_visible(view->title, true);
        bool has_context = set_context(view, track);
        if(view->title != NULL) {
            lv_obj_set_pos(view->title, TITLE_X,
                           has_context ? TITLE_Y : TITLE_Y_WITHOUT_CONTEXT);
        }
        update_artwork(view, track->artwork_seed);
    }
    else {
        const char *title = track_count == 0u ? "Library is empty" : "No track selected";
        const char *context = track_count == 0u
            ? "No demo tracks available" : "Open Library to choose a track";
        sorane_theme_set_label(view->title, title, &lv_font_montserrat_20);
        sorane_theme_set_label(view->context, context, &lv_font_montserrat_14);
        if(view->title != NULL) lv_obj_set_pos(view->title, TITLE_X, TITLE_Y);
        set_visible(view->title, true);
        set_visible(view->context, true);
        update_artwork(view, 0u);
    }

    bool controls_available = view->state != NULL && track != NULL;
    set_visible(view->previous_button, controls_available);
    set_visible(view->play_button, controls_available);
    set_visible(view->next_button, controls_available);
    set_visible(view->previous_caption, controls_available);
    set_visible(view->play_caption, controls_available);
    set_visible(view->next_caption, controls_available);
    if(view->play_button != NULL) {
        set_playback_style(view, view->state != NULL && view->state->playing);
    }
}

static void on_previous(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    now_playing_view_t *view = lv_event_get_user_data(event);
    if(view == NULL || view->state == NULL) return;
    size_t track_count = sorane_demo_count(SORANE_DEMO_TRACKS);
    if(track_count == 0u) return;
    size_t index = view->state->current_track_index % track_count;
    view->state->current_track_index = (index + track_count - 1u) % track_count;
    refresh_view(view);
}

static void on_play_pause(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    now_playing_view_t *view = lv_event_get_user_data(event);
    if(view == NULL || view->state == NULL ||
       sorane_demo_count(SORANE_DEMO_TRACKS) == 0u) return;
    view->state->playing = !view->state->playing;
    refresh_view(view);
}

static void on_next(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    now_playing_view_t *view = lv_event_get_user_data(event);
    if(view == NULL || view->state == NULL) return;
    size_t track_count = sorane_demo_count(SORANE_DEMO_TRACKS);
    if(track_count == 0u) return;
    size_t index = view->state->current_track_index % track_count;
    view->state->current_track_index = (index + 1u) % track_count;
    refresh_view(view);
}

static void create_view(lv_obj_t *page, const sorane_ui_context_t *context)
{
    sorane_theme_apply_page(page);
    now_playing_view_t *view = lv_malloc(sizeof(*view));
    if(view == NULL) return;
    (void)memset(view, 0, sizeof(*view));
    view->page = page;
    view->state = context == NULL ? NULL : context->state;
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
    view->context = sorane_theme_label(page, "", CONTEXT_X, CONTEXT_Y,
                                       CONTEXT_WIDTH, CONTEXT_HEIGHT,
                                       &lv_font_montserrat_14,
                                       SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    view->previous_button = sorane_theme_icon_button(page, SORANE_ICON_PREVIOUS,
                                                      PREVIOUS_X, SIDE_CONTROL_Y,
                                                      SIDE_CONTROL_SIZE, SIDE_CONTROL_SIZE,
                                                      false, on_previous, view);
    view->play_button = sorane_theme_icon_button(page, SORANE_ICON_PLAY,
                                                  PLAY_X, PLAY_Y, PLAY_SIZE, PLAY_SIZE,
                                                  false, on_play_pause, view);
    view->next_button = sorane_theme_icon_button(page, SORANE_ICON_NEXT,
                                                  NEXT_X, SIDE_CONTROL_Y,
                                                  SIDE_CONTROL_SIZE, SIDE_CONTROL_SIZE,
                                                  false, on_next, view);

    view->previous_caption = sorane_theme_label(page, "PREV", 104, CAPTION_Y,
                                                 40, CAPTION_HEIGHT,
                                                 &lv_font_montserrat_14,
                                                 SORANE_COLOR_MUTED,
                                                 LV_TEXT_ALIGN_CENTER);
    view->play_caption = sorane_theme_label(page, "PLAY", 152, CAPTION_Y,
                                             56, CAPTION_HEIGHT,
                                             &lv_font_montserrat_14,
                                             SORANE_COLOR_TEXT,
                                             LV_TEXT_ALIGN_CENTER);
    view->next_caption = sorane_theme_label(page, "NEXT", 216, CAPTION_Y,
                                             40, CAPTION_HEIGHT,
                                             &lv_font_montserrat_14,
                                             SORANE_COLOR_MUTED,
                                             LV_TEXT_ALIGN_CENTER);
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
    view->state = context == NULL ? NULL : context->state;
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
    view->state = context == NULL ? NULL : context->state;
    refresh_view(view);
}
