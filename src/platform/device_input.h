#ifndef SORANE_DEVICE_INPUT_H
#define SORANE_DEVICE_INPUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "device_input_parser.h"
#include "lvgl.h"

enum { SORANE_DEVICE_INPUT_BATCH_EVENTS = 16 };

typedef struct {
    int fd;
    uint8_t pending[512];
    size_t pending_size;
    sorane_device_input_parser_t parser;
    sorane_device_input_state_t state;
    lv_indev_t *pointer;
    lv_indev_t *keypad;
    bool rotate_180;
    bool owns_fd;
    bool connected;
} sorane_device_input_t;

/* Opens only the explicit event path. No EVIOC* probe, grab, or injection. */
bool sorane_device_input_open(sorane_device_input_t *input,
                              const char *path,
                              lv_display_t *display,
                              sorane_device_axis_range_t axes,
                              const sorane_device_key_map_t *keys,
                              size_t key_count,
                              bool rotate_180);
/* Reads at most one fixed-size batch; call from the platform event loop. */
bool sorane_device_input_pump(sorane_device_input_t *input);
void sorane_device_input_close(sorane_device_input_t *input);

#endif
