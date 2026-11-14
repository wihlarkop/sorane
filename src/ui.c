#include "ui.h"

#include <stdint.h>
#include <stdio.h>

#include "lvgl.h"

typedef struct {
    const char *title;
    const char *artist;
    const char *album;
} mock_track;

static const mock_track tracks[] = {
    {"Midnight Skyline", "Sorane Sessions", "Demo Collection"},
    {"Northern Lights", "Sorane Sessions", "Demo Collection"},
    {"Cloudline", "Sorane Sessions", "Demo Collection"}
};

enum {
    ACTION_PREVIOUS = 1,
    ACTION_PLAY,
    ACTION_NEXT,
    ACTION_LIBRARY,
    ACTION_NOW_PLAYING,
    ACTION_VOLUME_DOWN,
    ACTION_VOLUME_UP,
    ACTION_SELECT_FIRST = 100
};

static lv_obj_t *canvas;
static unsigned track_index;
static int playing;
static int volume_level = 65;
static int library_page;

/* Mock only: there is no network, file I/O, stock IPC, or audio output. */
static void render(void *unused);
static void request_render(void)
{
    lv_async_call(render, NULL);
}

static lv_obj_t *make_label(lv_obj_t *parent, const char *str,
                            int y, int w, const lv_font_t *font, uint32_t rgb)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, str);
    lv_obj_set_width(label, w);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(rgb), 0);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, y);
    return label;
}

static void on_action(lv_event_t *event)
{
    intptr_t action = (intptr_t)lv_event_get_user_data(event);
    switch(action) {
        case ACTION_PREVIOUS:
            track_index = (track_index + 2u) % 3u;
            break;
        case ACTION_PLAY:
            playing = !playing;
            break;
        case ACTION_NEXT:
            track_index = (track_index + 1u) % 3u;
            break;
        case ACTION_LIBRARY:
            library_page = 1;
            break;
        case ACTION_NOW_PLAYING:
            library_page = 0;
            break;
        case ACTION_VOLUME_DOWN:
            if(volume_level > 0) volume_level -= 5;
            break;
        case ACTION_VOLUME_UP:
            if(volume_level < 100) volume_level += 5;
            break;
        default:
            if(action >= ACTION_SELECT_FIRST && action < ACTION_SELECT_FIRST + 3) {
                track_index = (unsigned)(action - ACTION_SELECT_FIRST);
                library_page = 0;
            }
            break;
    }
    /* Rebuild after the event returns; never delete the button in its own callback. */
    request_render();
}

static lv_obj_t *make_button(lv_obj_t *parent, const char *str,
                             int x, int y, int w, int h, intptr_t action)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_size(button, w, h);
    lv_obj_align(button, LV_ALIGN_TOP_LEFT, x, y);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x25313D), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(button, 0, 0);
    lv_obj_add_event_cb(button, on_action, LV_EVENT_CLICKED, (void *)action);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, str);
    lv_obj_set_style_text_color(label, lv_color_hex(0xEFF5FC), 0);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_16, 0);
    lv_obj_center(label);
    return button;
}

static void render_now_playing(void)
{
    const mock_track *track = &tracks[track_index];
    make_label(canvas, "S O R A N E", 25, 165, &lv_font_montserrat_14, 0x8FCEFA);

    lv_obj_t *disc = lv_obj_create(canvas);
    lv_obj_set_size(disc, 126, 126);
    lv_obj_align(disc, LV_ALIGN_TOP_MID, 0, 62);
    lv_obj_set_style_radius(disc, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(disc, lv_color_hex(0x243C59), 0);
    lv_obj_set_style_bg_opa(disc, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(disc, lv_color_hex(0x6EABDC), 0);
    lv_obj_set_style_border_width(disc, 3, 0);
    lv_obj_set_style_pad_all(disc, 0, 0);

    lv_obj_t *glyph = lv_label_create(disc);
    lv_label_set_text(glyph, "S");
    lv_obj_set_style_text_font(glyph, &lv_font_montserrat_32, 0);
    lv_obj_set_style_text_color(glyph, lv_color_hex(0xD6F1FF), 0);
    lv_obj_center(glyph);

    make_label(canvas, track->title, 196, 240, &lv_font_montserrat_20, 0xF7F8FB);
    make_label(canvas, track->artist, 226, 205, &lv_font_montserrat_14, 0x99AFC8);

    make_button(canvas, "<<", 79, 258, 54, 46, ACTION_PREVIOUS);
    make_button(canvas, playing ? "||" : ">", 153, 258, 54, 46, ACTION_PLAY);
    make_button(canvas, ">>", 227, 258, 54, 46, ACTION_NEXT);
    /* Keep the secondary action well inside the lower 360x360 circle. */
    make_button(canvas, "LIBRARY", 128, 316, 104, 28, ACTION_LIBRARY);
}

static void render_library(void)
{
    make_label(canvas, "LIBRARY", 30, 190, &lv_font_montserrat_24, 0xF7F8FB);
    for(int i = 0; i < 3; ++i) {
        make_button(canvas, tracks[i].title, 75, 83 + i * 55, 210, 43,
                    ACTION_SELECT_FIRST + i);
    }
    char volume[40];
    snprintf(volume, sizeof(volume), "DEMO VOLUME %d", volume_level);
    make_label(canvas, volume, 254, 195, &lv_font_montserrat_14, 0x99AFC8);
    make_button(canvas, "-", 113, 278, 40, 36, ACTION_VOLUME_DOWN);
    make_button(canvas, "+", 207, 278, 40, 36, ACTION_VOLUME_UP);
    make_button(canvas, "BACK", 143, 322, 74, 26, ACTION_NOW_PLAYING);
}

static void render(void *unused)
{
    (void)unused;
    lv_obj_clean(canvas);
    if(library_page) render_library();
    else render_now_playing();
}

void sorane_ui_init(void)
{
    /* Avoid bright rectangular corners outside the circular mock display. */
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(0x111927), 0);
    lv_obj_set_style_bg_opa(lv_screen_active(), LV_OPA_COVER, 0);
    canvas = lv_obj_create(lv_screen_active());
    lv_obj_set_size(canvas, 360, 360);
    lv_obj_align(canvas, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_scrollbar_mode(canvas, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(canvas, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(canvas, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(canvas, lv_color_hex(0x0A101B), 0);
    lv_obj_set_style_bg_opa(canvas, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(canvas, 0, 0);
    lv_obj_set_style_pad_all(canvas, 0, 0);
    render(NULL);
}
