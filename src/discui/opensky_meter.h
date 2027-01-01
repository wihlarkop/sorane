/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Open Sky optional Audio Ring and stereo VU meter overlay.
 * Pure-LVGL, zero per-frame heap allocations, gated on playback/screen/lock/saver state.
 */
#pragma once

#include <lvgl/lvgl.h>
#include <stdbool.h>

struct opensky_meter;

/*
 * Attaches an opt-in meter overlay to an Open Sky screen.
 * `is_np`: true for Now Playing (supports Ring and VU modes),
 *          false for Home (supports Ring mode only).
 * Automatically registers event listeners and cleans up on LV_EVENT_DELETE.
 */
struct opensky_meter *opensky_meter_create(lv_obj_t *scr, bool is_np);

/* Re-evaluates setting and visibility/power gates immediately. */
void opensky_meter_sync(struct opensky_meter *m);
