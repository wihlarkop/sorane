/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * LVGL 9.6 adapter for Sorane Next Open Sky theme tokens and safe-area
 * layout geometry. Not wired into src/discui/Makefile yet.
 */
#ifndef DISCUI_THEME_OPENSKY_H
#define DISCUI_THEME_OPENSKY_H

#include <lvgl/lvgl.h>
#include <sorane/opensky_layout.h>
#include <sorane/theme.h>

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Built-in preset selectors matching src/sorane/theme.c preset IDs. */
enum sor_theme_id {
	SOR_THEME_DISCFW_DARK = 0,
	SOR_THEME_OPENSKY_LIGHT = 1,
	SOR_THEME_OPENSKY_DARK = 2,
};

/*
 * Selects the active preset and optional discui ui.accent index (0..8).
 * Pass accent_idx < 0 to preserve the preset's native accent color.
 * Returns false if `id` is unknown or if an explicit accent_idx is invalid.
 */
bool discui_opensky_apply(enum sor_theme_id id, int accent_idx);

/* Returns the currently active resolved theme token table (never NULL). */
const struct sor_theme_tokens *discui_opensky_tokens(void);

/* Applies Open Sky card styling (surface fill, card radius, 1 px hairline). */
void discui_opensky_style_card(lv_obj_t *obj);

/* Applies pill button styling; `active` switches fill to accent. */
void discui_opensky_style_pill(lv_obj_t *obj, bool active);

/* Applies screen header styling (centered, primary text, circular scroll). */
void discui_opensky_style_header(lv_obj_t *obj);

/* Places and sizes an LVGL object at an exact sor_rect. */
void discui_opensky_place_rect(lv_obj_t *obj, struct sor_rect r);

#ifdef __cplusplus
}
#endif

#endif /* DISCUI_THEME_OPENSKY_H */
