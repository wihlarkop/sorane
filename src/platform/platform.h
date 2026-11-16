#ifndef SORANE_PLATFORM_H
#define SORANE_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>

#if defined(__linux__)
#include "device_fb.h"
#include "device_input.h"
#endif

/*
 * Lifecycle contract for the current firmware-free LVGL host preview.
 * The structure deliberately exposes no SDL, player, IPC, or device state.
 */
typedef struct {
    bool initialized;
} sorane_platform_t;

/* Initialize LVGL and the host display/input backend. On failure the object
 * remains deinitialized and any state created by this attempt is unwound.
 * The caller must pass a zero-initialized object.
 */
bool sorane_platform_init(sorane_platform_t *platform);

/* Process one host event/timer iteration and pacing delay. Returns true while
 * the display is active; false after close/quit or for invalid state.
 */
bool sorane_platform_pump(sorane_platform_t *platform);

/* Release platform resources. Safe for a zero-initialized, failed, or already
 * closed object; it avoids duplicating teardown performed by the SDL driver.
 */
void sorane_platform_deinit(sorane_platform_t *platform);

#if defined(__linux__)
/*
 * Explicit Linux framebuffer/evdev backend. LVGL must already be initialized;
 * the caller supplies every device-specific path and calibration value. This
 * separate lifecycle keeps SDL behavior and host input untouched.
 */
typedef struct {
    const char *framebuffer_path;
    const char *touch_input_path;
    const char *key_input_path; /* Optional separate evdev node; NULL disables hardware keys. */
    sorane_device_axis_range_t axes;
    const sorane_device_key_map_t *keys;
    size_t key_count;
    bool rotate_180;
} sorane_device_platform_config_t;

typedef struct {
    sorane_device_fb_t framebuffer;
    sorane_device_input_t input;
    bool initialized;
} sorane_device_platform_t;

/* Caller zero-initializes the object and initializes LVGL with a tick source. */
bool sorane_device_platform_open(
    sorane_device_platform_t *platform,
    const sorane_device_platform_config_t *config);
/* Pump one bounded input batch and one LVGL timer iteration. */
bool sorane_device_platform_pump(sorane_device_platform_t *platform);
/* Close input before display; safe after failed or successful open. */
void sorane_device_platform_close(sorane_device_platform_t *platform);
#endif

#endif
