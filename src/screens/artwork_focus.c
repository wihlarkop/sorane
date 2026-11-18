#include "screens.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "artwork/fallback_image.h"
#include "demo_lyrics.h"
#include "lyrics/demo_lrc.h"
#include "theme.h"

enum {
    ART_SIZE = 140,
    ART_X = 110,
    ART_Y = 50,
    LYRICS_TRANSITION_MS = 180,
    LYRICS_SWIPE_DISTANCE = 50
};

typedef struct {
    sorane_ui_context_t context;
    lv_obj_t *page;
    lv_obj_t *artwork;
    lv_obj_t *artwork_field;
    lv_obj_t *artwork_orbit;
    lv_obj_t *artwork_ring;
    lv_obj_t *artwork_core;
    lv_obj_t *artwork_center;
    lv_obj_t *fallback_image;
    lv_obj_t *lyrics_surface;
    lv_obj_t *track_title;
    lv_obj_t *artist;
    lv_obj_t *lyrics_heading;
    lv_obj_t *lyric_previous;
    lv_obj_t *lyric_active;
    lv_obj_t *lyric_next;
    lv_obj_t *lyrics_unavailable;
    lv_obj_t *lyrics_detail;
    lv_obj_t *progress;
    lv_obj_t *time;
    lv_obj_t *hint;
    bool lyrics_visible;
    bool swipe_pending;
    lv_point_t swipe_start;
    char track_id[SORANE_PLAYER_TRACK_ID_CAP];
    sorane_lrc_status lrc_status;
    sorane_lrc_document *lrc;
} focus_view_t;

static focus_view_t view;

static lv_obj_t *make_shape(lv_obj_t *parent, int x, int y, int width,
                            int height, int radius, uint32_t color)
{
    lv_obj_t *shape = lv_obj_create(parent);
    if(shape == NULL) return NULL;
    lv_obj_set_pos(shape, x, y);
    lv_obj_set_size(shape, width, height);
    lv_obj_clear_flag(shape, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE |
                             LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_set_style_radius(shape, radius, 0);
    lv_obj_set_style_bg_color(shape, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(shape, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(shape, 0, 0);
    lv_obj_set_style_pad_all(shape, 0, 0);
    return shape;
}

static void make_artwork(lv_obj_t *parent)
{
    /* The containing art object is the only pointer target. Decorative shapes
     * remain non-clickable so LVGL's native GESTURE event reaches one owner. */
    view.artwork = lv_obj_create(parent);
    if(view.artwork == NULL) return;
    lv_obj_set_pos(view.artwork, ART_X, ART_Y);
    lv_obj_set_size(view.artwork, ART_SIZE, ART_SIZE);
    lv_obj_clear_flag(view.artwork, LV_OBJ_FLAG_SCROLLABLE |
                                    LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_add_flag(view.artwork, LV_OBJ_FLAG_CLICKABLE |
                                  LV_OBJ_FLAG_CLICK_FOCUSABLE |
                                  LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_style_radius(view.artwork, 18, 0);
    lv_obj_set_style_bg_color(view.artwork,
                              lv_color_hex(SORANE_COLOR_DARK_SURFACE_2), 0);
    lv_obj_set_style_bg_opa(view.artwork, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(view.artwork,
                                  lv_color_hex(SORANE_COLOR_DARK_RULE), 0);
    lv_obj_set_style_border_width(view.artwork, 1, 0);
    lv_obj_set_style_outline_color(view.artwork,
                                   lv_color_hex(SORANE_COLOR_DARK_ACCENT),
                                   LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(view.artwork, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_pad(view.artwork, 1, LV_STATE_FOCUSED);
    lv_obj_set_style_pad_all(view.artwork, 0, 0);
    lv_obj_set_style_clip_corner(view.artwork, true, 0);

    view.artwork_field = make_shape(view.artwork, 0, 0, ART_SIZE,
                                    ART_SIZE, 0, 0x315451);
    view.artwork_orbit = make_shape(view.artwork, 0, 0, 72, 72,
                                    LV_RADIUS_CIRCLE, 0x24413F);
    view.artwork_ring = lv_obj_create(view.artwork);
    if(view.artwork_ring != NULL) {
        lv_obj_clear_flag(view.artwork_ring,
                          LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE |
                          LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_obj_set_style_radius(view.artwork_ring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(view.artwork_ring, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(view.artwork_ring, 2, 0);
        lv_obj_set_style_pad_all(view.artwork_ring, 0, 0);
    }
    view.artwork_core = make_shape(view.artwork, 0, 0, 32, 32,
                                   LV_RADIUS_CIRCLE, SORANE_COLOR_ACCENT);
    view.artwork_center = make_shape(view.artwork, 0, 0, 10, 10,
                                     LV_RADIUS_CIRCLE, 0xF2E6CE);
    view.fallback_image = sorane_artwork_image_create(view.artwork, ART_SIZE,
                                                      ART_SIZE);
}

static void update_artwork(focus_view_t *v, uint32_t seed)
{
    static const uint32_t field_colors[] = {
        0x754D3D, 0x6C4B33, 0x51423E, 0x8A5A3B
    };
    static const uint32_t orbit_colors[] = {
        0x3E302C, 0x3D3027, 0x302B29, 0x493327
    };
    static const uint32_t core_colors[] = {
        SORANE_COLOR_DARK_ACCENT, 0xD99A55, 0xC8845C, 0xE8C47D
    };
    size_t palette = seed % (sizeof(field_colors) / sizeof(field_colors[0]));
    int field_width = 48 + (int)(seed % 13u);
    int orbit_size = 84 + (int)((seed >> 4) % 9u);
    int orbit_x = ART_SIZE - orbit_size - 16;
    int orbit_y = 18;
    int core_size = 34 + (int)((seed >> 12) % 9u);
    int core_x = orbit_x + (orbit_size - core_size) / 2;
    int core_y = orbit_y + (orbit_size - core_size) / 2;
    int center_size = 10;

    if(v->artwork_field != NULL) {
        lv_obj_set_pos(v->artwork_field, (ART_SIZE - field_width) / 2, 0);
        lv_obj_set_size(v->artwork_field, field_width, ART_SIZE);
        lv_obj_set_style_bg_color(v->artwork_field,
                                  lv_color_hex(field_colors[palette]), 0);
    }
    if(v->artwork_orbit != NULL) {
        lv_obj_set_pos(v->artwork_orbit, orbit_x, orbit_y);
        lv_obj_set_size(v->artwork_orbit, orbit_size, orbit_size);
        lv_obj_set_style_bg_color(v->artwork_orbit,
                                  lv_color_hex(orbit_colors[palette]), 0);
    }
    if(v->artwork_ring != NULL) {
        lv_obj_set_pos(v->artwork_ring, orbit_x, orbit_y);
        lv_obj_set_size(v->artwork_ring, orbit_size, orbit_size);
        lv_obj_set_style_border_color(v->artwork_ring,
                                      lv_color_hex(core_colors[palette]), 0);
    }
    if(v->artwork_core != NULL) {
        lv_obj_set_pos(v->artwork_core, core_x, core_y);
        lv_obj_set_size(v->artwork_core, core_size, core_size);
        lv_obj_set_style_bg_color(v->artwork_core,
                                  lv_color_hex(core_colors[palette]), 0);
    }
    if(v->artwork_center != NULL) {
        lv_obj_set_pos(v->artwork_center,
                       core_x + (core_size - center_size) / 2,
                       core_y + (core_size - center_size) / 2);
        lv_obj_set_size(v->artwork_center, center_size, center_size);
    }
}

static void set_lyric_text(lv_obj_t *label, const char *text,
                           uint32_t color, const lv_font_t *font)
{
    if(label == NULL) return;
    sorane_theme_set_label(label, text, font);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
}

static void set_lyrics_message(focus_view_t *v, const char *title,
                               const char *detail)
{
    set_lyric_text(v->lyrics_unavailable, title, SORANE_COLOR_DARK_TEXT,
                   &lv_font_montserrat_18);
    set_lyric_text(v->lyrics_detail, detail, SORANE_COLOR_DARK_MUTED,
                   &lv_font_montserrat_12);
    lv_obj_clear_flag(v->lyrics_unavailable, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(v->lyrics_detail, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(v->lyric_previous, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(v->lyric_active, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(v->lyric_next, LV_OBJ_FLAG_HIDDEN);
}

static void set_lyric_line(lv_obj_t *label, const char *text,
                           uint32_t color, const lv_font_t *font)
{
    if(text == NULL) {
        lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    set_lyric_text(label, text, color, font);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_HIDDEN);
}

static void show_lyric_lines(focus_view_t *v, const char *previous,
                             const char *active, const char *next)
{
    lv_obj_add_flag(v->lyrics_unavailable, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(v->lyrics_detail, LV_OBJ_FLAG_HIDDEN);
    set_lyric_line(v->lyric_previous, previous, SORANE_COLOR_DARK_MUTED,
                   &lv_font_montserrat_14);
    set_lyric_line(v->lyric_active, active, SORANE_COLOR_DARK_ACCENT,
                   &lv_font_montserrat_16);
    set_lyric_line(v->lyric_next, next, SORANE_COLOR_DARK_MUTED,
                   &lv_font_montserrat_14);
}

static const char *copy_lrc_line(char buffer[SORANE_DEMO_LRC_LINE_CAP],
                                 sorane_lrc_line line)
{
    if(line.text == NULL || line.length >= SORANE_DEMO_LRC_LINE_CAP) return NULL;
    memcpy(buffer, line.text, line.length);
    buffer[line.length] = '\0';
    return buffer;
}

static void clear_lrc(focus_view_t *v)
{
    sorane_lrc_free(v->lrc);
    v->lrc = NULL;
    v->lrc_status = SORANE_LRC_UNAVAILABLE;
    v->track_id[0] = '\0';
}

static void on_focus_delete(lv_event_t *event)
{
    focus_view_t *v = lv_event_get_user_data(event);
    if(lv_event_get_target(event) != v->page) return;
    clear_lrc(v);
    v->page = NULL;
}

static void update_lyrics(focus_view_t *v, const char *track_id,
                          uint32_t position_ms)
{
    if(strcmp(v->track_id, track_id) != 0) {
        clear_lrc(v);
        (void)snprintf(v->track_id, sizeof(v->track_id), "%s", track_id);
        v->lrc_status = sorane_demo_lrc_open(track_id, &v->lrc);
    }
    if(v->lrc_status == SORANE_LRC_VALID) {
        sorane_lrc_window lines = sorane_lrc_window_at(v->lrc, position_ms);
        char previous[SORANE_DEMO_LRC_LINE_CAP];
        char active[SORANE_DEMO_LRC_LINE_CAP];
        char next[SORANE_DEMO_LRC_LINE_CAP];
        show_lyric_lines(v, copy_lrc_line(previous, lines.previous),
                         lines.active.text == NULL ? "Waiting for lyrics"
                             : copy_lrc_line(active, lines.active),
                         copy_lrc_line(next, lines.next));
        return;
    }
    if(v->lrc_status == SORANE_LRC_INVALID) {
        set_lyrics_message(v, "Invalid lyrics", "Demo LRC could not be read.");
        return;
    }
    sorane_demo_lyrics_status_t status = sorane_demo_lyrics_status(track_id);
    if(v->lrc_status == SORANE_LRC_EMPTY || status == SORANE_DEMO_LYRICS_EMPTY) {
        set_lyrics_message(v, "No lyrics saved", "This demo has no lyric lines.");
        return;
    }
    bool available = status == SORANE_DEMO_LYRICS_AVAILABLE &&
                     sorane_demo_lyrics_count(track_id) != 0u;
    if(!available) {
        set_lyrics_message(v, "Lyrics unavailable", "No demo lyrics for this track.");
        return;
    }

    size_t count = sorane_demo_lyrics_count(track_id);
    size_t active = 0u;
    while(active + 1u < count) {
        const sorane_demo_lyric_line_t *next =
            sorane_demo_lyrics_line(track_id, active + 1u);
        if(next == NULL || next->start_ms > position_ms) break;
        ++active;
    }

    const sorane_demo_lyric_line_t *previous =
        active > 0u ? sorane_demo_lyrics_line(track_id, active - 1u) : NULL;
    const sorane_demo_lyric_line_t *current =
        sorane_demo_lyrics_line(track_id, active);
    const sorane_demo_lyric_line_t *next =
        active + 1u < count ? sorane_demo_lyrics_line(track_id, active + 1u)
                            : NULL;

    show_lyric_lines(v, previous ? previous->text : NULL,
                     current ? current->text : NULL, next ? next->text : NULL);
}

static void set_mode(focus_view_t *v, bool lyrics_visible, bool animate)
{
    if(v == NULL || v->lyrics_visible == lyrics_visible) return;
    v->lyrics_visible = lyrics_visible;
    lv_obj_set_y(v->track_title, lyrics_visible ? 100 : 208);
    lv_obj_set_y(v->artist, lyrics_visible ? 125 : 235);

    if(lyrics_visible) {
        lv_obj_add_flag(v->artwork, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(v->hint, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(v->lyrics_surface, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(v->lyrics_heading, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(v->lyric_previous, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(v->lyric_active, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(v->lyric_next, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(v->lyrics_unavailable, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(v->lyrics_detail, LV_OBJ_FLAG_HIDDEN);
    }
    else {
        lv_obj_add_flag(v->lyrics_heading, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(v->lyric_previous, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(v->lyric_active, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(v->lyric_next, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(v->lyrics_unavailable, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(v->lyrics_detail, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(v->lyrics_surface, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(v->artwork, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(v->hint, LV_OBJ_FLAG_HIDDEN);
    }

    lv_group_t *group = lv_group_get_default();
    lv_obj_t *focus_target = lyrics_visible ? v->lyrics_surface : v->artwork;
    if(group != NULL && focus_target != NULL)
        lv_group_focus_obj(focus_target);

    if(animate) {
        uint32_t transition_ms = LYRICS_TRANSITION_MS;
#if defined(SORANE_REDUCED_MOTION)
        transition_ms = 90;
#endif
        if(lyrics_visible) {
            lv_obj_fade_in(v->lyrics_heading, transition_ms, 0);
            lv_obj_fade_in(v->lyric_previous, transition_ms, 0);
            lv_obj_fade_in(v->lyric_active, transition_ms, 0);
            lv_obj_fade_in(v->lyric_next, transition_ms, 0);
            lv_obj_fade_in(v->lyrics_unavailable, transition_ms, 0);
            lv_obj_fade_in(v->lyrics_detail, transition_ms, 0);
        }
        else {
            lv_obj_fade_in(v->artwork, transition_ms, 0);
        }
    }
}

static void update(focus_view_t *v)
{
    sorane_player_snapshot_t snapshot;
    if(v->context.player == NULL ||
       !sorane_player_snapshot(v->context.player, &snapshot)) {
        if(v->fallback_image != NULL)
            lv_obj_add_flag(v->fallback_image, LV_OBJ_FLAG_HIDDEN);
        sorane_theme_set_label(v->track_title, "No track selected",
                               &lv_font_montserrat_18);
        sorane_theme_set_label(v->artist, "Demo player unavailable",
                               &lv_font_montserrat_14);
        clear_lrc(v);
        lv_bar_set_range(v->progress, 0, 1);
        lv_bar_set_value(v->progress, 0, LV_ANIM_OFF);
        set_lyric_text(v->lyrics_unavailable, "Player state unavailable",
                       SORANE_COLOR_DARK_TEXT, &lv_font_montserrat_16);
        set_lyric_text(v->lyrics_detail, "Lyrics cannot be synchronized.",
                       SORANE_COLOR_DARK_MUTED, &lv_font_montserrat_12);
        lv_obj_add_flag(v->lyric_previous, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(v->lyric_active, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(v->lyric_next, LV_OBJ_FLAG_HIDDEN);
        if(v->lyrics_visible) {
            lv_obj_clear_flag(v->lyrics_unavailable, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(v->lyrics_detail, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }

    sorane_theme_set_label(v->track_title, snapshot.current_title,
                           &lv_font_montserrat_18);
    sorane_theme_set_label(v->artist,
                           snapshot.current_artist[0]
                               ? snapshot.current_artist
                               : "Unknown artist",
                           &lv_font_montserrat_14);
    if(!sorane_artwork_image_update(v->fallback_image, snapshot.current_track_id))
        update_artwork(v, snapshot.current_artwork_seed);
    lv_bar_set_range(v->progress, 0,
                     snapshot.duration_ms > 0
                         ? (int32_t)snapshot.duration_ms
                         : 1);
    lv_bar_set_value(v->progress, (int32_t)snapshot.position_ms, LV_ANIM_OFF);

    char time_text[32];
    uint32_t elapsed_seconds = snapshot.position_ms / 1000u;
    uint32_t duration_seconds = snapshot.duration_ms / 1000u;
    (void)snprintf(time_text, sizeof(time_text), "%u:%02u  /  %u:%02u",
                   (unsigned)(elapsed_seconds / 60u),
                   (unsigned)(elapsed_seconds % 60u),
                   (unsigned)(duration_seconds / 60u),
                   (unsigned)(duration_seconds % 60u));
    set_lyric_text(v->time, time_text, SORANE_COLOR_DARK_MUTED,
                   &lv_font_montserrat_12);

    if(v->lyrics_visible)
        update_lyrics(v, snapshot.current_track_id, snapshot.position_ms);
    else
        clear_lrc(v);
}

static void artwork_event(lv_event_t *event)
{
    focus_view_t *v = lv_event_get_user_data(event);
    if(v == NULL) return;

    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_KEY) {
        uint32_t key = lv_event_get_key(event);
        if(key != LV_KEY_UP && key != LV_KEY_DOWN) return;
        v->swipe_pending = false;
        set_mode(v, key == LV_KEY_UP, true);
        update(v);
        return;
    }

    lv_indev_t *indev = lv_indev_active();
    if(indev == NULL || lv_indev_get_type(indev) != LV_INDEV_TYPE_POINTER) return;
    if(code == LV_EVENT_PRESSED) {
        lv_indev_get_point(indev, &v->swipe_start);
        v->swipe_pending = true;
        return;
    }
    bool commit = code == LV_EVENT_RELEASED && v->swipe_pending;
    v->swipe_pending = false;
    if(!commit) return;

    /* Compare the endpoints so a slow or briefly interrupted drag still
     * works. The press target is inset from the separate right-edge lane. */
    lv_point_t end;
    lv_indev_get_point(indev, &end);
    int dx = end.x - v->swipe_start.x;
    int dy = end.y - v->swipe_start.y;
    if(abs(dy) < LYRICS_SWIPE_DISTANCE || abs(dy) <= abs(dx)) return;
    set_mode(v, dy < 0, true);
    update(v);
}

static void bind_lyrics_navigation(lv_obj_t *target)
{
    lv_obj_add_event_cb(target, artwork_event, LV_EVENT_PRESSED, &view);
    lv_obj_add_event_cb(target, artwork_event, LV_EVENT_RELEASED, &view);
    lv_obj_add_event_cb(target, artwork_event, LV_EVENT_PRESS_LOST, &view);
    lv_obj_add_event_cb(target, artwork_event, LV_EVENT_KEY, &view);
    lv_group_t *group = lv_group_get_default();
    if(group != NULL) lv_group_add_obj(group, target);
}

void sorane_artwork_focus_create(lv_obj_t *page,
                                 const sorane_ui_context_t *context)
{
    if(page == NULL) return;
    clear_lrc(&view);
    memset(&view, 0, sizeof(view));
    view.page = page;
    lv_obj_add_event_cb(page, on_focus_delete, LV_EVENT_DELETE, &view);
    if(context != NULL) view.context = *context;

    /* Focus is the intentionally dark, immersive route in the approved kit. */
    sorane_theme_apply_page_variant(page, SORANE_THEME_DARK);
    make_artwork(page);
    if(view.artwork != NULL) bind_lyrics_navigation(view.artwork);

    view.track_title = sorane_theme_label(
        page, "", 72, 208, 216, 24, &lv_font_montserrat_18,
        SORANE_COLOR_DARK_TEXT, LV_TEXT_ALIGN_CENTER);
    lv_label_set_long_mode(view.track_title, LV_LABEL_LONG_DOT);
    view.artist = sorane_theme_label(
        page, "", 80, 235, 200, 18, &lv_font_montserrat_14,
        SORANE_COLOR_DARK_MUTED, LV_TEXT_ALIGN_CENTER);
    lv_label_set_long_mode(view.artist, LV_LABEL_LONG_DOT);
    view.hint = sorane_theme_label(
        page, "Swipe up on artwork for lyrics", 72, 261, 216, 18,
        &lv_font_montserrat_12, SORANE_COLOR_DARK_MUTED,
        LV_TEXT_ALIGN_CENTER);
    lv_label_set_long_mode(view.hint, LV_LABEL_LONG_DOT);

    view.lyrics_heading = sorane_theme_label(
        page, "LYRICS", 96, 76, 168, 18, &lv_font_montserrat_14,
        SORANE_COLOR_DARK_ACCENT, LV_TEXT_ALIGN_CENTER);
    view.lyric_previous = sorane_theme_label(
        page, "", 72, 151, 216, 28, &lv_font_montserrat_14,
        SORANE_COLOR_DARK_MUTED, LV_TEXT_ALIGN_CENTER);
    view.lyric_active = sorane_theme_label(
        page, "", 60, 186, 240, 30, &lv_font_montserrat_16,
        SORANE_COLOR_DARK_ACCENT, LV_TEXT_ALIGN_CENTER);
    view.lyric_next = sorane_theme_label(
        page, "", 72, 223, 216, 28, &lv_font_montserrat_14,
        SORANE_COLOR_DARK_MUTED, LV_TEXT_ALIGN_CENTER);
    view.lyrics_unavailable = sorane_theme_label(
        page, "", 72, 188, 216, 26, &lv_font_montserrat_18,
        SORANE_COLOR_DARK_TEXT, LV_TEXT_ALIGN_CENTER);
    view.lyrics_detail = sorane_theme_label(
        page, "", 72, 221, 216, 30, &lv_font_montserrat_12,
        SORANE_COLOR_DARK_MUTED, LV_TEXT_ALIGN_CENTER);

    view.progress = lv_bar_create(page);
    lv_obj_set_pos(view.progress, 112, 286);
    lv_obj_set_size(view.progress, 136, 4);
    lv_obj_clear_flag(view.progress, LV_OBJ_FLAG_CLICKABLE |
                                      LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(view.progress,
                              lv_color_hex(SORANE_COLOR_DARK_RULE),
                              LV_PART_MAIN);
    lv_obj_set_style_bg_opa(view.progress, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(view.progress,
                              lv_color_hex(SORANE_COLOR_DARK_ACCENT),
                              LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(view.progress, LV_OPA_COVER,
                            LV_PART_INDICATOR);
    view.time = sorane_theme_label(
        page, "0:00  /  0:00", 112, 298, 136, 16,
        &lv_font_montserrat_12, SORANE_COLOR_DARK_MUTED,
        LV_TEXT_ALIGN_CENTER);

    /* Once Lyrics is visible, it owns a center gesture region. Its full
     * rectangle stays inside r=156 and leaves the right-edge return lane free. */
    view.lyrics_surface = lv_obj_create(page);
    if(view.lyrics_surface != NULL) {
        lv_obj_set_pos(view.lyrics_surface, 74, 78);
        lv_obj_set_size(view.lyrics_surface, 212, 180);
        lv_obj_clear_flag(view.lyrics_surface, LV_OBJ_FLAG_SCROLLABLE |
                                               LV_OBJ_FLAG_SCROLL_CHAIN);
        lv_obj_add_flag(view.lyrics_surface, LV_OBJ_FLAG_CLICKABLE |
                                            LV_OBJ_FLAG_CLICK_FOCUSABLE |
                                            LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_set_style_bg_opa(view.lyrics_surface, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(view.lyrics_surface, 0, 0);
        lv_obj_set_style_pad_all(view.lyrics_surface, 0, 0);
        lv_obj_set_style_outline_color(view.lyrics_surface,
                                       lv_color_hex(SORANE_COLOR_DARK_ACCENT),
                                       LV_STATE_FOCUSED);
        lv_obj_set_style_outline_width(view.lyrics_surface, 2,
                                       LV_STATE_FOCUSED);
        lv_obj_set_style_outline_pad(view.lyrics_surface, 1,
                                     LV_STATE_FOCUSED);
        bind_lyrics_navigation(view.lyrics_surface);
        lv_obj_add_flag(view.lyrics_surface, LV_OBJ_FLAG_HIDDEN);
    }

    lv_obj_add_flag(view.lyrics_heading, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(view.lyric_previous, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(view.lyric_active, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(view.lyric_next, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(view.lyrics_unavailable, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(view.lyrics_detail, LV_OBJ_FLAG_HIDDEN);
    update(&view);
}

void sorane_artwork_focus_refresh(lv_obj_t *page,
                                  const sorane_ui_context_t *context)
{
    (void)context;
    if(page == view.page) update(&view);
}
