/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Data-driven theme tokens, presets, WCAG contrast, and round-screen
 * safe-area geometry helpers for Sorane Next.
 * Pure ISO C11, zero LVGL dependencies, zero dynamic allocation.
 */
#include <sorane/theme.h>

#include <math.h>
#include <string.h>

/* Matches src/discui/main.c:218 and src/common/settings_schema.c:31. */
static const struct sor_theme_accent DISCUI_ACCENTS[] = {
	{ "teal",   "Teal",   0x009688 },
	{ "cyan",   "Cyan",   0x00BCD4 },
	{ "blue",   "Blue",   0x2196F3 },
	{ "purple", "Purple", 0x9C27B0 },
	{ "pink",   "Pink",   0xE91E63 },
	{ "red",    "Red",    0xFF2A2A },
	{ "orange", "Orange", 0xFF8000 },
	{ "amber",  "Amber",  0xFFC400 },
	{ "green",  "Green",  0x4CAF50 },
};

/*
 * Built-in English-first presets.
 * Open Sky and legacy diskOS preset colors are taken from legacy
 * ui/theme_presets.inc. Only Open Sky sets bg_grad_top != bg.
 */
#define SOR_GEOM_FLAT \
	.radius_compact = 12, .radius_card = 18, .radius_pill = 999, \
	.space_xs = 4, .space_sm = 8, .space_md = 12, .space_lg = 16, .space_xl = 24, \
	.font_xs = 13, .font_sm = 16, .font_md = 19, .font_lg = 23, .font_title = 22, .font_clock = 72, \
	.screen_w = SOR_SCREEN_W, .screen_h = SOR_SCREEN_H, .screen_cx = SOR_SCREEN_CX, .screen_cy = SOR_SCREEN_CY, \
	.screen_radius = SOR_SCREEN_RADIUS, .safe_margin = SOR_SAFE_MARGIN_DEF, .min_touch_px = SOR_MIN_TOUCH_PX, \
	.ring_radius = 175, .ring_stroke = 6, .ring_start_deg = 127, .ring_end_deg = 413

#define SOR_GEOM_OPENSKY \
	.radius_compact = 12, .radius_card = 22, .radius_pill = 999, \
	.space_xs = 4, .space_sm = 8, .space_md = 12, .space_lg = 16, .space_xl = 24, \
	.font_xs = 13, .font_sm = 14, .font_md = 16, .font_lg = 20, .font_title = 22, .font_clock = 72, \
	.screen_w = SOR_SCREEN_W, .screen_h = SOR_SCREEN_H, .screen_cx = SOR_SCREEN_CX, .screen_cy = SOR_SCREEN_CY, \
	.screen_radius = SOR_SCREEN_RADIUS, .safe_margin = SOR_SAFE_MARGIN_DEF, .min_touch_px = SOR_MIN_TOUCH_PX, \
	.ring_radius = 166, .ring_stroke = 3, .ring_start_deg = 127, .ring_end_deg = 413

static const struct sor_theme_tokens PRESETS[] = {
	{
		.id = "discfw-dark",
		.label = "discFW Dark",
		.is_dark = true,
		.allow_accent_override = true,
		.bg = 0x000000, .bg_grad_top = 0x000000,
		.surface = 0x1A1A1A, .surface_alt = 0x262626, .border = 0x383838,
		.text_primary = 0xFFFFFF, .text_muted = 0x9A9A9A, .text_faint = 0x6A6A6A,
		.accent = 0x009688, .accent_soft = 0x143D39, .on_accent = 0x000000,
		.danger = 0xF44336, .warning = 0xFFC107, .ok = 0x4CAF50,
		SOR_GEOM_FLAT,
	},
	{
		.id = "opensky-light",
		.label = "Open Sky Light",
		.is_dark = false,
		.allow_accent_override = true,
		.bg = 0xF8FCFF, .bg_grad_top = 0x08649E,
		.surface = 0xFFFFFF, .surface_alt = 0xEAF6FC, .border = 0xB7D7E8,
		.text_primary = 0x082E51, .text_muted = 0x315B78, .text_faint = 0x5E7E95,
		.accent = 0x06628E, .accent_soft = 0xD3EAF5, .on_accent = 0xFFFFFF,
		.danger = 0xC4121E, .warning = 0xA93C00, .ok = 0x1B7A34,
		SOR_GEOM_OPENSKY,
	},
	{
		.id = "opensky-dark",
		.label = "Open Sky Dark",
		.is_dark = true,
		.allow_accent_override = true,
		.bg = 0x1C5278, .bg_grad_top = 0x071B42,
		.surface = 0x103C60, .surface_alt = 0x17476B, .border = 0x43718D,
		.text_primary = 0xF1FAFF, .text_muted = 0xA2C6D7, .text_faint = 0x7BA3B8,
		.accent = 0x51CEE3, .accent_soft = 0x2B6384, .on_accent = 0x071B42,
		.danger = 0xFF6D65, .warning = 0xFF716E, .ok = 0x34C759,
		SOR_GEOM_OPENSKY,
	},
	{
		.id = "something-dark",
		.label = "Something Dark",
		.is_dark = true,
		.allow_accent_override = true,
		.bg = 0x000000, .bg_grad_top = 0x000000,
		.surface = 0x0D0D0D, .surface_alt = 0x1F1F1F, .border = 0x2F2F2F,
		.text_primary = 0xFFFFFF, .text_muted = 0x9A9493, .text_faint = 0x636366,
		.accent = 0xE63224, .accent_soft = 0x4A1812, .on_accent = 0xFFFFFF,
		.danger = 0xFF453A, .warning = 0xFF5E5B, .ok = 0x34C759,
		SOR_GEOM_FLAT,
	},
	{
		.id = "something-light",
		.label = "Something Light",
		.is_dark = false,
		.allow_accent_override = true,
		.bg = 0xF9F9F9, .bg_grad_top = 0xF9F9F9,
		.surface = 0xFFFFFF, .surface_alt = 0xE8E8E8, .border = 0xE3E3E3,
		.text_primary = 0x181818, .text_muted = 0x656565, .text_faint = 0x8A8A8F,
		.accent = 0xE63224, .accent_soft = 0xFAD9DC, .on_accent = 0xFFFFFF,
		.danger = 0xC4121E, .warning = 0xA93C00, .ok = 0x1B7A34,
		SOR_GEOM_FLAT,
	},
	{
		.id = "hifi-dark",
		.label = "Hi-Fi Dark",
		.is_dark = true,
		.allow_accent_override = true,
		.bg = 0x15120E, .bg_grad_top = 0x15120E,
		.surface = 0x1E1A15, .surface_alt = 0x26221D, .border = 0x2E2922,
		.text_primary = 0xF2E9DC, .text_muted = 0x9C8F80, .text_faint = 0x69696C,
		.accent = 0xFFA630, .accent_soft = 0x3A2A12, .on_accent = 0x000000,
		.danger = 0xFF453A, .warning = 0xFF5E5B, .ok = 0x34C759,
		SOR_GEOM_FLAT,
	},
	{
		.id = "hifi-light",
		.label = "Hi-Fi Light",
		.is_dark = false,
		.allow_accent_override = true,
		.bg = 0xE6E2DA, .bg_grad_top = 0xE6E2DA,
		.surface = 0xEFEBE4, .surface_alt = 0xD3CEC4, .border = 0xC5BFB3,
		.text_primary = 0x1E1B17, .text_muted = 0x5C554C, .text_faint = 0x7F7F84,
		.accent = 0x854A07, .accent_soft = 0xD8C9B2, .on_accent = 0xFFFFFF,
		.danger = 0xC4121E, .warning = 0xA93C00, .ok = 0x1B7A34,
		SOR_GEOM_FLAT,
	},
	{
		.id = "terminal-dark",
		.label = "Terminal Dark",
		.is_dark = true,
		.allow_accent_override = true,
		.bg = 0x050A06, .bg_grad_top = 0x050A06,
		.surface = 0x07100A, .surface_alt = 0x0C1A10, .border = 0x0F3A1E,
		.text_primary = 0x3DFF7A, .text_muted = 0x1F9F4A, .text_faint = 0x636366,
		.accent = 0x3DFF7A, .accent_soft = 0x0F3A1E, .on_accent = 0x050A06,
		.danger = 0xFF453A, .warning = 0xFF5E5B, .ok = 0x34C759,
		SOR_GEOM_FLAT,
	},
	{
		.id = "terminal-light",
		.label = "Terminal Light",
		.is_dark = false,
		.allow_accent_override = true,
		.bg = 0xF2EFE4, .bg_grad_top = 0xF2EFE4,
		.surface = 0xF7F5EE, .surface_alt = 0xE6E2D4, .border = 0xD8D3C2,
		.text_primary = 0x1B1B1B, .text_muted = 0x55554C, .text_faint = 0x848489,
		.accent = 0x1B1B1B, .accent_soft = 0xD8D3C2, .on_accent = 0xF2EFE4,
		.danger = 0xC4121E, .warning = 0xA93C00, .ok = 0x1B7A34,
		SOR_GEOM_FLAT,
	},
	{
		.id = "bauhaus-dark",
		.label = "Bauhaus Dark",
		.is_dark = true,
		.allow_accent_override = true,
		.bg = 0x111111, .bg_grad_top = 0x111111,
		.surface = 0x1A1A1A, .surface_alt = 0x1E1E1E, .border = 0x2E2E2E,
		.text_primary = 0xF5F1E6, .text_muted = 0x9A968C, .text_faint = 0x69696C,
		.accent = 0xD8412F, .accent_soft = 0x3D1E19, .on_accent = 0xFFFFFF,
		.danger = 0xFF453A, .warning = 0xFF5E5B, .ok = 0x34C759,
		SOR_GEOM_FLAT,
	},
	{
		.id = "bauhaus-light",
		.label = "Bauhaus Light",
		.is_dark = false,
		.allow_accent_override = true,
		.bg = 0xF3EEE2, .bg_grad_top = 0xF3EEE2,
		.surface = 0xEAE4D6, .surface_alt = 0xE6DFD0, .border = 0xD2CAB8,
		.text_primary = 0x111111, .text_muted = 0x5E5A52, .text_faint = 0x7F7F84,
		.accent = 0xC8331F, .accent_soft = 0xE5C7BE, .on_accent = 0xFFFFFF,
		.danger = 0xC4121E, .warning = 0xA93C00, .ok = 0x1B7A34,
		SOR_GEOM_FLAT,
	},
	{
		.id = "blueprint-dark",
		.label = "Blueprint Dark",
		.is_dark = true,
		.allow_accent_override = true,
		.bg = 0x0B1A2E, .bg_grad_top = 0x0B1A2E,
		.surface = 0x0F2138, .surface_alt = 0x11243F, .border = 0x1A3558,
		.text_primary = 0xD9ECFF, .text_muted = 0x6F95BD, .text_faint = 0x6F6F72,
		.accent = 0x5CC8FF, .accent_soft = 0x1A3558, .on_accent = 0x0B1A2E,
		.danger = 0xFF453A, .warning = 0xFF5E5B, .ok = 0x34C759,
		SOR_GEOM_FLAT,
	},
	{
		.id = "blueprint-light",
		.label = "Blueprint Light",
		.is_dark = false,
		.allow_accent_override = true,
		.bg = 0xF4F8FC, .bg_grad_top = 0xF4F8FC,
		.surface = 0xFFFFFF, .surface_alt = 0xE2EBF5, .border = 0xC7D7EA,
		.text_primary = 0x0B2545, .text_muted = 0x516986, .text_faint = 0x8A8A8F,
		.accent = 0x1565C0, .accent_soft = 0xC7D7EA, .on_accent = 0xFFFFFF,
		.danger = 0xC4121E, .warning = 0xA93C00, .ok = 0x1B7A34,
		SOR_GEOM_FLAT,
	},
	{
		.id = "stone-dark",
		.label = "Stone Dark",
		.is_dark = true,
		.allow_accent_override = true,
		.bg = 0x1C1F22, .bg_grad_top = 0x1C1F22,
		.surface = 0x2A2F34, .surface_alt = 0x353B41, .border = 0x40474E,
		.text_primary = 0xEEF1F4, .text_muted = 0xA3ADB8, .text_faint = 0x7B7B7D,
		.accent = 0x7FE0B0, .accent_soft = 0x28473C, .on_accent = 0x0E2A1E,
		.danger = 0xFF453A, .warning = 0xFF5E5B, .ok = 0x34C759,
		SOR_GEOM_FLAT,
	},
	{
		.id = "stone-light",
		.label = "Stone Light",
		.is_dark = false,
		.allow_accent_override = true,
		.bg = 0xEFEDE8, .bg_grad_top = 0xEFEDE8,
		.surface = 0xFFFFFF, .surface_alt = 0xE4E1DA, .border = 0xD6D2C9,
		.text_primary = 0x2B2F36, .text_muted = 0x5B616D, .text_faint = 0x848489,
		.accent = 0xBA5538, .accent_soft = 0xE5D0C7, .on_accent = 0xFFFFFF,
		.danger = 0xC4121E, .warning = 0xA93C00, .ok = 0x1B7A34,
		SOR_GEOM_FLAT,
	},
	{
		.id = "zine-dark",
		.label = "Zine Dark",
		.is_dark = true,
		.allow_accent_override = true,
		.bg = 0x0E0E0E, .bg_grad_top = 0x0E0E0E,
		.surface = 0x161616, .surface_alt = 0x1B1B1B, .border = 0x2A2A2A,
		.text_primary = 0xEDEDED, .text_muted = 0x9A9A9A, .text_faint = 0x636366,
		.accent = 0xFF3DA5, .accent_soft = 0x451A31, .on_accent = 0x000000,
		.danger = 0xFF453A, .warning = 0xFF5E5B, .ok = 0x34C759,
		SOR_GEOM_FLAT,
	},
	{
		.id = "zine-light",
		.label = "Zine Light",
		.is_dark = false,
		.allow_accent_override = true,
		.bg = 0xF1EDE2, .bg_grad_top = 0xF1EDE2,
		.surface = 0xFFFFFF, .surface_alt = 0xE6E1D3, .border = 0xD6D0BF,
		.text_primary = 0x111111, .text_muted = 0x555555, .text_faint = 0x848489,
		.accent = 0xDD0079, .accent_soft = 0xF3CFE1, .on_accent = 0xFFFFFF,
		.danger = 0xC4121E, .warning = 0xA93C00, .ok = 0x1B7A34,
		SOR_GEOM_FLAT,
	},
};

static uint32_t blend_rgb24(uint32_t a, uint32_t b, unsigned pct_a)
{
	unsigned pct_b = 100U - pct_a;
	unsigned r = (((a >> 16) & 0xFFU) * pct_a + ((b >> 16) & 0xFFU) * pct_b + 50U) / 100U;
	unsigned g = (((a >> 8) & 0xFFU) * pct_a + ((b >> 8) & 0xFFU) * pct_b + 50U) / 100U;
	unsigned bl = ((a & 0xFFU) * pct_a + (b & 0xFFU) * pct_b + 50U) / 100U;

	return ((r & 0xFFU) << 16) | ((g & 0xFFU) << 8) | (bl & 0xFFU);
}

static double srgb_channel_linear(unsigned ch)
{
	double c = (double)ch / 255.0;
	if (c <= 0.04045)
		return c / 12.92;
	return pow((c + 0.055) / 1.055, 2.4);
}

size_t sor_theme_preset_count(void)
{
	return sizeof(PRESETS) / sizeof(PRESETS[0]);
}

const struct sor_theme_tokens *sor_theme_preset_at(size_t index)
{
	if (index >= sor_theme_preset_count())
		return NULL;
	return &PRESETS[index];
}

const struct sor_theme_tokens *sor_theme_preset_find(const char *id)
{
	if (!id || id[0] == '\0')
		return NULL;
	for (size_t i = 0; i < sor_theme_preset_count(); i++) {
		if (strcmp(PRESETS[i].id, id) == 0)
			return &PRESETS[i];
	}
	return NULL;
}

size_t sor_theme_accent_count(void)
{
	return sizeof(DISCUI_ACCENTS) / sizeof(DISCUI_ACCENTS[0]);
}

const struct sor_theme_accent *sor_theme_accent_at(size_t index)
{
	if (index >= sor_theme_accent_count())
		return NULL;
	return &DISCUI_ACCENTS[index];
}

const struct sor_theme_accent *sor_theme_accent_find(const char *id)
{
	if (!id || id[0] == '\0')
		return NULL;
	for (size_t i = 0; i < sor_theme_accent_count(); i++) {
		if (strcmp(DISCUI_ACCENTS[i].id, id) == 0)
			return &DISCUI_ACCENTS[i];
	}
	return NULL;
}

bool sor_theme_apply_accent(struct sor_theme_tokens *tokens, uint32_t accent_rgb24)
{
	double c_black, c_white;

	if (!tokens || accent_rgb24 > 0xFFFFFFU)
		return false;
	tokens->accent = accent_rgb24;
	/* Soft tint: 28% accent over surface for dark themes, 18% for light themes. */
	tokens->accent_soft = blend_rgb24(accent_rgb24, tokens->surface,
					  tokens->is_dark ? 28U : 18U);
	c_black = sor_color_contrast(0x000000U, accent_rgb24);
	c_white = sor_color_contrast(0xFFFFFFU, accent_rgb24);
	tokens->on_accent = c_black >= c_white ? 0x000000U : 0xFFFFFFU;
	return true;
}

bool sor_theme_apply_accent_index(struct sor_theme_tokens *tokens, int idx)
{
	if (!tokens || idx < 0 || (size_t)idx >= sor_theme_accent_count())
		return false;
	return sor_theme_apply_accent(tokens, DISCUI_ACCENTS[idx].rgb24);
}

double sor_color_luminance(uint32_t rgb24)
{
	double r = srgb_channel_linear((rgb24 >> 16) & 0xFFU);
	double g = srgb_channel_linear((rgb24 >> 8) & 0xFFU);
	double b = srgb_channel_linear(rgb24 & 0xFFU);

	return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

double sor_color_contrast(uint32_t fg_rgb24, uint32_t bg_rgb24)
{
	double l1 = sor_color_luminance(fg_rgb24);
	double l2 = sor_color_luminance(bg_rgb24);
	double hi = l1 > l2 ? l1 : l2;
	double lo = l1 > l2 ? l2 : l1;

	return (hi + 0.05) / (lo + 0.05);
}

static int64_t corner_dist_sq(int px, int py, int cx, int cy)
{
	int64_t dx = (int64_t)px - (int64_t)cx;
	int64_t dy = (int64_t)py - (int64_t)cy;
	return dx * dx + dy * dy;
}

bool sor_rect_in_round_screen(int x, int y, int w, int h, int radius, int margin)
{
	int64_t eff_r;
	int64_t eff_r_sq;
	int cx, cy;
	int64_t x0 = x;
	int64_t y0 = y;
	int64_t x1;
	int64_t y1;

	if (w <= 0 || h <= 0 || radius <= 0 || margin < 0 || margin >= radius)
		return false;

	x1 = x0 + (int64_t)w;
	y1 = y0 + (int64_t)h;
	if (x1 > (int64_t)INT32_MAX || y1 > (int64_t)INT32_MAX)
		return false;

	cx = radius;
	cy = radius;
	eff_r = (int64_t)radius - (int64_t)margin;
	eff_r_sq = eff_r * eff_r;

	if (corner_dist_sq((int)x0, (int)y0, cx, cy) > eff_r_sq)
		return false;
	if (corner_dist_sq((int)x1, (int)y0, cx, cy) > eff_r_sq)
		return false;
	if (corner_dist_sq((int)x0, (int)y1, cx, cy) > eff_r_sq)
		return false;
	if (corner_dist_sq((int)x1, (int)y1, cx, cy) > eff_r_sq)
		return false;

	return true;
}

double sor_rect_max_corner_dist(int x, int y, int w, int h, int cx, int cy)
{
	int64_t d0, d1, d2, d3, mx;

	if (w <= 0 || h <= 0)
		return -1.0;

	d0 = corner_dist_sq(x, y, cx, cy);
	d1 = corner_dist_sq(x + w, y, cx, cy);
	d2 = corner_dist_sq(x, y + h, cx, cy);
	d3 = corner_dist_sq(x + w, y + h, cx, cy);

	mx = d0;
	if (d1 > mx) mx = d1;
	if (d2 > mx) mx = d2;
	if (d3 > mx) mx = d3;

	return sqrt((double)mx);
}
