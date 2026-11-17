#include "screens.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "demo_lyrics.h"
#include "theme.h"

typedef struct {
    sorane_ui_context_t context;
    lv_obj_t *page, *artwork, *title, *artist, *progress, *lyrics, *hint;
    lv_point_t press;
    bool tracking_gesture;
    bool lyrics_visible;
    char track_id[SORANE_PLAYER_TRACK_ID_CAP];
} focus_view_t;

static focus_view_t view;

static void update(focus_view_t *v)
{
    sorane_player_snapshot_t s;
    if(v->context.player == NULL || !sorane_player_snapshot(v->context.player, &s)) {
        sorane_theme_set_label(v->title, "No track selected", &lv_font_montserrat_20);
        sorane_theme_set_label(v->artist, "Demo player unavailable", &lv_font_montserrat_16);
        v->track_id[0] = '\0';
        lv_bar_set_range(v->progress, 0, 1);
        lv_bar_set_value(v->progress, 0, LV_ANIM_OFF);
        sorane_theme_set_label(v->lyrics, "Player state unavailable", &lv_font_montserrat_16);
        lv_obj_set_style_opa(v->lyrics, v->lyrics_visible ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        if(v->lyrics_visible) {
            lv_obj_clear_flag(v->lyrics, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(v->hint, LV_OBJ_FLAG_HIDDEN);
        }
        else {
            lv_obj_add_flag(v->lyrics, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(v->hint, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }
    sorane_theme_set_label(v->title, s.current_title, &lv_font_montserrat_20);
    char metadata[SORANE_PLAYER_ARTIST_CAP + 16];
    (void)snprintf(metadata, sizeof(metadata), "%s  /  ARTWORK FOCUS",
                   s.current_artist[0] ? s.current_artist : "Unknown artist");
    sorane_theme_set_label(v->artist, metadata, &lv_font_montserrat_14);
    lv_bar_set_range(v->progress, 0, s.duration_ms > 0 ? (int32_t)s.duration_ms : 1);
    lv_bar_set_value(v->progress, (int32_t)s.position_ms, LV_ANIM_OFF);
    if(strcmp(v->track_id, s.current_track_id) != 0) {
        (void)snprintf(v->track_id, sizeof(v->track_id), "%s", s.current_track_id);
    }
    if(v->lyrics_visible) {
        sorane_demo_lyrics_status_t status = sorane_demo_lyrics_status(s.current_track_id);
        if(status == SORANE_DEMO_LYRICS_ABSENT) sorane_theme_set_label(v->lyrics, "No demo lyrics", &lv_font_montserrat_16);
        else if(status == SORANE_DEMO_LYRICS_EMPTY) sorane_theme_set_label(v->lyrics, "Lyrics are empty", &lv_font_montserrat_16);
        else {
            size_t i = 0, n = sorane_demo_lyrics_count(s.current_track_id);
            while(i + 1 < n && sorane_demo_lyrics_line(s.current_track_id, i + 1)->start_ms <= s.position_ms) ++i;
            const sorane_demo_lyric_line_t *line = sorane_demo_lyrics_line(s.current_track_id, i);
            sorane_theme_set_label(v->lyrics, line ? line->text : "Lyrics unavailable", &lv_font_montserrat_16);
        }
    }
    lv_obj_set_style_opa(v->lyrics, v->lyrics_visible ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    if(v->lyrics_visible) {
        lv_obj_clear_flag(v->lyrics, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(v->hint, LV_OBJ_FLAG_HIDDEN);
    }
    else {
        lv_obj_add_flag(v->lyrics, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(v->hint, LV_OBJ_FLAG_HIDDEN);
    }
}

static void input_event(lv_event_t *e)
{
    focus_view_t *v = lv_event_get_user_data(e);
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_active();
    if(v == NULL) return;
    if(code == LV_EVENT_PRESS_LOST) {
        v->tracking_gesture = false;
        return;
    }
    if(code == LV_EVENT_PRESSED) {
        v->tracking_gesture = indev != NULL;
        if(v->tracking_gesture) lv_indev_get_point(indev, &v->press);
    }
    else if(code == LV_EVENT_RELEASED && v->tracking_gesture && indev != NULL) {
        lv_point_t p; lv_indev_get_point(indev, &p);
        v->tracking_gesture = false;
        int dx = p.x - v->press.x;
        int dy = p.y - v->press.y;
        if(abs(dy) > 24 && abs(dy) > abs(dx)) {
            if(dy < 0) v->lyrics_visible = true;
            else v->lyrics_visible = false;
            update(v);
        }
    }
}

static void back_event(lv_event_t *e)
{
    focus_view_t *v = lv_event_get_user_data(e);
    if(v && v->context.navigate) v->context.navigate(v->context.user_data, SORANE_DEST_NOW_PLAYING);
}

void sorane_artwork_focus_create(lv_obj_t *page, const sorane_ui_context_t *context)
{
    if(page == NULL) return;
    memset(&view, 0, sizeof(view)); view.page = page;
    if(context) view.context = *context;
    view.artwork = lv_obj_create(page);
    lv_obj_set_size(view.artwork, 148, 148); lv_obj_set_pos(view.artwork, 106, 84);
    /* Artwork drags control lyrics; never let the default scrollable flag
     * capture the pointer gesture before RELEASED reaches input_event(). */
    lv_obj_clear_flag(view.artwork, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(view.artwork, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(view.artwork, input_event, LV_EVENT_PRESSED, &view);
    lv_obj_add_event_cb(view.artwork, input_event, LV_EVENT_RELEASED, &view);
    lv_obj_add_event_cb(view.artwork, input_event, LV_EVENT_PRESS_LOST, &view);
    lv_obj_set_style_radius(view.artwork, 28, 0); lv_obj_set_style_bg_color(view.artwork, lv_color_hex(SORANE_COLOR_SURFACE_2), 0);
    lv_obj_set_style_bg_opa(view.artwork, LV_OPA_COVER, 0); lv_obj_set_style_border_color(view.artwork, lv_color_hex(SORANE_COLOR_ACCENT), 0);
    lv_obj_set_style_border_width(view.artwork, 1, 0);
    lv_obj_t *disc = lv_obj_create(view.artwork); lv_obj_set_size(disc, 96, 96); lv_obj_center(disc);
    lv_obj_clear_flag(disc, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(disc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(disc, input_event, LV_EVENT_PRESSED, &view);
    lv_obj_add_event_cb(disc, input_event, LV_EVENT_RELEASED, &view);
    lv_obj_add_event_cb(disc, input_event, LV_EVENT_PRESS_LOST, &view);
    lv_obj_set_style_radius(disc, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_bg_color(disc, lv_color_hex(SORANE_COLOR_ACCENT_DK),0);
    lv_obj_set_style_bg_opa(disc, LV_OPA_COVER,0); lv_obj_set_style_border_width(disc,0,0);
    (void)sorane_theme_icon_button(page, SORANE_ICON_BACK, 156, 32, 48, 48, false, back_event, &view);
    view.title=sorane_theme_label(page,"",56,236,248,26,&lv_font_montserrat_20,SORANE_COLOR_TEXT,LV_TEXT_ALIGN_CENTER);
    view.artist=sorane_theme_label(page,"",72,262,216,20,&lv_font_montserrat_14,SORANE_COLOR_MUTED,LV_TEXT_ALIGN_CENTER);
    view.progress=lv_bar_create(page); lv_obj_set_size(view.progress,200,6); lv_obj_set_pos(view.progress,80,286);
    view.lyrics=sorane_theme_label(page,"",112,296,136,24,&lv_font_montserrat_16,SORANE_COLOR_TEXT,LV_TEXT_ALIGN_CENTER);
    view.hint=sorane_theme_label(page,"Swipe up for lyrics",112,296,136,24,&lv_font_montserrat_14,SORANE_COLOR_MUTED,LV_TEXT_ALIGN_CENTER);
    update(&view);
}

void sorane_artwork_focus_refresh(lv_obj_t *page, const sorane_ui_context_t *context)
{
    (void)context;
    if(page == view.page) update(&view);
}
