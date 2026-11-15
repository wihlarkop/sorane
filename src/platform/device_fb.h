#ifndef SORANE_DEVICE_FB_H
#define SORANE_DEVICE_FB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lvgl.h"

typedef struct {
    int fd;
    void *mapping;
    size_t mapping_size;
    uint8_t *draw_buffer;
    lv_display_t *display;
    uint32_t line_length;
    uint32_t xoffset;
    uint32_t yoffset;
    bool rotate_180;
    bool owns_fd;
} sorane_device_fb_t;

/* Opens only the explicit path provided by the caller; never probes defaults. */
bool sorane_device_fb_open(sorane_device_fb_t *fb, const char *path,
                           bool rotate_180);
void sorane_device_fb_close(sorane_device_fb_t *fb);

#endif
