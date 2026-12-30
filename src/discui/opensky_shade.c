/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "mpdc.h"
#include "ui.h"
#include "lang.h"

#include <disc/settings.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define OPEN_PX 80
#define BAR_X 56
#define BAR_W 248
#define BAR_H 34
#define ICON_SZ 20
#define ICON_X 12
#define ICON_Y ((BAR_H - ICON_SZ) / 2)
#define BTN_ROW_Y 288

struct icon_bar {
	lv_obj_t *slider;
	lv_obj_t *clip;
	lv_obj_t *fill;
	int min, max;
};

static lv_obj_t *shade, *song, *title, *artist, *play_btn, *play_lbl;
static lv_obj_t *wifi, *bt, *chg, *home_btn, *set_btn, *info;
static struct icon_bar vol_bar, bright_bar;
static bool open_, held;
static int chg_state = -1;

static float clamp01(float v)
{
	return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

static uint8_t aa_alpha(float d)
{
	float t = clamp01((0.75f - d) / 1.5f);
	return (uint8_t)(255.0f * t * t * (3.0f - 2.0f * t) + 0.5f);
}

static float seg_dist(float px, float py, float ax, float ay, float bx, float by)
{
	float vx = bx - ax, vy = by - ay;
	float len2 = vx * vx + vy * vy;
	float t = len2 > 0.0f ? clamp01(((px - ax) * vx + (py - ay) * vy) / len2) : 0.0f;

	return hypotf(px - (ax + t * vx), py - (ay + t * vy));
}

static const lv_image_dsc_t *sun_icon(void)
{
	static uint8_t buf[ICON_SZ * ICON_SZ * 4];
	static lv_image_dsc_t dsc;
	static bool ready;

	if (!ready) {
		for (int py = 0; py < ICON_SZ; py++) {
			float fy = py + 0.5f - 10.0f;
			for (int px = 0; px < ICON_SZ; px++) {
				float fx = px + 0.5f - 10.0f;
				float d = hypotf(fx, fy) - 3.8f;
				uint8_t *p = buf + ((size_t)py * ICON_SZ + px) * 4;

				for (int k = 0; k < 8; k++) {
					float a = k * 0.78539816f;
					float ca = cosf(a), sa = sinf(a);
					float rd = seg_dist(fx, fy, ca * 6.0f, sa * 6.0f, ca * 8.4f, sa * 8.4f) - 0.9f;
					if (rd < d)
						d = rd;
				}
				p[0] = p[1] = p[2] = 255;
				p[3] = aa_alpha(d);
			}
		}
		memset(&dsc, 0, sizeof(dsc));
		dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
		dsc.header.cf = LV_COLOR_FORMAT_ARGB8888;
		dsc.header.w = ICON_SZ;
		dsc.header.h = ICON_SZ;
		dsc.header.stride = ICON_SZ * 4;
		dsc.data_size = sizeof(buf);
		dsc.data = buf;
		ready = true;
	}
	return &dsc;
}

static const lv_image_dsc_t *speaker_icon(void)
{
	static uint8_t buf[ICON_SZ * ICON_SZ * 4];
	static lv_image_dsc_t dsc;
	static bool ready;

	if (!ready) {
		for (int py = 0; py < ICON_SZ; py++) {
			float fy = py + 0.5f;
			for (int px = 0; px < ICON_SZ; px++) {
				float fx = px + 0.5f;
				float d = 1e6f;
				float r, ang;
				uint8_t *p = buf + ((size_t)py * ICON_SZ + px) * 4;

				/* Speaker box (x=2.5..5.8, y=7.4..12.6) */
				float bx = fx < 3.0f ? 3.0f - fx : (fx > 5.8f ? fx - 5.8f : 0.0f);
				float by = fy < 7.4f ? 7.4f - fy : (fy > 12.6f ? fy - 12.6f : 0.0f);
				float db = (bx > 0.0f || by > 0.0f ? hypotf(bx, by) : -fminf(fminf(fx - 3.0f, 5.8f - fx), fminf(fy - 7.4f, 12.6f - fy))) - 0.5f;
				if (db < d)
					d = db;

				/* Speaker cone (x=5.2..10.2) */
				float cx = clamp01((fx - 5.2f) / 5.0f);
				float half_h = 2.6f + cx * 3.4f;
				float cone_y = fabsf(fy - 10.0f) - half_h;
				float cone_x = fx < 5.2f ? 5.2f - fx : (fx > 10.2f ? fx - 10.2f : 0.0f);
				float dc = (cone_x > 0.0f || cone_y > 0.0f) ? hypotf(cone_x, cone_y > 0.0f ? cone_y : 0.0f) : fmaxf(cone_y, fmaxf(5.2f - fx, fx - 10.2f));
				dc -= 0.45f;
				if (dc < d)
					d = dc;

				/* Sound wave arcs centered at (9.8, 10.0), +/- 45 deg */
				r = hypotf(fx - 9.8f, fy - 10.0f);
				ang = fabsf(atan2f(fy - 10.0f, fx - 9.8f));
				for (int w = 0; w < 2; w++) {
					float rad = w ? 6.4f : 3.6f;
					float ca = ang <= 0.78539816f ? ang : 0.78539816f;
					float ax = 9.8f + rad * cosf(ca);
					float ay = 10.0f + (fy >= 10.0f ? rad : -rad) * sinf(ca);
					float dw = ang <= 0.78539816f ? fabsf(r - rad) - 0.75f : hypotf(fx - ax, fy - ay) - 0.75f;
					if (dw < d)
						d = dw;
				}
				p[0] = p[1] = p[2] = 255;
				p[3] = aa_alpha(d);
			}
		}
		memset(&dsc, 0, sizeof(dsc));
		dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
		dsc.header.cf = LV_COLOR_FORMAT_ARGB8888;
		dsc.header.w = ICON_SZ;
		dsc.header.h = ICON_SZ;
		dsc.header.stride = ICON_SZ * 4;
		dsc.data_size = sizeof(buf);
		dsc.data = buf;
		ready = true;
	}
	return &dsc;
}

static void style_glass_circle(lv_obj_t *b, bool active)
{
	bool dark = ui_theme_is_dark();

	if (active) {
		lv_obj_set_style_bg_color(b, app.accent, 0);
		lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
		lv_obj_set_style_border_width(b, 0, 0);
		lv_obj_set_style_text_color(lv_obj_get_child(b, 0), ui_color_on_accent(), 0);
	} else {
		lv_obj_set_style_bg_color(b, dark ? ui_color_sky_frame() : ui_color_surface(), 0);
		lv_obj_set_style_bg_opa(b, dark ? 34 : LV_OPA_70, 0);
		lv_obj_set_style_border_width(b, 1, 0);
		lv_obj_set_style_border_color(b, dark ? ui_color_sky_frame() : ui_color_border(), 0);
		lv_obj_set_style_border_opa(b, dark ? LV_OPA_20 : LV_OPA_40, 0);
		lv_obj_set_style_text_color(lv_obj_get_child(b, 0), ui_color_text(), 0);
	}
}

static void layout_bottom_buttons(bool show_chg)
{
	lv_obj_t *btns[5];
	int n = 0;
	int size = show_chg ? 44 : 48;
	int pitch = show_chg ? 50 : 54;
	int start_cx = SCR_R - ((show_chg ? 4 : 3) * pitch) / 2;

	if (chg_state == (int)show_chg)
		return;
	chg_state = (int)show_chg;
	lv_obj_set_hidden(chg, !show_chg);
	btns[n++] = wifi;
	btns[n++] = bt;
	if (show_chg)
		btns[n++] = chg;
	btns[n++] = home_btn;
	btns[n++] = set_btn;
	for (int i = 0; i < n; i++) {
		int cx = start_cx + i * pitch;
		lv_obj_set_size(btns[i], size, size);
		lv_obj_set_pos(btns[i], cx - size / 2, BTN_ROW_Y - size / 2);
		lv_obj_set_style_text_font(lv_obj_get_child(btns[i], 0), show_chg ? &lv_font_montserrat_16 : &lv_font_montserrat_20, 0);
	}
}

static void bar_sync(struct icon_bar *b, int val)
{
	int span = b->max - b->min;
	int w = span > 0 ? (val - b->min) * BAR_W / span : 0;

	if (w < 0)
		w = 0;
	if (w > BAR_W)
		w = BAR_W;
	lv_obj_set_width(b->clip, w);
	if (w > 0 && w < BAR_H) {
		lv_obj_set_x(b->fill, w - BAR_H);
		lv_obj_set_width(b->fill, BAR_H);
	} else {
		lv_obj_set_x(b->fill, 0);
		lv_obj_set_width(b->fill, w);
	}
}

static void refresh(void)
{
	char line[96];
	lv_label_long_mode_t marquee;
	const char *uri = app.mpd.cur.uri;
	bool has_artist = app.mpd.cur.artist[0] != 0;
	bool show_chg = app.sys.powered && set_get_int("battery.limit") < 100;

	if (!shade || !open_)
		return;
	marquee = ui_marquee_mode(uri[0] != 0);
	if (lv_label_get_long_mode(title) != marquee) {
		lv_label_set_long_mode(title, marquee);
		lv_label_set_long_mode(artist, marquee);
	}
	lv_label_set_text(title, uri[0] ? (app.mpd.cur.title[0] ? app.mpd.cur.title : uri) : tr("Nothing playing"));
	lv_label_set_text(artist, app.mpd.cur.artist);
	lv_obj_set_hidden(artist, !has_artist);
	lv_obj_align(title, has_artist ? LV_ALIGN_TOP_MID : LV_ALIGN_CENTER, 0, has_artist ? 6 : 0);

	lv_label_set_text(play_lbl, app.mpd.state == PS_PLAY ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
	lv_obj_align(play_lbl, LV_ALIGN_CENTER, app.mpd.state == PS_PLAY ? 0 : 2, 0);

	style_glass_circle(wifi, set_get_bool("wifi.enabled"));
	style_glass_circle(bt, set_get_bool("bt.enabled"));
	layout_bottom_buttons(show_chg);
	style_glass_circle(chg, app.bat.skip);

	if (!lv_obj_has_state(vol_bar.slider, LV_STATE_PRESSED)) {
		lv_slider_set_value(vol_bar.slider, app.sys.volume, LV_ANIM_OFF);
		bar_sync(&vol_bar, app.sys.volume);
	}
	if (!lv_obj_has_state(bright_bar.slider, LV_STATE_PRESSED)) {
		int br = set_get_int("ui.brightness");
		lv_slider_set_value(bright_bar.slider, br, LV_ANIM_OFF);
		bar_sync(&bright_bar, br);
	}

	snprintf(line, sizeof(line), "%s%s", app.sys.profile[0] ? tr(profile_label(app.sys.profile)) : "",
		 app.sys.sleep_left ? (app.sys.profile[0] ? "  " LV_SYMBOL_BELL : LV_SYMBOL_BELL " sleep") : "");
	if (app.sys.sleep_left)
		snprintf(line + strlen(line), sizeof(line) - strlen(line), " %d min", (app.sys.sleep_left + 59) / 60);
	lv_label_set_text(info, line);
}

static void on_event(uint32_t evs, void *ctx)
{
	(void)evs;
	(void)ctx;
	refresh();
}

void opensky_shade_close(void)
{
	if (!shade)
		return;
	open_ = false;
	lv_obj_set_hidden(shade, true);
	lv_obj_set_y(shade, -SCR_H);
}

static void show_at(int y)
{
	if (y > 0)
		y = 0;
	lv_obj_set_y(shade, y);
	lv_obj_set_hidden(shade, false);
	lv_obj_move_foreground(shade);
}

void opensky_shade_drag(int dy, bool released)
{
	if (!shade)
		return;
	if (!released) {
		if (!open_) {
			open_ = true;
			refresh();
		}
		show_at(-SCR_H + dy * 2);
		return;
	}
	if (dy >= OPEN_PX) {
		show_at(0);
		refresh();
	} else {
		opensky_shade_close();
	}
}

bool opensky_shade_is_open(void)
{
	return open_;
}

void opensky_shade_lift(int dy, bool released)
{
	if (!shade || !open_)
		return;
	if (!released) {
		lv_obj_set_y(shade, dy < 0 ? dy : 0);
		return;
	}
	if (dy <= -OPEN_PX)
		opensky_shade_close();
	else
		lv_obj_set_y(shade, 0);
}

static void radio_hold(lv_event_t *e)
{
	if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
		held = false;
		return;
	}
	held = true;
	opensky_shade_close();
	nav_open(lv_event_get_current_target_obj(e) == wifi ? &scr_wifi : &scr_bt, NULL);
}

static void ctl(lv_event_t *e)
{
	if (held) {
		held = false;
		return;
	}
	switch ((int)(intptr_t)lv_event_get_user_data(e)) {
	case 0:
		mpdc_prev();
		break;
	case 1:
		mpdc_toggle();
		break;
	case 2:
		mpdc_next();
		break;
	case 3:
		sysc_set("wifi.enabled", set_get_bool("wifi.enabled") ? "0" : "1");
		break;
	case 4:
		sysc_set("bt.enabled", set_get_bool("bt.enabled") ? "0" : "1");
		break;
	case 5:
		sysc_send("charge %s", app.bat.skip ? "limit" : "full");
		break;
	}
}

static void go(lv_event_t *e)
{
	opensky_shade_close();
	nav_open(lv_event_get_user_data(e), NULL);
}

static void vol_changed(lv_event_t *e)
{
	int v = (int)lv_slider_get_value(lv_event_get_target_obj(e));

	bar_sync(&vol_bar, v);
	sysc_send("vol %d", v);
}

static void bright_changed(lv_event_t *e)
{
	int v = (int)lv_slider_get_value(lv_event_get_target_obj(e));

	if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {
		bar_sync(&bright_bar, v);
		return;
	}
	sysc_set_int("ui.brightness", v);
}

static lv_obj_t *circle_button(lv_obj_t *parent, const char *sym, int size, int cx, int cy, bool active, lv_event_cb_t cb, void *arg)
{
	lv_obj_t *b = ui_round_button(parent, sym, size, cb, arg);

	lv_obj_set_pos(b, cx - size / 2, cy - size / 2);
	lv_obj_set_style_text_font(lv_obj_get_child(b, 0), size >= 60 ? app.font.icon : &lv_font_montserrat_20, 0);
	style_glass_circle(b, active);
	return b;
}

static void make_bar(struct icon_bar *b, int y, const lv_image_dsc_t *icon, int min, int max, lv_event_cb_t cb, bool on_release)
{
	bool dark = ui_theme_is_dark();
	lv_obj_t *s = lv_slider_create(shade);
	lv_obj_t *bg_icon, *fg_icon;

	b->slider = s;
	b->min = min;
	b->max = max;
	lv_obj_set_pos(s, BAR_X, y);
	lv_obj_set_size(s, BAR_W, BAR_H);
	lv_obj_set_ext_click_area(s, 4);
	lv_slider_set_range(s, min, max);
	lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, LV_PART_MAIN);
	lv_obj_set_style_pad_all(s, 0, LV_PART_MAIN);
	lv_obj_set_style_bg_color(s, dark ? ui_color_sky_frame() : ui_color_surface(), LV_PART_MAIN);
	lv_obj_set_style_bg_opa(s, dark ? 28 : LV_OPA_60, LV_PART_MAIN);
	lv_obj_set_style_border_width(s, dark ? 0 : 1, LV_PART_MAIN);
	lv_obj_set_style_border_color(s, ui_color_border(), LV_PART_MAIN);
	lv_obj_set_style_border_opa(s, LV_OPA_40, LV_PART_MAIN);
	lv_obj_set_style_clip_corner(s, true, 0);
	lv_obj_set_style_bg_opa(s, LV_OPA_TRANSP, LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(s, LV_OPA_TRANSP, LV_PART_KNOB);
	lv_obj_set_style_pad_all(s, 0, LV_PART_KNOB);

	bg_icon = lv_image_create(s);
	lv_image_set_src(bg_icon, icon);
	lv_obj_set_pos(bg_icon, ICON_X, ICON_Y);
	lv_obj_set_style_image_recolor(bg_icon, ui_color_text(), 0);
	lv_obj_set_style_image_recolor_opa(bg_icon, LV_OPA_COVER, 0);
	lv_obj_set_clickable(bg_icon, false);

	b->clip = lv_obj_create(s);
	lv_obj_remove_style_all(b->clip);
	lv_obj_set_pos(b->clip, 0, 0);
	lv_obj_set_size(b->clip, 0, BAR_H);
	lv_obj_set_scrollable(b->clip, false);
	lv_obj_set_clickable(b->clip, false);

	b->fill = lv_obj_create(b->clip);
	lv_obj_remove_style_all(b->fill);
	lv_obj_set_pos(b->fill, 0, 0);
	lv_obj_set_size(b->fill, 0, BAR_H);
	lv_obj_set_style_radius(b->fill, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(b->fill, app.accent, 0);
	lv_obj_set_style_bg_opa(b->fill, LV_OPA_COVER, 0);
	lv_obj_set_clickable(b->fill, false);

	fg_icon = lv_image_create(b->clip);
	lv_image_set_src(fg_icon, icon);
	lv_obj_set_pos(fg_icon, ICON_X, ICON_Y);
	lv_obj_set_style_image_recolor(fg_icon, ui_color_on_accent(), 0);
	lv_obj_set_style_image_recolor_opa(fg_icon, LV_OPA_COVER, 0);
	lv_obj_set_clickable(fg_icon, false);

	lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, NULL);
	if (on_release)
		lv_obj_add_event_cb(s, cb, LV_EVENT_RELEASED, NULL);
}

void opensky_shade_init(void)
{
	bool dark = ui_theme_is_dark();
	lv_obj_t *handle;

	shade = lv_obj_create(lv_layer_top());
	lv_obj_remove_style_all(shade);
	lv_obj_set_size(shade, SCR_W, SCR_H);
	ui_apply_bg(shade);
	lv_obj_set_style_radius(shade, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_clip_corner(shade, true, 0);
	lv_obj_set_scrollable(shade, false);

	handle = lv_obj_create(shade);
	lv_obj_remove_style_all(handle);
	lv_obj_set_size(handle, 50, 5);
	lv_obj_set_style_radius(handle, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(handle, dark ? ui_color_sky_frame() : ui_color_text(), 0);
	lv_obj_set_style_bg_opa(handle, LV_OPA_40, 0);
	lv_obj_align(handle, LV_ALIGN_TOP_MID, 0, 12);
	lv_obj_set_clickable(handle, false);

	song = lv_obj_create(shade);
	lv_obj_remove_style_all(song);
	lv_obj_set_size(song, 216, 58);
	lv_obj_align(song, LV_ALIGN_TOP_MID, 0, 34);
	if (dark) {
		lv_obj_set_style_bg_color(song, ui_color_sky_frame(), 0);
		lv_obj_set_style_bg_opa(song, 34, 0);
		lv_obj_set_style_border_width(song, 1, 0);
		lv_obj_set_style_border_color(song, ui_color_sky_frame(), 0);
		lv_obj_set_style_border_opa(song, LV_OPA_20, 0);
	} else {
		discui_opensky_style_card(song);
	}
	lv_obj_set_style_radius(song, 18, 0);
	lv_obj_set_style_bg_opa(song, dark ? LV_OPA_30 : LV_OPA_COVER, LV_STATE_PRESSED);
	lv_obj_set_scrollable(song, false);
	lv_obj_set_clickable(song, true);
	lv_obj_add_event_cb(song, go, LV_EVENT_CLICKED, (void *)&scr_np);

	title = ui_label(song, app.font.m, "");
	lv_obj_set_size(title, 192, lv_font_get_line_height(app.font.m));
	lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(title, ui_color_text(), 0);
	lv_label_set_long_mode(title, ui_marquee_mode(false));
	lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 6);

	artist = ui_label(song, app.font.s, "");
	lv_obj_set_size(artist, 192, lv_font_get_line_height(app.font.s));
	lv_obj_set_style_text_align(artist, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(artist, ui_color_text(), 0);
	lv_obj_set_style_text_opa(artist, LV_OPA_80, 0);
	lv_label_set_long_mode(artist, ui_marquee_mode(false));
	lv_obj_align(artist, LV_ALIGN_BOTTOM_MID, 0, -6);

	circle_button(shade, LV_SYMBOL_PREV, 46, 102, 130, false, ctl, (void *)0);
	play_btn = circle_button(shade, LV_SYMBOL_PLAY, 62, 180, 130, true, ctl, (void *)1);
	play_lbl = lv_obj_get_child(play_btn, 0);
	circle_button(shade, LV_SYMBOL_NEXT, 46, 258, 130, false, ctl, (void *)2);

	make_bar(&vol_bar, 174, speaker_icon(), 0, 100, vol_changed, false);
	make_bar(&bright_bar, 218, sun_icon(), 1, 40, bright_changed, true);

	wifi = circle_button(shade, LV_SYMBOL_WIFI, 48, 99, BTN_ROW_Y, false, ctl, (void *)3);
	bt = circle_button(shade, LV_SYMBOL_BLUETOOTH, 48, 153, BTN_ROW_Y, false, ctl, (void *)4);
	chg = circle_button(shade, LV_SYMBOL_CHARGE, 44, 180, BTN_ROW_Y, false, ctl, (void *)5);
	home_btn = circle_button(shade, LV_SYMBOL_HOME, 48, 207, BTN_ROW_Y, false, go, (void *)&scr_home);
	set_btn = circle_button(shade, LV_SYMBOL_SETTINGS, 48, 261, BTN_ROW_Y, false, go, (void *)&scr_settings);
	for (int i = 0; i < 2; i++) {
		lv_obj_add_event_cb(i ? bt : wifi, radio_hold, LV_EVENT_PRESSED, NULL);
		lv_obj_add_event_cb(i ? bt : wifi, radio_hold, LV_EVENT_LONG_PRESSED, NULL);
	}
	layout_bottom_buttons(false);

	info = ui_label(shade, &lv_font_montserrat_14, "");
	lv_obj_set_width(info, 178);
	lv_obj_set_style_text_align(info, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(info, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
	lv_obj_set_style_text_color(info, ui_color_text(), 0);
	lv_obj_set_style_text_opa(info, LV_OPA_70, 0);
	lv_obj_align(info, LV_ALIGN_TOP_MID, 0, 319);

	app_listen(shade, EV_STATUS | EV_SONG | EV_VOLUME | EV_SETTINGS | EV_OPTIONS | EV_SYS | EV_BAT, on_event, NULL);
	opensky_shade_close();
}
