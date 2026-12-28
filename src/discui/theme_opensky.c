/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * LVGL 9.6 adapter for Sorane Next Open Sky theme tokens and safe-area
 * layout geometry. Not wired into src/discui/Makefile yet.
 */
#include "theme_opensky.h"

static struct sor_theme_tokens active_tokens;
static bool active_ready;

static const char *theme_id_name(enum sor_theme_id id)
{
	switch (id) {
	case SOR_THEME_DISCFW_DARK:   return "discfw-dark";
	case SOR_THEME_OPENSKY_LIGHT: return "opensky-light";
	case SOR_THEME_OPENSKY_DARK:  return "opensky-dark";
	default:                      return NULL;
	}
}

static void ensure_initialized(void)
{
	const struct sor_theme_tokens *base;

	if (active_ready)
		return;
	base = sor_theme_preset_find("discfw-dark");
	if (base)
		active_tokens = *base;
	active_ready = true;
}

static lv_color_t best_on_color(uint32_t bg_rgb24)
{
	double c_dark = sor_color_contrast(0x082E51U, bg_rgb24);
	double c_light = sor_color_contrast(0xFFFFFFU, bg_rgb24);

	return c_dark >= c_light ? lv_color_hex(0x082E51U) : lv_color_hex(0xFFFFFFU);
}

bool discui_opensky_apply(enum sor_theme_id id, int accent_idx)
{
	const char *name = theme_id_name(id);
	const struct sor_theme_tokens *base;
	bool ok = true;

	base = name ? sor_theme_preset_find(name) : NULL;
	if (!base) {
		ok = false;
		base = sor_theme_preset_find("discfw-dark");
	}
	if (!base)
		return false;

	active_tokens = *base;
	active_ready = true;

	if (accent_idx >= 0) {
		if (!active_tokens.allow_accent_override ||
		    !sor_theme_apply_accent_index(&active_tokens, accent_idx))
			ok = false;
	}
	return ok;
}

const struct sor_theme_tokens *discui_opensky_tokens(void)
{
	ensure_initialized();
	return &active_tokens;
}

void discui_opensky_style_card(lv_obj_t *obj)
{
	const struct sor_theme_tokens *t;

	if (!obj)
		return;
	t = discui_opensky_tokens();

	lv_obj_set_style_bg_color(obj, lv_color_hex(t->surface), 0);
	lv_obj_set_style_bg_opa(obj, t->bg_grad_top != t->bg ? LV_OPA_70 : LV_OPA_COVER, 0);
	lv_obj_set_style_radius(obj, t->radius_card, 0);
	lv_obj_set_style_border_width(obj, 1, 0);
	lv_obj_set_style_border_color(obj, lv_color_hex(t->border), 0);
	lv_obj_set_style_border_opa(obj, t->bg_grad_top != t->bg ? LV_OPA_30 : LV_OPA_COVER, 0);
	lv_obj_set_style_shadow_width(obj, 0, 0);
	lv_obj_set_style_pad_all(obj, t->space_md, 0);
	lv_obj_set_style_text_color(obj, lv_color_hex(t->text_primary), 0);
}

void discui_opensky_style_pill(lv_obj_t *obj, bool active)
{
	const struct sor_theme_tokens *t;
	uint32_t bg_hex;

	if (!obj)
		return;
	t = discui_opensky_tokens();
	bg_hex = active ? t->accent : t->surface_alt;

	lv_obj_set_style_radius(obj, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(obj, lv_color_hex(bg_hex), 0);
	lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(obj, active ? 0 : 1, 0);
	lv_obj_set_style_border_color(obj, lv_color_hex(t->border), 0);
	lv_obj_set_style_border_opa(obj, LV_OPA_40, 0);
	lv_obj_set_style_shadow_width(obj, 0, 0);
	lv_obj_set_style_pad_hor(obj, t->space_lg, 0);
	lv_obj_set_style_pad_ver(obj, t->space_sm, 0);
	lv_obj_set_style_text_color(obj,
				    active ? best_on_color(bg_hex) : lv_color_hex(t->text_primary),
				    0);
}

void discui_opensky_style_header(lv_obj_t *obj)
{
	const struct sor_theme_tokens *t;

	if (!obj)
		return;
	t = discui_opensky_tokens();

	lv_obj_set_style_text_color(obj, lv_color_hex(t->text_primary), 0);
	lv_obj_set_style_text_align(obj, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(obj, 0, 0);
	lv_obj_set_style_pad_all(obj, 0, 0);
	lv_label_set_long_mode(obj, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
}

void discui_opensky_place_rect(lv_obj_t *obj, struct sor_rect r)
{
	if (!obj || sor_rect_is_empty(r))
		return;
	lv_obj_set_pos(obj, r.x, r.y);
	lv_obj_set_size(obj, r.w, r.h);
}
