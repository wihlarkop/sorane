/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Data-driven theme tokens, presets, WCAG contrast, and round-screen
 * safe-area geometry helpers for Sorane Next.
 *
 * Pure ISO C11, zero LVGL dependencies, zero dynamic allocation.
 * Screen baseline: 360x360 circular panel, center (180, 180), radius 180.
 */
#ifndef SORANE_THEME_H
#define SORANE_THEME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SOR_SCREEN_W          360
#define SOR_SCREEN_H          360
#define SOR_SCREEN_CX         180
#define SOR_SCREEN_CY         180
#define SOR_SCREEN_RADIUS     180
#define SOR_SAFE_MARGIN_DEF   10
#define SOR_MIN_TOUCH_PX      44

/* RGB24 (0xRRGGBB) semantic theme token table. */
struct sor_theme_tokens {
	const char *id;
	const char *label;
	bool is_dark;
	bool allow_accent_override;

	/* Semantic RGB24 colors (0xRRGGBB). */
	uint32_t bg;
	uint32_t bg_grad_top; /* equal to bg for flat themes; sky zenith for Open Sky */
	uint32_t surface;
	uint32_t surface_alt;
	uint32_t border;
	uint32_t text_primary;
	uint32_t text_muted;
	uint32_t text_faint;
	uint32_t accent;
	uint32_t accent_soft;
	uint32_t on_accent;
	uint32_t danger;
	uint32_t warning;
	uint32_t ok;

	/* Shape & spacing (px). */
	int radius_compact;
	int radius_card;
	int radius_pill;
	int space_xs;
	int space_sm;
	int space_md;
	int space_lg;
	int space_xl;

	/* Font size tiers (px). */
	int font_xs;
	int font_sm;
	int font_md;
	int font_lg;
	int font_title;
	int font_clock;

	/* Round screen geometry (px) & Now Playing ring. */
	int screen_w;
	int screen_h;
	int screen_cx;
	int screen_cy;
	int screen_radius;
	int safe_margin;
	int min_touch_px;
	int ring_radius;
	int ring_stroke;
	int ring_start_deg;
	int ring_end_deg;
};

/* Named accent entry matching discui's 9 built-in ui.accent values. */
struct sor_theme_accent {
	const char *id;
	const char *label;
	uint32_t rgb24;
};

/* Built-in theme presets (discfw-dark and Open Sky). */
size_t sor_theme_preset_count(void);
const struct sor_theme_tokens *sor_theme_preset_at(size_t index);
const struct sor_theme_tokens *sor_theme_preset_find(const char *id);

/* Load a bounded theme file; on failure, out is unchanged and err explains why. */
bool sor_theme_file_load(const char *path, struct sor_theme_tokens *out,
			 char *err, size_t errlen);

/* Built-in discui-compatible accents (9 entries). */
size_t sor_theme_accent_count(void);
const struct sor_theme_accent *sor_theme_accent_at(size_t index);
const struct sor_theme_accent *sor_theme_accent_find(const char *id);

/*
 * Overrides tokens->accent and derives a harmonious tokens->accent_soft
 * blended against tokens->surface. Returns false if tokens == NULL or if
 * accent_rgb24 > 0xFFFFFF.
 */
bool sor_theme_apply_accent(struct sor_theme_tokens *tokens, uint32_t accent_rgb24);

/* Overrides accent using a discui ui.accent index (0..8). */
bool sor_theme_apply_accent_index(struct sor_theme_tokens *tokens, int idx);

/*
 * WCAG 2.1 relative luminance (0.0..1.0) and contrast ratio (1.0..21.0)
 * for RGB24 (0xRRGGBB) colors.
 */
double sor_color_luminance(uint32_t rgb24);
double sor_color_contrast(uint32_t fg_rgb24, uint32_t bg_rgb24);

/*
 * Round-screen safe-area geometry check.
 * Tests whether all four corners of the axis-aligned rectangle [x, x+w] x
 * [y, y+h] lie inside the circle centered at (radius, radius) with effective
 * radius (radius - margin).
 *
 * Catches corner clipping such as PR #74's 70x34 button at (263, 47), whose
 * top-right corner (333, 47) is ~202.7 px from center (180, 180) > 180 px.
 */
bool sor_rect_in_round_screen(int x, int y, int w, int h, int radius, int margin);

/*
 * Returns the maximum Euclidean distance from any corner of [x, x+w] x [y, y+h]
 * to (cx, cy). Returns -1.0 if w <= 0 || h <= 0.
 */
double sor_rect_max_corner_dist(int x, int y, int w, int h, int cx, int cy);

#ifdef __cplusplus
}
#endif

#endif /* SORANE_THEME_H */
