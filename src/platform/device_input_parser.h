#ifndef SORANE_DEVICE_INPUT_PARSER_H
#define SORANE_DEVICE_INPUT_PARSER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Linux input_event type/code values used by the bounded, transport-free parser. */
enum {
    SORANE_EV_SYN = 0,
    SORANE_EV_KEY = 1,
    SORANE_EV_ABS = 3,
    SORANE_SYN_REPORT = 0,
    SORANE_SYN_DROPPED = 3,
    SORANE_ABS_MT_SLOT = 0x2f,
    SORANE_ABS_MT_POSITION_X = 0x35,
    SORANE_ABS_MT_POSITION_Y = 0x36,
    SORANE_ABS_MT_TRACKING_ID = 0x39,
    SORANE_BTN_TOUCH = 0x14a,
    SORANE_DEVICE_MAX_SLOTS = 10
};

typedef struct {
    int32_t x_min;
    int32_t x_max;
    int32_t y_min;
    int32_t y_max;
} sorane_device_axis_range_t;

typedef struct {
    uint16_t code;
    uint32_t lv_key;
} sorane_device_key_map_t;

typedef struct {
    int32_t x;
    int32_t y;
    int32_t tracking_id;
    bool has_x;
    bool has_y;
    bool active;
} sorane_device_touch_slot_t;

typedef struct {
    sorane_device_axis_range_t axes;
    sorane_device_key_map_t keys[16];
    size_t key_count;
    sorane_device_touch_slot_t slots[SORANE_DEVICE_MAX_SLOTS];
    int32_t current_slot;
    int32_t raw_x;
    int32_t raw_y;
    uint32_t key;
    bool key_pressed;
    bool touch_pressed;
    bool btn_touch;
    bool dropped;
    bool ignore_until_report;
    bool has_committed_position;
} sorane_device_input_parser_t;

typedef struct {
    int16_t x;
    int16_t y;
    uint32_t key;
    bool pressed;
    bool key_pressed;
} sorane_device_input_state_t;

bool sorane_device_input_parser_init(
    sorane_device_input_parser_t *parser,
    sorane_device_axis_range_t axes,
    const sorane_device_key_map_t *keys,
    size_t key_count);
void sorane_device_input_parser_feed(sorane_device_input_parser_t *parser,
                                     uint16_t type,
                                     uint16_t code,
                                     int32_t value);
void sorane_device_input_parser_get_state(
    const sorane_device_input_parser_t *parser,
    sorane_device_input_state_t *state);
bool sorane_device_transform_point(int32_t x, int32_t y,
                                   int32_t width, int32_t height,
                                   bool rotate_180,
                                   int16_t *out_x, int16_t *out_y);

#endif
