/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * LVGL 9.6 adapter for Sorane Next semantic theme tokens, presets,
 * Open Sky styling, and safe-area layout geometry.
 */
#include "theme_opensky.h"
#include "ui.h"
#include "opensky_adaptive.h"
#include "opensky_stats.h"

#include <disc/paths.h>
#include <disc/settings.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static struct sor_theme_tokens active_tokens;
static uint32_t preset_native_accent;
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
	if (base) {
		active_tokens = *base;
		preset_native_accent = base->accent;
	}
	active_ready = true;
}

static lv_color_t best_on_color(uint32_t bg_rgb24)
{
	double c_dark = sor_color_contrast(0x082E51U, bg_rgb24);
	double c_light = sor_color_contrast(0xFFFFFFU, bg_rgb24);

	return c_dark >= c_light ? lv_color_hex(0x082E51U) : lv_color_hex(0xFFFFFFU);
}

bool discui_theme_apply_id(const char *id, int accent_idx)
{
	const struct sor_theme_tokens *base;
	struct sor_theme_tokens file_tokens;
	char path[1024], err[128], norm[64];
	bool ok = true;
	bool automatic = id && !strcmp(id, "opensky");
	bool sky = automatic || (id && (!strcmp(id, "opensky-light") || !strcmp(id, "opensky-dark")));
	int sky_hour = 12;

	base = NULL;
	if (sky) {
		time_t now = time(NULL);
		struct tm *tm = localtime(&now);
		if (tm && tm->tm_year + 1900 >= 2024)
			sky_hour = tm->tm_hour;
	}
	if (automatic) {
		id = (sky_hour < 6 || sky_hour >= 18) ?
			"opensky-dark" : "opensky-light";
	}
	if (id && !strncmp(id, "sd:", 3)) {
		if (set_normalize(set_lookup("ui.theme"), id, norm, sizeof(norm)))
			snprintf(err, sizeof(err), "invalid theme identifier");
		else if (snprintf(path, sizeof(path), "%s/.discfw/themes/%s.theme", disc_music_root(), id + 3) >= (int)sizeof(path))
			snprintf(err, sizeof(err), "theme path too long");
		else if (sor_theme_file_load(path, &file_tokens, err, sizeof(err))) {
			file_tokens.id = "sd";
			base = &file_tokens;
		}
		if (!base)
			fprintf(stderr, "Theme %s: %s; using discFW Dark\n", id, err);
	} else
		base = (id && id[0]) ? sor_theme_preset_find(id) : NULL;
	if (!base) {
		if (id && id[0])
			ok = false;
		base = sor_theme_preset_find("discfw-dark");
	}
	if (!base)
		return false;

	active_tokens = *base;
	if (sky) {
		static const uint32_t top[2][4] = {
			{ 0xF8C9A4, 0xB4DFF4, 0xDAC3CB, 0xB4C9DE },
			{ 0x58445B, 0x16395D, 0x44305C, 0x091932 },
		};
		static const uint32_t bottom[2][4] = {
			{ 0xFFF1DC, 0xF3FAFF, 0xF2C4A9, 0xD6E8F1 },
			{ 0x6B4A50, 0x275175, 0x69435F, 0x193C59 },
		};
		int phase = sky_hour < 6 ? 3 : sky_hour < 9 ? 0 : sky_hour < 18 ? 1 : sky_hour < 21 ? 2 : 3;
		int dark = active_tokens.is_dark ? 1 : 0;
		active_tokens.bg_grad_top = top[dark][phase];
		active_tokens.bg = bottom[dark][phase];
		active_tokens.text_muted = active_tokens.text_primary;
		active_tokens.text_faint = active_tokens.text_primary;
		active_tokens.accent = dark ? 0xBCF5FF : 0x064568;
		active_tokens.danger = dark ? 0xFFD5D1 : 0x85000B;
		active_tokens.warning = dark ? 0xFFF1AD : 0x6C3100;
		active_tokens.ok = dark ? 0xBCF5C8 : 0x1B5630;
	}
	preset_native_accent = active_tokens.accent;
	active_ready = true;
	if (ui_theme_is_opensky())
		opensky_stats_init();

	if (accent_idx >= 0) {
		if (!active_tokens.allow_accent_override ||
		    !sor_theme_apply_accent_index(&active_tokens, accent_idx))
			ok = false;
		if (sky && ok) {
			static const uint32_t backgrounds[2][8] = {
				{ 0xF8C9A4, 0xFFF1DC, 0xB4DFF4, 0xF3FAFF,
				  0xDAC3CB, 0xF2C4A9, 0xB4C9DE, 0xD6E8F1 },
				{ 0x58445B, 0x6B4A50, 0x16395D, 0x275175,
				  0x44305C, 0x69435F, 0x091932, 0x193C59 },
			};
			int family = active_tokens.is_dark ? 1 : 0;
			for (int i = 0; i < 8; i++) {
				if (sor_color_contrast(active_tokens.accent, backgrounds[family][i]) < 4.5) {
					sor_theme_apply_accent(&active_tokens, preset_native_accent);
					break;
				}
			}
		}
	}
	return ok;
}

bool discui_opensky_apply(enum sor_theme_id id, int accent_idx)
{
	const char *name = theme_id_name(id);
	return discui_theme_apply_id(name, accent_idx);
}

const struct sor_theme_tokens *discui_opensky_tokens(void)
{
	ensure_initialized();
	return &active_tokens;
}

lv_color_t ui_color_bg(void)
{
	return lv_color_hex(discui_opensky_tokens()->bg);
}

lv_color_t ui_color_bg_top(void)
{
	return lv_color_hex(discui_opensky_tokens()->bg_grad_top);
}

lv_color_t ui_color_surface(void)
{
	return lv_color_hex(discui_opensky_tokens()->surface);
}

lv_color_t ui_color_raised(void)
{
	return lv_color_hex(discui_opensky_tokens()->surface_alt);
}

lv_color_t ui_color_border(void)
{
	return lv_color_hex(discui_opensky_tokens()->border);
}

lv_color_t ui_color_text(void)
{
	return lv_color_hex(discui_opensky_tokens()->text_primary);
}

lv_color_t ui_color_muted(void)
{
	return lv_color_hex(discui_opensky_tokens()->text_muted);
}

lv_color_t ui_color_faint(void)
{
	return lv_color_hex(discui_opensky_tokens()->text_faint);
}

lv_color_t ui_color_accent(void)
{
	return lv_color_hex(discui_opensky_tokens()->accent);
}

lv_color_t ui_color_accent_soft(void)
{
	return lv_color_hex(discui_opensky_tokens()->accent_soft);
}

lv_color_t ui_color_on_accent(void)
{
	if (ui_theme_is_default())
		return lv_color_black();
	return lv_color_hex(discui_opensky_tokens()->on_accent);
}

lv_color_t ui_color_danger(void)
{
	return lv_color_hex(discui_opensky_tokens()->danger);
}

lv_color_t ui_color_warning(void)
{
	return lv_color_hex(discui_opensky_tokens()->warning);
}

lv_color_t ui_color_ok(void)
{
	return lv_color_hex(discui_opensky_tokens()->ok);
}

lv_color_t ui_color_theme_accent(void)
{
	ensure_initialized();
	return lv_color_hex(preset_native_accent);
}

lv_color_t ui_color_or(uint32_t stock, lv_color_t themed)
{
	return ui_theme_is_default() ? lv_color_hex(stock) : themed;
}

lv_color_t ui_color_header_text(void)
{
	const struct sor_theme_tokens *t = discui_opensky_tokens();

	/* Open Sky Light has a vivid blue gradient top; keep header crisp against it. */
	if (t->bg_grad_top != t->bg && !t->is_dark)
		return best_on_color(t->bg_grad_top);
	return lv_color_hex(t->text_primary);
}

lv_color_t ui_color_icon_folder(void)
{
	return discui_opensky_tokens()->is_dark ? lv_color_hex(0x62A0EA) : lv_color_hex(0x1D5FB8);
}

lv_color_t ui_color_icon_song(void)
{
	const struct sor_theme_tokens *t = discui_opensky_tokens();
	return t->is_dark ? lv_color_hex(0x9A9A9A) : lv_color_hex(t->text_muted);
}

lv_color_t ui_color_icon_playlist(void)
{
	return discui_opensky_tokens()->is_dark ? lv_color_hex(0xF5C04A) : lv_color_hex(0xB87A00);
}

bool ui_theme_is_dark(void)
{
	return discui_opensky_tokens()->is_dark;
}

bool ui_theme_has_grad(void)
{
	const struct sor_theme_tokens *t = discui_opensky_tokens();
	return t->bg_grad_top != t->bg;
}

bool ui_theme_is_opensky(void)
{
	const struct sor_theme_tokens *t = discui_opensky_tokens();
	return t->id && strncmp(t->id, "opensky-", 8) == 0;
}

bool discui_opensky_restart_needed(void)
{
	const char *id = set_get("ui.theme");
	time_t now = time(NULL);
	struct tm *tm = localtime(&now);

	if (!id || strcmp(id, "opensky") || !tm || tm->tm_year + 1900 < 2024)
		return false;
	return (tm->tm_hour < 6 || tm->tm_hour >= 18) != ui_theme_is_dark();
}

bool ui_theme_is_default(void)
{
	const struct sor_theme_tokens *t = discui_opensky_tokens();
	return t->id && strcmp(t->id, "discfw-dark") == 0;
}

void ui_apply_bg(lv_obj_t *obj)
{
	const struct sor_theme_tokens *t;

	if (!obj)
		return;
	t = discui_opensky_tokens();
	lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
	if (ui_theme_is_opensky() && t->bg_grad_top != t->bg) {
		lv_color_t top = lv_color_hex(t->bg_grad_top), bot = lv_color_hex(t->bg);

		opensky_adaptive_apply(&top, NULL, &bot);
		if ((lv_color_to_u32(top) & 0xffffffu) != t->bg_grad_top ||
		    (lv_color_to_u32(bot) & 0xffffffu) != t->bg) {
			lv_obj_set_style_bg_image_src(obj, NULL, 0);
			lv_obj_set_style_bg_color(obj, top, 0);
			lv_obj_set_style_bg_grad_color(obj, bot, 0);
			lv_obj_set_style_bg_grad_dir(obj, LV_GRAD_DIR_VER, 0);
			lv_obj_set_style_text_color(obj, lv_color_hex(t->text_primary), 0);
			return;
		}
	}
	if (t->bg_grad_top != t->bg) {
		const lv_image_dsc_t *grad = opensky_grad_image(t->bg_grad_top, t->bg);

		lv_obj_set_style_bg_color(obj, lv_color_hex(t->bg_grad_top), 0);
		lv_obj_set_style_bg_grad_dir(obj, LV_GRAD_DIR_NONE, 0);
		lv_obj_set_style_bg_image_src(obj, grad, 0);
		lv_obj_set_style_bg_image_opa(obj, grad ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
	} else {
		lv_obj_set_style_bg_image_src(obj, NULL, 0);
		lv_obj_set_style_bg_color(obj, lv_color_hex(t->bg), 0);
		lv_obj_set_style_bg_grad_dir(obj, LV_GRAD_DIR_NONE, 0);
	}
	/* The stock theme keeps LVGL's own text colour. */
	if (!ui_theme_is_default())
		lv_obj_set_style_text_color(obj, lv_color_hex(t->text_primary), 0);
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
	lv_obj_set_style_border_opa(obj, t->bg_grad_top != t->bg ? LV_OPA_40 : LV_OPA_COVER, 0);
	lv_obj_set_style_shadow_width(obj, 0, 0);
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

void discui_opensky_style_glass_card(lv_obj_t *obj, int radius)
{
	bool dark;

	if (!obj)
		return;
	dark = ui_theme_is_dark();
	lv_obj_set_style_bg_color(obj, dark ? ui_color_sky_frame() : ui_color_surface(), 0);
	lv_obj_set_style_bg_opa(obj, dark ? 38 : LV_OPA_80, 0);
	lv_obj_set_style_radius(obj, radius, 0);
	lv_obj_set_style_border_width(obj, 1, 0);
	lv_obj_set_style_border_color(obj, dark ? ui_color_sky_frame() : ui_color_border(), 0);
	lv_obj_set_style_border_opa(obj, dark ? LV_OPA_20 : LV_OPA_50, 0);
	lv_obj_set_style_shadow_width(obj, 0, 0);
}

void discui_opensky_style_dialog_btn(lv_obj_t *btn, bool primary)
{
	lv_obj_t *lbl;
	bool dark;

	if (!btn)
		return;
	lbl = lv_obj_get_child_count(btn) > 0 ? lv_obj_get_child(btn, 0) : NULL;
	dark = ui_theme_is_dark();
	lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_shadow_width(btn, 0, 0);
	if (primary) {
		lv_obj_set_style_bg_color(btn, ui_color_accent(), 0);
		lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
		lv_obj_set_style_border_width(btn, 0, 0);
		if (lbl)
			lv_obj_set_style_text_color(lbl, ui_color_on_accent(), 0);
	} else {
		lv_obj_set_style_bg_color(btn, dark ? ui_color_sky_frame() : ui_color_surface(), 0);
		lv_obj_set_style_bg_opa(btn, dark ? 40 : LV_OPA_80, 0);
		lv_obj_set_style_border_width(btn, 1, 0);
		lv_obj_set_style_border_color(btn, dark ? ui_color_sky_frame() : ui_color_border(), 0);
		lv_obj_set_style_border_opa(btn, dark ? LV_OPA_30 : LV_OPA_60, 0);
		lv_obj_set_style_bg_color(btn, ui_color_accent(), LV_STATE_PRESSED);
		lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_STATE_PRESSED);
		if (lbl) {
			lv_obj_set_style_text_color(lbl, ui_color_text(), 0);
			lv_obj_set_style_text_color(lbl, ui_color_on_accent(), LV_STATE_PRESSED);
		}
	}
}

void discui_opensky_style_vlist_header(lv_obj_t *obj, bool with_divider)
{
	bool dark;

	if (!obj)
		return;
	dark = ui_theme_is_dark();
	lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
	lv_obj_set_style_radius(obj, 0, 0);
	lv_obj_set_style_shadow_width(obj, 0, 0);
	if (with_divider) {
		lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_BOTTOM, 0);
		lv_obj_set_style_border_width(obj, 1, 0);
		lv_obj_set_style_border_color(obj, dark ? ui_color_sky_frame() : ui_color_text(), 0);
		lv_obj_set_style_border_opa(obj, dark ? 48 : 34, 0);
	} else {
		lv_obj_set_style_border_width(obj, 0, 0);
	}
}

static void opensky_kb_draw_ok(lv_event_t *e)
{
	lv_draw_task_t *task = lv_event_get_draw_task(e);
	lv_draw_dsc_base_t *base = lv_draw_task_get_draw_dsc(task);
	lv_obj_t *kb = lv_event_get_target_obj(e);
	const char *txt;

	if (base->part != LV_PART_ITEMS)
		return;
	txt = lv_buttonmatrix_get_button_text(kb, base->id1);
	if (!txt || strcmp(txt, LV_SYMBOL_OK) != 0)
		return;
	if (lv_draw_task_get_type(task) == LV_DRAW_TASK_TYPE_FILL) {
		lv_draw_fill_dsc_t *fill = lv_draw_task_get_draw_dsc(task);
		fill->color = ui_color_accent();
		fill->opa = LV_OPA_COVER;
	} else if (lv_draw_task_get_type(task) == LV_DRAW_TASK_TYPE_BORDER) {
		lv_draw_border_dsc_t *border = lv_draw_task_get_draw_dsc(task);
		border->opa = LV_OPA_TRANSP;
	} else if (lv_draw_task_get_type(task) == LV_DRAW_TASK_TYPE_LABEL) {
		lv_draw_label_dsc_t *lbl = lv_draw_task_get_draw_dsc(task);
		lbl->color = ui_color_on_accent();
	}
}

void discui_opensky_style_text_input(lv_obj_t *ta, lv_obj_t *kb)
{
	bool dark = ui_theme_is_dark();

	if (ta) {
		lv_obj_set_style_radius(ta, 16, 0);
		lv_obj_set_style_pad_hor(ta, 14, 0);
		lv_obj_set_style_shadow_width(ta, 0, 0);
		lv_obj_set_style_bg_color(ta, dark ? ui_color_sky_frame() : ui_color_surface(), 0);
		lv_obj_set_style_bg_opa(ta, dark ? 40 : LV_OPA_80, 0);
		lv_obj_set_style_text_color(ta, ui_color_text(), 0);
		lv_obj_set_style_border_width(ta, 1, 0);
		lv_obj_set_style_border_color(ta, dark ? ui_color_sky_frame() : ui_color_border(), 0);
		lv_obj_set_style_border_opa(ta, dark ? LV_OPA_30 : LV_OPA_60, 0);
		lv_obj_set_style_border_color(ta, ui_color_accent(), LV_PART_CURSOR | LV_STATE_FOCUSED);
	}
	if (kb) {
		lv_obj_set_style_radius(kb, 10, LV_PART_ITEMS);
		lv_obj_set_style_shadow_width(kb, 0, LV_PART_ITEMS);
		lv_obj_set_style_bg_color(kb, dark ? ui_color_sky_frame() : ui_color_surface(), LV_PART_ITEMS);
		lv_obj_set_style_bg_opa(kb, dark ? 42 : LV_OPA_80, LV_PART_ITEMS);
		lv_obj_set_style_text_color(kb, ui_color_text(), LV_PART_ITEMS);
		lv_obj_set_style_border_width(kb, 1, LV_PART_ITEMS);
		lv_obj_set_style_border_color(kb, dark ? ui_color_sky_frame() : ui_color_border(), LV_PART_ITEMS);
		lv_obj_set_style_border_opa(kb, dark ? LV_OPA_20 : LV_OPA_50, LV_PART_ITEMS);
		lv_obj_set_style_bg_color(kb, dark ? ui_color_sky_frame() : ui_color_accent_soft(),
					  LV_PART_ITEMS | LV_STATE_CHECKED);
		lv_obj_set_style_bg_opa(kb, dark ? 72 : LV_OPA_90, LV_PART_ITEMS | LV_STATE_CHECKED);
		lv_obj_set_style_text_color(kb, dark ? ui_color_text() : ui_color_accent(),
					    LV_PART_ITEMS | LV_STATE_CHECKED);
		lv_obj_set_style_border_color(kb, dark ? ui_color_sky_frame() : ui_color_border(),
					      LV_PART_ITEMS | LV_STATE_CHECKED);
		lv_obj_set_style_border_opa(kb, dark ? LV_OPA_30 : LV_OPA_70, LV_PART_ITEMS | LV_STATE_CHECKED);
		lv_obj_set_style_bg_color(kb, ui_color_accent(), LV_PART_ITEMS | LV_STATE_PRESSED);
		lv_obj_set_style_bg_opa(kb, LV_OPA_COVER, LV_PART_ITEMS | LV_STATE_PRESSED);
		lv_obj_set_style_text_color(kb, ui_color_on_accent(), LV_PART_ITEMS | LV_STATE_PRESSED);
		lv_obj_set_send_draw_task_events(kb, true);
		lv_obj_add_event_cb(kb, opensky_kb_draw_ok, LV_EVENT_DRAW_TASK_ADDED, NULL);
	}
}

void discui_opensky_style_header(lv_obj_t *obj)
{
	const struct sor_theme_tokens *t;

	if (!obj)
		return;
	t = discui_opensky_tokens();

	lv_obj_set_style_text_color(obj, ui_color_header_text(), 0);
	lv_obj_set_style_text_align(obj, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(obj, 0, 0);
	lv_obj_set_style_pad_all(obj, 0, 0);
	lv_label_set_long_mode(obj, ui_marquee_mode(false));
	(void)t;
}

void discui_opensky_place_rect(lv_obj_t *obj, struct sor_rect r)
{
	if (!obj || sor_rect_is_empty(r))
		return;
	lv_obj_set_pos(obj, r.x, r.y);
	lv_obj_set_size(obj, r.w, r.h);
}
