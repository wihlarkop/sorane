/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 diskOS contributors */
#include "lvgl.h"
#include <assert.h>
#include <stdio.h>

static lv_display_t *display;
static lv_indev_t *pointer;
static lv_point_t point;
static lv_indev_state_t state = LV_INDEV_STATE_RELEASED;
static unsigned bubbled_clicks;

static void flush(lv_display_t *d, const lv_area_t *area, uint8_t *pixels)
{
    (void)area; (void)pixels;
    lv_display_flush_ready(d);
}

static void read_pointer(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->point = point;
    data->state = state;
}

static void parent_event(lv_event_t *event)
{
    if(lv_event_get_code(event) == LV_EVENT_CLICKED) bubbled_clicks++;
}

static void frame(int x, int y, lv_indev_state_t next)
{
    point.x = x; point.y = y; state = next;
    lv_tick_inc(40);
    (void)lv_timer_handler();
}

static int drag(int x, int from_y, int to_y)
{
    frame(x, from_y, LV_INDEV_STATE_PRESSED);
    int step = to_y > from_y ? 8 : -8;
    for(int y = from_y + step; step > 0 ? y <= to_y : y >= to_y; y += step)
        frame(x, y, LV_INDEV_STATE_PRESSED);
    frame(x, to_y, LV_INDEV_STATE_RELEASED);
    for(int i = 0; i < 4; i++) frame(x, to_y, LV_INDEV_STATE_RELEASED);
    return 1;
}

int main(void)
{
    static uint8_t draw_a[360 * 24 * 4];
    lv_init();
    display = lv_display_create(360, 360);
    lv_display_set_flush_cb(display, flush);
    lv_display_set_buffers(display, draw_a, NULL, sizeof draw_a, LV_DISPLAY_RENDER_MODE_PARTIAL);

    lv_obj_t *parent = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(parent);
    lv_obj_set_size(parent, 360, 360);
    lv_obj_add_flag(parent, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(parent, parent_event, LV_EVENT_CLICKED, NULL);

    /* Mirror the Lyrics Focus viewport flags and non-clickable wrapped children. */
    lv_obj_t *viewport = lv_obj_create(parent);
    lv_obj_remove_style_all(viewport);
    lv_obj_set_pos(viewport, 60, 80);
    lv_obj_set_size(viewport, 240, 190);
    lv_obj_add_flag(viewport, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_scroll_dir(viewport, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(viewport, LV_SCROLLBAR_MODE_OFF);

    for(int i = 0; i < 12; i++) {
        lv_obj_t *line = lv_label_create(viewport);
        lv_obj_clear_flag(line, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_width(line, 240);
        lv_label_set_long_mode(line, LV_LABEL_LONG_WRAP);
        lv_label_set_text(line, "A long lyric line that wraps inside the circular safe area and occupies enough height to scroll.");
        lv_obj_set_pos(line, 0, i * 82);
    }
    lv_obj_update_layout(viewport);
    assert(lv_obj_get_scroll_bottom(viewport) > 100);

    pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(pointer, read_pointer);

    /* A tap on the lyric viewport bubbles to the artwork tap handler. */
    frame(180, 150, LV_INDEV_STATE_PRESSED);
    frame(180, 150, LV_INDEV_STATE_RELEASED);
    for(int i = 0; i < 3; i++) frame(180, 150, LV_INDEV_STATE_RELEASED);
    assert(bubbled_clicks == 1);

    int before = lv_obj_get_scroll_y(viewport);
    drag(180, 235, 105); /* finger up: later lyric rows move into view */
    int after_up = lv_obj_get_scroll_y(viewport);
    assert(after_up > before);

    drag(180, 105, 235); /* finger down: return toward the start */
    int after_down = lv_obj_get_scroll_y(viewport);
    assert(after_down < after_up);

    printf("PASS LVGL pointer drag scroll offset: %d -> %d -> %d; tap bubbled=%u\n",
           before, after_up, after_down, bubbled_clicks);
    puts("HARNESS COMPLETE");
    return 0;
}
