#include "screens.h"

#include <stdio.h>
#include <string.h>

#include "demo_library.h"

enum {
    COVER_X = 122,
    COVER_Y = 82,
    COVER_WIDTH = 116,
    COVER_HEIGHT = 106
};

typedef struct now_playing_view {
    struct now_playing_view *next;
    lv_obj_t *page;
    sorane_ui_state_t *state;
    lv_obj_t *cover;
    lv_obj_t *cover_field;
    lv_obj_t *cover_orbit;
    lv_obj_t *cover_ring;
    lv_obj_t *cover_core;
    lv_obj_t *title;
    lv_obj_t *context;
    lv_obj_t *previous_button;
    lv_obj_t *previous_label;
    lv_obj_t *play_button;
    lv_obj_t *play_label;
    lv_obj_t *next_button;
    lv_obj_t *next_label;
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

static void update_artwork(now_playing_view_t *view, uint32_t seed)
{
    static const uint32_t field_colors[] = {
        0x274946, 0x2E4656, 0x4A405D, 0x365253
    };
    static const uint32_t orbit_colors[] = {
        0x365F5B, 0x3A596C, 0x5D526D, 0x3D6667
    };
    static const uint32_t core_colors[] = {
        SORANE_COLOR_ACCENT, 0x9CCED5, 0xB7C8E0, 0xA7D9D2
    };

    size_t palette = seed % (sizeof(field_colors) / sizeof(field_colors[0]));
    int field_width = 30 + (int)(seed % 43u);
    int orbit_size = 64 + (int)((seed >> 4) % 13u);
    int orbit_x = 29 + (int)((seed >> 8) % 7u);
    int orbit_y = (COVER_HEIGHT - orbit_size) / 2;
    int core_size = 28 + (int)((seed >> 12) % 13u);
    int core_x = orbit_x + (orbit_size - core_size) / 2;
    int core_y = orbit_y + (orbit_size - core_size) / 2;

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
}

static lv_obj_t *make_control(lv_obj_t *page, const char *text, int x,
                               lv_event_cb_t callback, now_playing_view_t *view,
                               lv_obj_t **label_out)
{
    lv_obj_t *button = sorane_theme_button(page, text, x, 262, 48, 48, false,
                                           callback, view);
    if(button == NULL) return NULL;

    lv_obj_t *label = lv_obj_get_child(button, 0);
    if(label == NULL) {
        label = lv_label_create(button);
        if(label != NULL) {
            sorane_theme_set_label(label, text, &lv_font_montserrat_14);
            lv_obj_center(label);
        }
    }
    if(label != NULL) {
        lv_obj_set_style_text_color(label, lv_color_hex(SORANE_COLOR_TEXT), 0);
    }
    *label_out = label;
    return button;
}

static void set_button_visible(lv_obj_t *button, bool visible)
{
    if(button == NULL) return;
    if(visible) lv_obj_clear_flag(button, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(button, LV_OBJ_FLAG_HIDDEN);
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
        const char *title = track->title == NULL || track->title[0] == '\0'
            ? "Track title unavailable" : track->title;
        sorane_theme_set_label(view->title, title, &lv_font_montserrat_20);

        const char *artist = track->artist == NULL ? "" : track->artist;
        const char *album = track->album == NULL ? "" : track->album;
        char context_text[192];
        if(artist[0] != '\0' && album[0] != '\0') {
            (void)snprintf(context_text, sizeof(context_text), "%s / %s",
                           artist, album);
        } else if(artist[0] != '\0') {
            (void)snprintf(context_text, sizeof(context_text), "%s", artist);
        } else if(album[0] != '\0') {
            (void)snprintf(context_text, sizeof(context_text), "%s", album);
        } else {
            (void)snprintf(context_text, sizeof(context_text), "Artist and album unavailable");
        }
        sorane_theme_set_label(view->context, context_text,
                               &lv_font_montserrat_14);
        update_artwork(view, track->artwork_seed);
    } else {
        sorane_theme_set_label(view->title,
                               track_count == 0u ? "Library is empty" : "Track unavailable",
                               &lv_font_montserrat_20);
        sorane_theme_set_label(view->context,
                               track_count == 0u ? "No demo tracks available" : "Metadata unavailable",
                               &lv_font_montserrat_14);
        update_artwork(view, 0u);
    }

    bool controls_available = view->state != NULL && track != NULL;
    set_button_visible(view->previous_button, controls_available);
    set_button_visible(view->next_button, controls_available);
    set_button_visible(view->play_button, controls_available);
    if(view->play_label != NULL) {
        sorane_theme_set_label(view->play_label,
                               view->state != NULL && view->state->playing
                                   ? "PAUSE" : "PLAY",
                               &lv_font_montserrat_14);
    }
    if(view->play_button != NULL) {
        uint32_t fill = view->state != NULL && view->state->playing
            ? SORANE_COLOR_ACCENT_DK : SORANE_COLOR_SURFACE;
        lv_obj_set_style_bg_color(view->play_button, lv_color_hex(fill), 0);
        lv_obj_set_style_border_color(view->play_button,
                                      lv_color_hex(SORANE_COLOR_ACCENT), 0);
        lv_obj_set_style_border_width(view->play_button, 1, 0);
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

    view->cover = make_shape(page, COVER_X, COVER_Y, COVER_WIDTH, COVER_HEIGHT,
                             SORANE_COLOR_SURFACE, 10);
    if(view->cover != NULL) {
        view->cover_field = make_shape(view->cover, 0, 0, 52, COVER_HEIGHT,
                                       0x274946, 0);
        view->cover_orbit = make_shape(view->cover, 31, 18, 68, 68,
                                       0x365F5B, LV_RADIUS_CIRCLE);
        view->cover_ring = lv_obj_create(view->cover);
        if(view->cover_ring != NULL) {
            lv_obj_set_pos(view->cover_ring, 31, 18);
            lv_obj_set_size(view->cover_ring, 68, 68);
            lv_obj_clear_flag(view->cover_ring,
                              LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_style_radius(view->cover_ring, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(view->cover_ring, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_color(view->cover_ring,
                                          lv_color_hex(SORANE_COLOR_ACCENT), 0);
            lv_obj_set_style_border_width(view->cover_ring, 2, 0);
            lv_obj_set_style_pad_all(view->cover_ring, 0, 0);
        }
        view->cover_core = make_shape(view->cover, 51, 38, 34, 34,
                                      SORANE_COLOR_ACCENT, LV_RADIUS_CIRCLE);
        (void)make_shape(view->cover, 12, 14, 22, 4,
                         SORANE_COLOR_ACCENT, 2);
        (void)make_shape(view->cover, 12, 22, 36, 3,
                         0xBEC9C8, 1);
        (void)make_shape(view->cover, 12, 80, 44, 5,
                         0x91D8C9, 2);
    }

    view->title = sorane_theme_label(page, "Nothing playing", 68, 194, 224, 25,
                                     &lv_font_montserrat_20,
                                     SORANE_COLOR_TEXT, LV_TEXT_ALIGN_CENTER);
    view->context = sorane_theme_label(page, "Select a track from Library",
                                       80, 220, 200, 23,
                                       &lv_font_montserrat_14,
                                       SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    view->previous_button = make_control(page, "PREV", 100, on_previous,
                                         view, &view->previous_label);
    view->play_button = make_control(page, "PLAY", 156, on_play_pause,
                                     view, &view->play_label);
    view->next_button = make_control(page, "NEXT", 212, on_next,
                                     view, &view->next_label);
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
