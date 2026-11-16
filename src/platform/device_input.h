#ifndef SORANE_DEVICE_INPUT_H
#define SORANE_DEVICE_INPUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "device_input_parser.h"
#include "lvgl.h"

enum { SORANE_DEVICE_INPUT_BATCH_EVENTS = 16 };
enum { SORANE_DEVICE_INPUT_PATH_CAPACITY = 256 };

typedef struct {
    int fd;
    uint8_t pending[512];
    size_t pending_size;
    sorane_device_input_parser_t parser;
    sorane_device_input_state_t state;
    char path[SORANE_DEVICE_INPUT_PATH_CAPACITY];
    int last_error;
    bool enabled;
    bool connected;
} sorane_device_input_stream_t;

typedef struct {
    sorane_device_input_stream_t touch;
    sorane_device_input_stream_t keys;
    sorane_device_input_state_t pointer_state;
    lv_indev_t *pointer;
    lv_indev_t *keypad;
    bool rotate_180;
} sorane_device_input_t;

/* Copies and opens only explicit paths. NULL key path disables hardware keys.
 * No EVIOC* probe, grab, or injection is performed. */
bool sorane_device_input_open(sorane_device_input_t *input,
                              const char *touch_path,
                              const char *key_path,
                              lv_display_t *display,
                              sorane_device_axis_range_t axes,
                              const sorane_device_key_map_t *keys,
                              size_t key_count,
                              bool rotate_180);
/* Reads at most one fixed-size batch; call from the platform event loop. */
bool sorane_device_input_pump(sorane_device_input_t *input);
void sorane_device_input_close(sorane_device_input_t *input);

#endif
