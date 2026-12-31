/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * LVGL 9.6 adapter for Sorane Next semantic theme tokens, presets,
 * Open Sky styling, and safe-area layout geometry.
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

void opensky_sky_create(lv_obj_t *screen);
void opensky_sky_create_no_orb(lv_obj_t *screen);
struct sky;
struct sky *opensky_sky_lock_create(lv_obj_t *screen);
struct sky *opensky_sky_player_create(lv_obj_t *screen);
void opensky_sky_refresh(struct sky *sky);
void opensky_sky_player_progress(struct sky *sky, unsigned elapsed, unsigned total);
void opensky_sky_player_cover(struct sky *sky, const lv_image_dsc_t *cover);
const lv_image_dsc_t *opensky_grad_image(uint32_t top_rgb24, uint32_t bottom_rgb24);
void opensky_lock_init(void);
void opensky_lock_update(void);
int opensky_lock_cover_px(int *y);
void opensky_shade_init(void);
void opensky_shade_close(void);
void opensky_shade_drag(int dy, bool released);
bool opensky_shade_is_open(void);
void opensky_shade_lift(int dy, bool released);
lv_color_t ui_color_sky_frame(void);
lv_color_t ui_color_sky_ink(void);
lv_color_t ui_color_sky_text(void);
lv_color_t ui_color_sky_dim(void);
bool ui_sky_is_dark(void);
void opensky_sky_player_hide_orb(bool hide);
bool opensky_sky_player_orb_hit(struct sky *sky, int x, int y);
void opensky_sky_set_debug_hour(int hour);
const lv_image_dsc_t *opensky_sleep_crescent_icon(void);
const lv_image_dsc_t *opensky_weather_pill_icon(int mood, bool night);
void opensky_weather_card_open(void);
bool opensky_weather_card_active(void);
void opensky_splash_start(void);
void opensky_splash_boot(bool reopen);
bool opensky_splash_active(void);
void opensky_splash_skip(void);
void opensky_firstrun_open(void);
void opensky_firstrun_boot(bool reopen);
void opensky_firstrun_dismiss(void);
bool opensky_firstrun_active(void);
void opensky_saver_open(void);
void opensky_saver_close(void);
bool opensky_saver_active(void);
void opensky_saver_touch(void);
void opensky_saver_tick(void);
void opensky_saver_idle_advance(int sec);
void opensky_shutdown_start(bool reboot);

/* Built-in preset selectors matching src/sorane/theme.c preset IDs. */
enum sor_theme_id {
	SOR_THEME_DISCFW_DARK = 0,
	SOR_THEME_OPENSKY_LIGHT = 1,
	SOR_THEME_OPENSKY_DARK = 2,
};

/*
 * Selects the active preset by ID string (e.g. "discfw-dark", "opensky-light")
 * and optional discui accent index (0..8 from sor_theme_accent_at).
 * Pass accent_idx < 0 to preserve the preset's native accent color.
 * Returns false if `id` is unknown or if an explicit accent_idx is invalid.
 */
bool discui_theme_apply_id(const char *id, int accent_idx);

/* Legacy enum wrapper around discui_theme_apply_id(). */
bool discui_opensky_apply(enum sor_theme_id id, int accent_idx);

/* Returns the currently active resolved theme token table (never NULL). */
const struct sor_theme_tokens *discui_opensky_tokens(void);

/* Semantic color accessors for the active theme. */
lv_color_t ui_color_bg(void);
lv_color_t ui_color_bg_top(void);
lv_color_t ui_color_surface(void);
lv_color_t ui_color_raised(void);
lv_color_t ui_color_border(void);
lv_color_t ui_color_text(void);
lv_color_t ui_color_muted(void);
lv_color_t ui_color_faint(void);
lv_color_t ui_color_accent(void);
lv_color_t ui_color_accent_soft(void);
lv_color_t ui_color_on_accent(void);
lv_color_t ui_color_danger(void);
lv_color_t ui_color_warning(void);
lv_color_t ui_color_ok(void);
lv_color_t ui_color_theme_accent(void);
/* `stock` on the default theme, so it stays pixel-identical; `themed` elsewhere. */
lv_color_t ui_color_or(uint32_t stock, lv_color_t themed);
lv_color_t ui_color_header_text(void);
lv_color_t ui_color_icon_folder(void);
lv_color_t ui_color_icon_song(void);
lv_color_t ui_color_icon_playlist(void);

bool ui_theme_is_dark(void);
bool ui_theme_is_opensky(void);
bool discui_opensky_restart_needed(void);
bool ui_theme_is_default(void);
bool ui_theme_has_grad(void);

/* Applies solid background or vertical gradient from active theme tokens. */
void ui_apply_bg(lv_obj_t *obj);

/* Applies Open Sky card styling (surface fill, card radius, 1 px hairline). */
void discui_opensky_style_card(lv_obj_t *obj);

/* Applies pill button styling; `active` switches fill to accent. */
void discui_opensky_style_pill(lv_obj_t *obj, bool active);

/* Applies Open Sky frosted glass card styling (translucent fill + hairline border). */
void discui_opensky_style_glass_card(lv_obj_t *obj, int radius);

/* Applies Open Sky dialog pill button styling (`primary` = accent, else frosted). */
void discui_opensky_style_dialog_btn(lv_obj_t *btn, bool primary);

/* Applies Open Sky transparent section header styling for vlist rows. */
void discui_opensky_style_vlist_header(lv_obj_t *obj, bool with_divider);

/* Applies Open Sky frosted glass styling to a text input modal textarea and keyboard. */
void discui_opensky_style_text_input(lv_obj_t *ta, lv_obj_t *kb);

/* Applies screen header styling (centered, primary text, circular scroll). */
void discui_opensky_style_header(lv_obj_t *obj);

/* Places and sizes an LVGL object at an exact sor_rect. */
void discui_opensky_place_rect(lv_obj_t *obj, struct sor_rect r);

#ifdef __cplusplus
}
#endif

#endif /* DISCUI_THEME_OPENSKY_H */
