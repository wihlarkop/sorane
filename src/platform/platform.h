#ifndef SORANE_PLATFORM_H
#define SORANE_PLATFORM_H

#include <stdbool.h>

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

#endif
