/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "usbdac_view.h"
#include "lang.h"
#include "ui.h"

#include <disc/settings.h>
#include <stdio.h>
#include <string.h>

/*
 * Filter order and IDs match src/common/settings_schema.c ("audio.filter").
 * Applying changes goes through sysc_set("audio.filter", id) -> discsys ->
 * discd reload, never touching /dev/cs43131* directly.
 */
struct dac_filter_item {
	const char *id;
	const char *short_label;
	const char *full_label;
};

static const struct dac_filter_item DAC_FILTERS[] = {
	{ "fast_ll",  "Fast LL",  "Fast, low latency" },
	{ "slow_ll",  "Slow LL",  "Slow, low latency" },
	{ "slow_pc",  "Slow PC",  "Slow, phase comp." },
	{ "fast_pc",  "Fast PC",  "Fast, phase comp." },
	{ "nos",      "NOS",      "Non-oversampling" },
	{ "wideband", "Wideband", "Wideband flat" },
};
#define N_DAC_FILTERS ((int)(sizeof(DAC_FILTERS) / sizeof(DAC_FILTERS[0])))

static struct {
	lv_obj_t *scr;
	lv_obj_t *vol_arc;
	lv_obj_t *status_dot;
	lv_obj_t *rate_num;
	lv_obj_t *rate_unit;
	lv_obj_t *badge_pill;
	lv_obj_t *badge_lbl;
	lv_obj_t *node_usb;
	lv_obj_t *node_usb_lbl;
	lv_obj_t *arrow_dac;
	lv_obj_t *node_dac;
	lv_obj_t *node_dac_lbl;
	lv_obj_t *node_out;
	lv_obj_t *node_out_lbl;
	lv_obj_t *filter_btn;
	lv_obj_t *filter_lbl;
	lv_obj_t *vol_row;
	lv_obj_t *vol_slider;
	lv_obj_t *vol_lbl;
	lv_obj_t *spdif_lbl;

	bool ready;
	int last_rate;
	int last_jack;
	int last_filter;
	int last_vol;
	bool last_usb;
	bool last_spdif;
	bool last_always;
} u;

static int filter_index(const char *id)
{
	if (!id || !id[0])
		return -1;
	for (int i = 0; i < N_DAC_FILTERS; i++)
		if (!strcmp(DAC_FILTERS[i].id, id))
			return i;
	return -1;
}

static void format_rate_num(char *buf, size_t len, int hz)
{
	if (hz % 1000)
		snprintf(buf, len, "%d.%d", hz / 1000, (hz % 1000) / 100);
	else
		snprintf(buf, len, "%d", hz / 1000);
}

/*
 * Frosted glass / OLED card surface tuned for >= 4.5:1 WCAG AA contrast:
 * - Open Sky Light: white @ LV_OPA_70 over sky (>= 8.79:1 accent, >= 11.91:1 text).
 * - Open Sky Dark:  surface #103C60 @ 96 over dusk/dawn (>= 7.78:1 accent, >= 8.75:1 text).
 * - discfw-dark:    #121212 flat OLED card with hairline (#2E2E2E) (>= 5.10:1 Teal, >= 18.73:1 white).
 */
static void style_surface(lv_obj_t *o, int radius, bool accent_border)
{
	bool sky = ui_theme_is_opensky();
	bool dark = ui_theme_is_dark();

	if (sky && !dark) {
		lv_obj_set_style_bg_color(o, ui_color_surface(), 0);
		lv_obj_set_style_bg_opa(o, LV_OPA_70, 0);
		lv_obj_set_style_border_color(o, accent_border ? app.accent : ui_color_border(), 0);
		lv_obj_set_style_border_opa(o, accent_border ? LV_OPA_90 : LV_OPA_50, 0);
	} else if (sky) {
		lv_obj_set_style_bg_color(o, ui_color_surface(), 0);
		lv_obj_set_style_bg_opa(o, 96, 0);
		lv_obj_set_style_border_color(o, accent_border ? app.accent : ui_color_sky_frame(), 0);
		lv_obj_set_style_border_opa(o, accent_border ? LV_OPA_80 : LV_OPA_20, 0);
	} else {
		lv_obj_set_style_bg_color(o, lv_color_hex(0x121212), 0);
		lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
		lv_obj_set_style_border_color(o, accent_border ? app.accent : lv_color_hex(0x303030), 0);
		lv_obj_set_style_border_opa(o, LV_OPA_COVER, 0);
	}
	lv_obj_set_style_radius(o, radius, 0);
	lv_obj_set_style_border_width(o, 1, 0);
	lv_obj_set_style_shadow_width(o, 0, 0);
}

static void style_path_node(lv_obj_t *pill, lv_obj_t *lbl, bool active, bool accent_text)
{
	lv_color_t fg;

	style_surface(pill, LV_RADIUS_CIRCLE, active);
	if (!active)
		fg = ui_theme_is_opensky() ? ui_color_text() : ui_color_or(0x9A9A9A, ui_color_muted());
	else if (accent_text)
		fg = app.accent;
	else
		fg = ui_color_text();
	lv_obj_set_style_text_color(lbl, fg, 0);
}

static void style_slider(lv_obj_t *s, int width)
{
	bool sky = ui_theme_is_opensky();
	bool dark = ui_theme_is_dark();

	lv_obj_set_size(s, width, 8);
	lv_obj_set_ext_click_area(s, 10);
	lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, LV_PART_MAIN);
	if (sky && dark) {
		lv_obj_set_style_bg_color(s, ui_color_sky_frame(), LV_PART_MAIN);
		lv_obj_set_style_bg_opa(s, 40, LV_PART_MAIN);
	} else if (sky) {
		lv_obj_set_style_bg_color(s, ui_color_border(), LV_PART_MAIN);
		lv_obj_set_style_bg_opa(s, LV_OPA_60, LV_PART_MAIN);
	} else {
		lv_obj_set_style_bg_color(s, lv_color_hex(0x262626), LV_PART_MAIN);
		lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
	}
	lv_obj_set_style_bg_color(s, app.accent, LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(s, app.accent, LV_PART_KNOB);
	lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_KNOB);
	lv_obj_set_style_border_width(s, sky && !dark ? 2 : 0, LV_PART_KNOB);
	lv_obj_set_style_border_color(s, ui_color_surface(), LV_PART_KNOB);
	lv_obj_set_style_pad_all(s, 5, LV_PART_KNOB);
}

static lv_obj_t *make_path_pill(lv_obj_t *parent, const char *text, lv_obj_t **lbl_out)
{
	lv_obj_t *p = lv_obj_create(parent), *l;

	lv_obj_remove_style_all(p);
	lv_obj_set_size(p, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_style_pad_hor(p, 9, 0);
	lv_obj_set_style_pad_ver(p, 4, 0);
	lv_obj_set_clickable(p, false);
	lv_obj_set_scrollable(p, false);
	style_surface(p, LV_RADIUS_CIRCLE, false);
	l = ui_label(p, app.font.s, text);
	lv_obj_set_style_text_color(l, ui_color_text(), 0);
	lv_obj_center(l);
	if (lbl_out)
		*lbl_out = l;
	return p;
}

static lv_obj_t *make_arrow(lv_obj_t *parent)
{
	lv_obj_t *l = ui_label(parent, app.font.s, LV_SYMBOL_RIGHT);

	lv_obj_set_style_text_color(l, ui_theme_is_opensky() ? ui_color_text() : ui_color_or(0x9A9A9A, ui_color_muted()), 0);
	return l;
}

static void on_destroy(lv_event_t *e)
{
	(void)e;
	memset(&u, 0, sizeof(u));
}

static void on_filter_tap(lv_event_t *e)
{
	int cur, next;
	char msg[96];

	(void)e;
	if (set_get_bool("audio.spdif"))
		return;
	cur = filter_index(set_get("audio.filter"));
	next = (cur < 0) ? 0 : (cur + 1) % N_DAC_FILTERS;
	sysc_set("audio.filter", DAC_FILTERS[next].id);
	if (app.sys.connected) {
		snprintf(msg, sizeof(msg), tr("DAC filter: %s"), tr(DAC_FILTERS[next].full_label));
		ui_toast(msg);
	}
}

void usbdac_view_refresh(void)
{
	int r, jack, fidx, vol;
	bool usb, spdif, always, streaming;
	char buf[48], badge[64];

	if (!u.scr)
		return;

	r = app.sys.uac_rate;
	usb = app.sys.usb;
	spdif = set_get_bool("audio.spdif");
	jack = app.sys.jack == 44 ? 44 : 35;
	fidx = filter_index(set_get("audio.filter"));
	vol = app.sys.volume;
	if (vol < 0)
		vol = 0;
	else if (vol > 100)
		vol = 100;
	always = app.sys.mode_always;
	streaming = r > 0;

	/* Header dot + Hero readout + Badge */
	if (!u.ready || r != u.last_rate || usb != u.last_usb || always != u.last_always) {
		lv_color_t dot_c;
		const char *base_badge;

		if (streaming) {
			dot_c = ui_color_ok();
			format_rate_num(buf, sizeof(buf), r);
			lv_obj_set_style_text_font(u.rate_num, app.font.big, 0);
			lv_label_set_text(u.rate_num, buf);
			lv_obj_set_hidden(u.rate_unit, false);
			base_badge = "USB Audio";
		} else if (usb) {
			dot_c = ui_color_warning();
			lv_obj_set_style_text_font(u.rate_num, app.font.l, 0);
			lv_label_set_text(u.rate_num, tr("Standby"));
			lv_obj_set_hidden(u.rate_unit, true);
			base_badge = always ? "Waiting" : "Waiting for host";
		} else {
			dot_c = ui_theme_is_opensky() ? ui_color_border() : lv_color_hex(0x6A6A6A);
			lv_obj_set_style_text_font(u.rate_num, app.font.l, 0);
			lv_label_set_text(u.rate_num, tr("No USB"));
			lv_obj_set_hidden(u.rate_unit, true);
			base_badge = always ? "Plug in" : "Plug into a computer";
		}
		lv_obj_set_style_bg_color(u.status_dot, dot_c, 0);
		if (always)
			snprintf(badge, sizeof(badge), "%s · %s", tr(base_badge), tr("Always on"));
		else
			snprintf(badge, sizeof(badge), "%s", tr(base_badge));
		lv_label_set_text(u.badge_lbl, badge);
		style_surface(u.badge_pill, LV_RADIUS_CIRCLE, streaming);
		lv_obj_set_style_text_color(u.badge_lbl, streaming ? app.accent : ui_color_text(), 0);
	}

	/* Signal-path strip: honest USB -> CS43131 -> 3.5mm/4.4mm or USB -> S/PDIF */
	if (!u.ready || r != u.last_rate || usb != u.last_usb || spdif != u.last_spdif || jack != u.last_jack) {
		style_path_node(u.node_usb, u.node_usb_lbl, usb || streaming, false);
		lv_obj_set_hidden(u.arrow_dac, spdif);
		lv_obj_set_hidden(u.node_dac, spdif);
		if (!spdif)
			style_path_node(u.node_dac, u.node_dac_lbl, streaming, false);
		lv_label_set_text(u.node_out_lbl, spdif ? tr("S/PDIF") : jack == 44 ? "4.4mm" : "3.5mm");
		style_path_node(u.node_out, u.node_out_lbl, streaming || spdif, true);
	}

	/* DAC filter pill: interactive in analog mode, honestly bypassed on S/PDIF */
	if (!u.ready || spdif != u.last_spdif || fidx != u.last_filter) {
		if (spdif) {
			snprintf(buf, sizeof(buf), tr("Filter · %s"), tr("Bypassed"));
			lv_obj_set_clickable(u.filter_btn, false);
			style_surface(u.filter_btn, LV_RADIUS_CIRCLE, false);
			lv_obj_set_style_text_color(u.filter_lbl, ui_theme_is_opensky() ? ui_color_text() : ui_color_or(0x9A9A9A, ui_color_muted()), 0);
		} else {
			const char *fname = fidx >= 0 ? DAC_FILTERS[fidx].short_label : "Unknown";
			snprintf(buf, sizeof(buf), tr("Filter · %s"), tr(fname));
			lv_obj_set_clickable(u.filter_btn, true);
			style_surface(u.filter_btn, LV_RADIUS_CIRCLE, fidx >= 0);
			lv_obj_set_style_text_color(u.filter_lbl, fidx >= 0 ? app.accent : ui_color_text(), 0);
		}
		lv_label_set_text(u.filter_lbl, buf);
	}

	/* Volume arc, slider, and numeric readout (fixed-level on S/PDIF) */
	if (!u.ready || spdif != u.last_spdif || vol != u.last_vol) {
		lv_obj_set_hidden(u.vol_row, spdif);
		lv_obj_set_hidden(u.spdif_lbl, !spdif);
		if (spdif) {
			lv_arc_set_value(u.vol_arc, 0);
			lv_obj_set_style_arc_opa(u.vol_arc, LV_OPA_TRANSP, LV_PART_INDICATOR);
		} else {
			lv_obj_set_style_arc_opa(u.vol_arc, LV_OPA_COVER, LV_PART_INDICATOR);
			lv_arc_set_value(u.vol_arc, vol);
			if (!lv_obj_has_state(u.vol_slider, LV_STATE_PRESSED))
				lv_slider_set_value(u.vol_slider, vol, LV_ANIM_OFF);
			snprintf(buf, sizeof(buf), "%d%%", vol);
			lv_label_set_text(u.vol_lbl, buf);
		}
	}

	u.ready = true;
	u.last_rate = r;
	u.last_usb = usb;
	u.last_spdif = spdif;
	u.last_jack = jack;
	u.last_filter = fidx;
	u.last_vol = vol;
	u.last_always = always;
}

lv_obj_t *usbdac_view_create(lv_obj_t *scr, lv_event_cb_t on_leave, lv_event_cb_t on_vol)
{
	lv_obj_t *inner_ring, *hdr, *hdr_lbl, *card, *rate_row, *path_row, *back_btn;
	bool sky = ui_theme_is_opensky();
	bool dark = ui_theme_is_dark();

	memset(&u, 0, sizeof(u));
	u.scr = scr;
	lv_obj_add_event_cb(scr, on_destroy, LV_EVENT_DELETE, NULL);

	/* Subtle inner concentric instrument ring (non-interactive). */
	inner_ring = lv_obj_create(scr);
	lv_obj_remove_style_all(inner_ring);
	lv_obj_set_size(inner_ring, 308, 308);
	lv_obj_center(inner_ring);
	lv_obj_set_style_radius(inner_ring, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(inner_ring, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(inner_ring, 1, 0);
	if (sky) {
		lv_obj_set_style_border_color(inner_ring, ui_color_sky_frame(), 0);
		lv_obj_set_style_border_opa(inner_ring, dark ? LV_OPA_10 : LV_OPA_40, 0);
	} else {
		lv_obj_set_style_border_color(inner_ring, lv_color_hex(0x1E1E1E), 0);
		lv_obj_set_style_border_opa(inner_ring, LV_OPA_COVER, 0);
	}
	lv_obj_set_clickable(inner_ring, false);
	lv_obj_set_scrollable(inner_ring, false);

	/* 270-degree circular volume arc outside content (135 deg -> 45 deg, bottom open). */
	u.vol_arc = lv_arc_create(scr);
	lv_obj_set_size(u.vol_arc, 344, 344);
	lv_obj_center(u.vol_arc);
	lv_arc_set_rotation(u.vol_arc, 135);
	lv_arc_set_bg_angles(u.vol_arc, 0, 270);
	lv_arc_set_range(u.vol_arc, 0, 100);
	lv_obj_set_style_arc_width(u.vol_arc, sky ? 4 : 5, LV_PART_MAIN);
	lv_obj_set_style_arc_width(u.vol_arc, sky ? 4 : 5, LV_PART_INDICATOR);
	lv_obj_set_style_arc_rounded(u.vol_arc, true, LV_PART_MAIN);
	lv_obj_set_style_arc_rounded(u.vol_arc, true, LV_PART_INDICATOR);
	if (sky && dark) {
		lv_obj_set_style_arc_color(u.vol_arc, ui_color_sky_frame(), LV_PART_MAIN);
		lv_obj_set_style_arc_opa(u.vol_arc, LV_OPA_20, LV_PART_MAIN);
	} else if (sky) {
		lv_obj_set_style_arc_color(u.vol_arc, ui_color_border(), LV_PART_MAIN);
		lv_obj_set_style_arc_opa(u.vol_arc, LV_OPA_70, LV_PART_MAIN);
	} else {
		lv_obj_set_style_arc_color(u.vol_arc, lv_color_hex(0x262626), LV_PART_MAIN);
		lv_obj_set_style_arc_opa(u.vol_arc, LV_OPA_COVER, LV_PART_MAIN);
	}
	lv_obj_set_style_arc_color(u.vol_arc, app.accent, LV_PART_INDICATOR);
	lv_obj_remove_style(u.vol_arc, NULL, LV_PART_KNOB);
	lv_obj_set_clickable(u.vol_arc, false);

	/* Top header: live status dot + USB DAC label. */
	hdr = lv_obj_create(scr);
	lv_obj_remove_style_all(hdr);
	lv_obj_set_size(hdr, LV_SIZE_CONTENT, 22);
	lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(hdr, 6, 0);
	lv_obj_set_clickable(hdr, false);
	lv_obj_set_scrollable(hdr, false);
	lv_obj_align(hdr, LV_ALIGN_TOP_MID, 0, 28);

	u.status_dot = lv_obj_create(hdr);
	lv_obj_remove_style_all(u.status_dot);
	lv_obj_set_size(u.status_dot, 8, 8);
	lv_obj_set_style_radius(u.status_dot, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(u.status_dot, LV_OPA_COVER, 0);
	lv_obj_set_clickable(u.status_dot, false);

	hdr_lbl = ui_label(hdr, app.font.m, tr("USB DAC"));
	lv_obj_set_style_text_color(hdr_lbl, ui_color_text(), 0);

	/* Hero sample-rate & honest state card (216x96 inside arc & bezel). */
	card = lv_obj_create(scr);
	lv_obj_remove_style_all(card);
	lv_obj_set_size(card, 216, 96);
	lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 56);
	style_surface(card, sky ? 22 : 20, false);
	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_row(card, 2, 0);
	lv_obj_set_style_pad_hor(card, 10, 0);
	lv_obj_set_style_pad_ver(card, 6, 0);
	lv_obj_set_clickable(card, false);
	lv_obj_set_scrollable(card, false);

	rate_row = lv_obj_create(card);
	lv_obj_remove_style_all(rate_row);
	lv_obj_set_size(rate_row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(rate_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(rate_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(rate_row, 5, 0);
	lv_obj_set_clickable(rate_row, false);
	lv_obj_set_scrollable(rate_row, false);

	u.rate_num = ui_label(rate_row, app.font.big, "");
	lv_obj_set_style_text_color(u.rate_num, ui_color_text(), 0);

	u.rate_unit = ui_label(rate_row, app.font.m, "kHz");
	lv_obj_set_style_text_color(u.rate_unit, app.accent, 0);
	lv_obj_set_style_pad_bottom(u.rate_unit, 8, 0);

	u.badge_pill = lv_obj_create(card);
	lv_obj_remove_style_all(u.badge_pill);
	lv_obj_set_size(u.badge_pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_style_pad_hor(u.badge_pill, 10, 0);
	lv_obj_set_style_pad_ver(u.badge_pill, 2, 0);
	lv_obj_set_clickable(u.badge_pill, false);
	lv_obj_set_scrollable(u.badge_pill, false);
	style_surface(u.badge_pill, LV_RADIUS_CIRCLE, false);

	u.badge_lbl = ui_label(u.badge_pill, app.font.s, "");
	lv_obj_set_style_text_color(u.badge_lbl, ui_color_text(), 0);

	/* Signal-path pill strip: USB > CS43131 > 3.5mm/4.4mm (or USB > S/PDIF). */
	path_row = lv_obj_create(scr);
	lv_obj_remove_style_all(path_row);
	lv_obj_set_size(path_row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(path_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(path_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(path_row, 4, 0);
	lv_obj_set_clickable(path_row, false);
	lv_obj_set_scrollable(path_row, false);
	lv_obj_align(path_row, LV_ALIGN_TOP_MID, 0, 160);

	u.node_usb = make_path_pill(path_row, "USB", &u.node_usb_lbl);
	u.arrow_dac = make_arrow(path_row);
	u.node_dac = make_path_pill(path_row, "CS43131", &u.node_dac_lbl);
	make_arrow(path_row);
	u.node_out = make_path_pill(path_row, "3.5mm", &u.node_out_lbl);

	/* Interactive DAC filter pill (cycles audio.filter via sysc; bypassed on S/PDIF). */
	u.filter_btn = lv_button_create(scr);
	lv_obj_remove_style_all(u.filter_btn);
	lv_obj_set_size(u.filter_btn, LV_SIZE_CONTENT, 34);
	lv_obj_set_style_pad_hor(u.filter_btn, 16, 0);
	lv_obj_set_ext_click_area(u.filter_btn, 6);
	style_surface(u.filter_btn, LV_RADIUS_CIRCLE, true);
	if (sky && dark)
		lv_obj_set_style_bg_opa(u.filter_btn, 136, LV_STATE_PRESSED);
	else if (sky)
		lv_obj_set_style_bg_opa(u.filter_btn, LV_OPA_COVER, LV_STATE_PRESSED);
	else
		lv_obj_set_style_bg_color(u.filter_btn, lv_color_hex(0x161616), LV_STATE_PRESSED);
	lv_obj_align(u.filter_btn, LV_ALIGN_TOP_MID, 0, 198);
	lv_obj_add_event_cb(u.filter_btn, on_filter_tap, LV_EVENT_CLICKED, NULL);

	u.filter_lbl = ui_label(u.filter_btn, app.font.s, "");
	lv_obj_set_style_text_color(u.filter_lbl, app.accent, 0);
	lv_obj_center(u.filter_lbl);

	/* Volume slider + numeric percentage readout. */
	u.vol_row = lv_obj_create(scr);
	lv_obj_remove_style_all(u.vol_row);
	lv_obj_set_size(u.vol_row, 236, 30);
	lv_obj_set_flex_flow(u.vol_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(u.vol_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(u.vol_row, 10, 0);
	lv_obj_set_scrollable(u.vol_row, false);
	lv_obj_align(u.vol_row, LV_ALIGN_TOP_MID, 0, 242);

	u.vol_slider = lv_slider_create(u.vol_row);
	style_slider(u.vol_slider, 170);
	lv_slider_set_range(u.vol_slider, 0, 100);
	if (on_vol)
		lv_obj_add_event_cb(u.vol_slider, on_vol, LV_EVENT_VALUE_CHANGED, NULL);

	u.vol_lbl = ui_label(u.vol_row, app.font.s, "0%");
	lv_obj_set_width(u.vol_lbl, 52);
	lv_obj_set_style_text_align(u.vol_lbl, LV_TEXT_ALIGN_RIGHT, 0);
	lv_obj_set_style_text_color(u.vol_lbl, ui_color_text(), 0);

	/* Fixed-level indicator shown instead of slider when S/PDIF is active. */
	u.spdif_lbl = ui_label(scr, app.font.s, tr("S/PDIF · Fixed level"));
	lv_obj_set_style_text_color(u.spdif_lbl, ui_color_text(), 0);
	lv_obj_align(u.spdif_lbl, LV_ALIGN_TOP_MID, 0, 248);
	lv_obj_set_hidden(u.spdif_lbl, true);

	/* Clean Back to player button sitting inside the open bottom arc gap. */
	back_btn = ui_text_button(scr, "Back to player", on_leave, NULL);
	lv_obj_set_height(back_btn, 40);
	lv_obj_set_style_pad_hor(back_btn, 20, 0);
	lv_obj_set_style_radius(back_btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_align(back_btn, LV_ALIGN_BOTTOM_MID, 0, -32);

	return u.vol_slider;
}
