#include "device_input_parser.h"

#include <limits.h>
#include <string.h>

static bool in_range(int32_t value, int32_t low, int32_t high)
{
    return value >= low && value <= high;
}

bool sorane_device_transform_point(int32_t x, int32_t y,
                                   int32_t width, int32_t height,
                                   bool rotate_180,
                                   int16_t *out_x, int16_t *out_y)
{
    if(out_x == NULL || out_y == NULL || width <= 0 || height <= 0 ||
       width > (int32_t)INT16_MAX + 1 || height > (int32_t)INT16_MAX + 1 ||
       !in_range(x, 0, width - 1) || !in_range(y, 0, height - 1)) {
        return false;
    }

    *out_x = (int16_t)(rotate_180 ? width - 1 - x : x);
    *out_y = (int16_t)(rotate_180 ? height - 1 - y : y);
    return true;
}

bool sorane_device_input_parser_init(
    sorane_device_input_parser_t *parser,
    sorane_device_axis_range_t axes,
    const sorane_device_key_map_t *keys,
    size_t key_count)
{
    if(parser == NULL || axes.x_max <= axes.x_min || axes.y_max <= axes.y_min ||
       key_count > sizeof(parser->keys) / sizeof(parser->keys[0]) ||
       (key_count != 0 && keys == NULL)) {
        return false;
    }

    memset(parser, 0, sizeof(*parser));
    parser->axes = axes;
    parser->current_slot = 0;
    parser->key_count = key_count;
    if(key_count != 0) memcpy(parser->keys, keys, key_count * sizeof(*keys));
    for(size_t i = 0; i < SORANE_DEVICE_MAX_SLOTS; ++i) {
        parser->slots[i].tracking_id = -1;
    }
    return true;
}

static void release_after_drop(sorane_device_input_parser_t *parser)
{
    parser->touch_pressed = false;
    parser->btn_touch = false;
    parser->key_pressed = false;
    parser->key = 0;
    parser->has_committed_position = false;
    for(size_t i = 0; i < SORANE_DEVICE_MAX_SLOTS; ++i) {
        parser->slots[i].active = false;
        parser->slots[i].tracking_id = -1;
        parser->slots[i].has_x = false;
        parser->slots[i].has_y = false;
    }
}

static void commit_frame(sorane_device_input_parser_t *parser)
{
    if(parser->ignore_until_report) {
        parser->ignore_until_report = false;
        release_after_drop(parser);
        return;
    }

    const sorane_device_touch_slot_t *slot = &parser->slots[0];
    parser->touch_pressed = slot->active && slot->has_x && slot->has_y;
    if(parser->touch_pressed) {
        parser->raw_x = slot->x;
        parser->raw_y = slot->y;
        parser->has_committed_position = true;
    }
    else if(!parser->btn_touch) {
        parser->has_committed_position = false;
    }
}

void sorane_device_input_parser_feed(sorane_device_input_parser_t *parser,
                                     uint16_t type,
                                     uint16_t code,
                                     int32_t value)
{
    if(parser == NULL) return;

    if(type == SORANE_EV_SYN) {
        if(code == SORANE_SYN_DROPPED) {
            parser->dropped = true;
            parser->ignore_until_report = true;
            release_after_drop(parser);
        }
        else if(code == SORANE_SYN_REPORT) {
            commit_frame(parser);
        }
        return;
    }

    if(parser->ignore_until_report) return;

    if(type == SORANE_EV_ABS) {
        if(code == SORANE_ABS_MT_SLOT) {
            if(value < 0 || value >= SORANE_DEVICE_MAX_SLOTS) {
                parser->current_slot = -1;
                return;
            }
            parser->current_slot = value;
            return;
        }
        if(parser->current_slot < 0 ||
           parser->current_slot >= SORANE_DEVICE_MAX_SLOTS) return;

        sorane_device_touch_slot_t *slot = &parser->slots[parser->current_slot];
        if(code == SORANE_ABS_MT_TRACKING_ID) {
            slot->has_x = false;
            slot->has_y = false;
            if(parser->current_slot == 0) {
                parser->has_committed_position = false;
            }
            if(value < 0) {
                slot->active = false;
                slot->tracking_id = -1;
            }
            else {
                slot->active = true;
                slot->tracking_id = value;
            }
        }
        else if(code == SORANE_ABS_MT_POSITION_X) {
            slot->x = value;
            slot->has_x = true;
        }
        else if(code == SORANE_ABS_MT_POSITION_Y) {
            slot->y = value;
            slot->has_y = true;
        }
        return;
    }

    if(type != SORANE_EV_KEY) return;
    if(code == SORANE_BTN_TOUCH) {
        parser->btn_touch = value != 0;
        if(value == 0 && !parser->slots[0].active) {
            parser->touch_pressed = false;
            parser->has_committed_position = false;
        }
        return;
    }

    for(size_t i = 0; i < parser->key_count; ++i) {
        if(parser->keys[i].code != code) continue;
        if(value == 0) {
            if(parser->key == parser->keys[i].lv_key) parser->key_pressed = false;
        }
        else {
            parser->key = parser->keys[i].lv_key;
            parser->key_pressed = parser->key != 0;
        }
        return;
    }
}

static int16_t scale_axis(int32_t value, int32_t low, int32_t high)
{
    if(value <= low) return 0;
    if(value >= high) return 359;
    const int64_t numerator = ((int64_t)value - low) * 359;
    return (int16_t)(numerator / ((int64_t)high - low));
}

void sorane_device_input_parser_get_state(
    const sorane_device_input_parser_t *parser,
    sorane_device_input_state_t *state)
{
    if(state == NULL) return;
    memset(state, 0, sizeof(*state));
    if(parser == NULL) return;

    state->key = parser->key;
    state->key_pressed = parser->key_pressed;
    state->pressed = parser->touch_pressed || parser->btn_touch;
    if(parser->has_committed_position) {
        state->x = scale_axis(parser->raw_x, parser->axes.x_min,
                              parser->axes.x_max);
        state->y = scale_axis(parser->raw_y, parser->axes.y_min,
                              parser->axes.y_max);
    }
}
