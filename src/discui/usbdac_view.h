/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <lvgl/lvgl.h>

/*
 * Audiophile signal-path & sample-rate view for USB DAC mode (360x360 round).
 * Strictly read-only with respect to hardware DAC devices: reads state from
 * app.sys / discsys / settings and changes audio.filter and volume only via
 * existing sysc IPC commands.
 *
 * `on_leave` handles the Back to player button; `on_vol` handles slider edits.
 * Returns the volume slider object.
 */
lv_obj_t *usbdac_view_create(lv_obj_t *scr, lv_event_cb_t on_leave, lv_event_cb_t on_vol);

/*
 * Refreshes labels, pills, circular volume arc, and slider from current state.
 * Designed to be called only on EV_SYS | EV_VOLUME | EV_SETTINGS (no polling,
 * zero per-frame heap allocations, caches last-rendered values).
 */
void usbdac_view_refresh(void);
