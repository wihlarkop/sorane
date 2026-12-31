/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "cassette_deck.h"
#include "mpdc.h"
#include "ui.h"
#include "lang.h"

#include <disc/lyrics.h>
#include <disc/settings.h>
#include <sorane/theme.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SHELL_X 60
#define SHELL_Y 58
#define SHELL_W 240
#define SHELL_H 148

#define WIN_X 20
#define WIN_Y 63
#define WIN_W 200
#define WIN_H 64

#define REEL_L_X 50
#define REEL_R_X 150
#define REEL_Y 31
#define HUB_PX 30
#define HUB_R (HUB_PX / 2)
#define PACK_MIN 32
#define PACK_MAX 54

#define BAR_X 64
#define BAR_Y 212
#define BAR_W 232

#define LABEL_FG 0xF4EFE6U
#define LABEL_SUB 0xC8C2B8U
#define FALLBACK_ACCENT 0xF2A649U

enum seek_mode { SEEK_NONE, SEEK_BAR, SEEK_TAPE };

struct cassette_np {
	lv_obj_t *scr;
	lv_obj_t *fmt_lbl;
	lv_obj_t *label_strip;
	lv_obj_t *label_stripe;
	lv_obj_t *title_lbl;
	lv_obj_t *artist_lbl;
	lv_obj_t *window;
	lv_obj_t *tape_left;
	lv_obj_t *tape_right;
	lv_obj_t *spokes_left[3];
	lv_obj_t *spokes_right[3];
	lv_point_precise_t pts_left[3][2];
	lv_point_precise_t pts_right[3][2];
	lv_obj_t *progress;
	lv_obj_t *digits[4];
	lv_obj_t *time_lbl;
	lv_obj_t *play_lbl;
	lv_obj_t *fav_btn;
	lv_obj_t *fav_on;
	lv_obj_t *fav_off;
	lv_timer_t *motion;
	uint32_t frame_tick;
	float angle_l;
	float angle_r;
	int last_deg_l;
	int last_deg_r;
	int last_pack_l;
	int last_pack_r;
	int last_progress;
	int song_id;
	int seek_song;
	unsigned seek_origin;
	unsigned seek_target;
	enum seek_mode seek;
	lv_point_t press;
	bool tracking;
	bool moved;
	bool held;
	bool label_dirty;
	char last_digits[5];
	char last_time[48];
	char last_fmt[72];
};

static unsigned duration_ms(void)
{
	return app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;
}

static bool has_track(void)
{
	return app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE;
}

static bool visible(const struct cassette_np *c)
{
	return lv_screen_active() == c->scr && app.sys.screen_on && !app.sys.locked &&
	       !app.sys.shutting_down && !ui_modal_active() && !shade_is_open() && !opensky_saver_active();
}

static bool animations_enabled(void)
{
	char key[48];

	snprintf(key, sizeof(key), "power.%s.anim", app.sys.profile[0] ? app.sys.profile : "balanced");
	return set_get_bool(key);
}

static void set_label_if_changed(lv_obj_t *lbl, const char *text)
{
	if (strcmp(lv_label_get_text(lbl), text))
		lv_label_set_text(lbl, text);
}

static lv_obj_t *make_rect(lv_obj_t *parent, int x, int y, int w, int h, int radius, uint32_t bg, lv_opa_t opa)
{
	lv_obj_t *o = lv_obj_create(parent);

	lv_obj_remove_style_all(o);
	lv_obj_set_pos(o, x, y);
	lv_obj_set_size(o, w, h);
	lv_obj_set_scrollable(o, false);
	lv_obj_set_clickable(o, false);
	lv_obj_set_style_radius(o, radius, 0);
	lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
	lv_obj_set_style_bg_opa(o, opa, 0);
	return o;
}

static lv_obj_t *make_framed(lv_obj_t *parent, int x, int y, int w, int h, int radius,
			    uint32_t bg, uint32_t border, lv_opa_t border_opa)
{
	lv_obj_t *o = make_rect(parent, x, y, w, h, radius, bg, LV_OPA_COVER);

	lv_obj_set_style_border_width(o, 1, 0);
	lv_obj_set_style_border_color(o, lv_color_hex(border), 0);
	lv_obj_set_style_border_opa(o, border_opa, 0);
	return o;
}

static uint32_t blend_rgb24(uint32_t a, uint32_t b, unsigned pct_a)
{
	unsigned pct_b = 100U - pct_a;
	unsigned r = (((a >> 16) & 0xFFU) * pct_a + ((b >> 16) & 0xFFU) * pct_b + 50U) / 100U;
	unsigned g = (((a >> 8) & 0xFFU) * pct_a + ((b >> 8) & 0xFFU) * pct_b + 50U) / 100U;
	unsigned bl = ((a & 0xFFU) * pct_a + (b & 0xFFU) * pct_b + 50U) / 100U;

	return ((r & 0xFFU) << 16) | ((g & 0xFFU) << 8) | (bl & 0xFFU);
}

static uint32_t sample_cover_accent(const lv_image_dsc_t *cover)
{
	uint64_t vr = 0, vg = 0, vb = 0, vw = 0;
	uint64_t ar = 0, ag = 0, ab = 0, ac = 0;
	int w, h, stride;

	if (!cover || !cover->data || cover->header.cf != LV_COLOR_FORMAT_ARGB8888)
		return FALLBACK_ACCENT;
	w = cover->header.w;
	h = cover->header.h;
	stride = cover->header.stride;
	if (w <= 0 || h <= 0 || stride < w * 4)
		return FALLBACK_ACCENT;

	for (int y = 0; y < h; y += 12) {
		const uint8_t *row = cover->data + (size_t)y * (size_t)stride;

		for (int x = 0; x < w; x += 12) {
			const uint8_t *p = row + (size_t)x * 4;
			unsigned b = p[0], g = p[1], r = p[2], a = p[3];
			unsigned mx, mn, spread, lum;

			if (a < 128)
				continue;
			mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
			mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
			spread = mx - mn;
			lum = (r * 3U + g * 6U + b) / 10U;
			ar += r;
			ag += g;
			ab += b;
			ac++;
			if (spread >= 28U && lum >= 24U && lum <= 235U) {
				vr += (uint64_t)r * spread;
				vg += (uint64_t)g * spread;
				vb += (uint64_t)b * spread;
				vw += spread;
			}
		}
	}
	if (vw > 0)
		return ((uint32_t)(vr / vw) << 16) | ((uint32_t)(vg / vw) << 8) | (uint32_t)(vb / vw);
	if (ac > 0)
		return ((uint32_t)(ar / ac) << 16) | ((uint32_t)(ag / ac) << 8) | (uint32_t)(ab / ac);
	return FALLBACK_ACCENT;
}

static void compute_label_colors(uint32_t album_rgb, uint32_t *stripe_out, uint32_t *bg_out)
{
	uint32_t bg = blend_rgb24(album_rgb, 0x22252BU, 26U);
	uint32_t stripe = blend_rgb24(album_rgb, FALLBACK_ACCENT, 78U);

	for (int i = 0; i < 24; ++i) {
		if (sor_color_contrast(LABEL_FG, bg) >= 5.0 && sor_color_contrast(LABEL_SUB, bg) >= 4.5)
			break;
		bg = blend_rgb24(0x14161AU, bg, 20U);
	}
	if (sor_color_contrast(LABEL_FG, bg) < 5.0 || sor_color_contrast(LABEL_SUB, bg) < 4.5)
		bg = 0x1E2126U;
	if (sor_color_contrast(stripe, bg) < 2.2)
		stripe = blend_rgb24(FALLBACK_ACCENT, stripe, 65U);
	if (sor_color_contrast(stripe, bg) < 2.2)
		stripe = FALLBACK_ACCENT;
	*bg_out = bg;
	*stripe_out = stripe;
}

static void update_label_tint(struct cassette_np *c)
{
	uint32_t accent = sample_cover_accent(cover_current());
	uint32_t stripe, bg;

	compute_label_colors(accent, &stripe, &bg);
	lv_obj_set_style_bg_color(c->label_strip, lv_color_hex(bg), 0);
	lv_obj_set_style_bg_color(c->label_stripe, lv_color_hex(stripe), 0);
	c->label_dirty = false;
}

static void update_hub_spokes(lv_obj_t *lines[3], lv_point_precise_t pts[3][2], int deg)
{
	for (int i = 0; i < 3; ++i) {
		double rad = (deg + i * 120) * (M_PI / 180.0);
		double cs = cos(rad), sn = sin(rad);

		pts[i][0] = (lv_point_precise_t){ HUB_R + (int)lround(cs * 5.0),
						  HUB_R + (int)lround(sn * 5.0) };
		pts[i][1] = (lv_point_precise_t){ HUB_R + (int)lround(cs * 12.0),
						  HUB_R + (int)lround(sn * 12.0) };
		lv_line_set_points(lines[i], pts[i], 2);
	}
}

static void update_reels(struct cassette_np *c, unsigned elapsed, unsigned total, bool force_spokes)
{
	int shift = total ? (int)((uint64_t)elapsed * (PACK_MAX - PACK_MIN) / total) : 0;
	int dl = PACK_MAX - shift;
	int dr = PACK_MIN + shift;
	int deg_l = ((int)lroundf(c->angle_l) % 360 + 360) % 360;
	int deg_r = ((int)lroundf(c->angle_r) % 360 + 360) % 360;

	if (dl != c->last_pack_l) {
		c->last_pack_l = dl;
		lv_obj_set_pos(c->tape_left, REEL_L_X - dl / 2, REEL_Y - dl / 2);
		lv_obj_set_size(c->tape_left, dl, dl);
	}
	if (dr != c->last_pack_r) {
		c->last_pack_r = dr;
		lv_obj_set_pos(c->tape_right, REEL_R_X - dr / 2, REEL_Y - dr / 2);
		lv_obj_set_size(c->tape_right, dr, dr);
	}
	if (force_spokes || deg_l != c->last_deg_l) {
		c->last_deg_l = deg_l;
		update_hub_spokes(c->spokes_left, c->pts_left, deg_l);
	}
	if (force_spokes || deg_r != c->last_deg_r) {
		c->last_deg_r = deg_r;
		update_hub_spokes(c->spokes_right, c->pts_right, deg_r);
	}
}

static void update_counter_and_time(struct cassette_np *c)
{
	char left[16], right[16], tbuf[48], dbuf[5];
	unsigned total = has_track() ? duration_ms() : 0;
	unsigned elapsed = c->seek != SEEK_NONE ? c->seek_target : (has_track() ? mpd_elapsed_now() : 0);
	unsigned sec;
	int pct;

	if (total && elapsed > total)
		elapsed = total;
	sec = (elapsed / 1000U) % 10000U;
	snprintf(dbuf, sizeof(dbuf), "%04u", sec);
	for (int i = 0; i < 4; ++i) {
		if (dbuf[i] != c->last_digits[i]) {
			char ch[2] = { dbuf[i], 0 };

			lv_label_set_text(c->digits[i], ch);
			c->last_digits[i] = dbuf[i];
		}
	}

	if (!has_track() && !app.mpd.cur.uri[0] && c->seek == SEEK_NONE)
		tbuf[0] = 0;
	else if (c->seek == SEEK_NONE)
		snprintf(tbuf, sizeof(tbuf), "%s / %s", fmt_time(left, sizeof(left), elapsed),
			 total ? fmt_time(right, sizeof(right), total) : "--:--");
	else
		snprintf(tbuf, sizeof(tbuf), "%s %s", LV_SYMBOL_RIGHT, fmt_time(left, sizeof(left), elapsed));
	if (strcmp(c->last_time, tbuf)) {
		snprintf(c->last_time, sizeof(c->last_time), "%s", tbuf);
		lv_label_set_text(c->time_lbl, tbuf);
	}

	pct = total ? (int)((uint64_t)elapsed * 1000 / total) : 0;
	if (pct != c->last_progress) {
		c->last_progress = pct;
		lv_bar_set_value(c->progress, pct, LV_ANIM_OFF);
	}
	update_reels(c, elapsed, total, false);
}

static void update_format(struct cassette_np *c)
{
	const char *uri = app.mpd.cur.uri, *dot = strrchr(uri, '.');
	char ext[8] = "", rb[48] = "", fbuf[72];

	if (dot && strlen(dot) < sizeof(ext)) {
		for (int i = 0; dot[i + 1]; ++i) {
			char ch = dot[i + 1];

			ext[i] = (char)(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
			ext[i + 1] = 0;
		}
	}
	if (!app.mpd.rate) {
		snprintf(fbuf, sizeof(fbuf), "%s", ext);
	} else {
		unsigned b = app.mpd.bits;
		int n = snprintf(rb, sizeof(rb), "%u.%u kHz", app.mpd.rate / 1000, app.mpd.rate % 1000 / 100);

		if (b == MPD_SAMPLE_FORMAT_FLOAT)
			snprintf(rb + n, sizeof(rb) - (size_t)n, " / float");
		else if (b && b <= 32)
			snprintf(rb + n, sizeof(rb) - (size_t)n, " / %u bit", b);
		snprintf(fbuf, sizeof(fbuf), "%s  %s  %s", ext, rb, ui_out_symbol());
	}
	if (strcmp(c->last_fmt, fbuf)) {
		snprintf(c->last_fmt, sizeof(c->last_fmt), "%s", fbuf);
		lv_label_set_text(c->fmt_lbl, fbuf);
	}
}

static void stop_motion(struct cassette_np *c)
{
	if (c->motion) {
		lv_timer_delete(c->motion);
		c->motion = NULL;
	}
}

static void refresh_motion(struct cassette_np *c);

static void motion_tick(lv_timer_t *t)
{
	struct cassette_np *c = lv_timer_get_user_data(t);
	uint32_t step;
	float sec, scale_l, scale_r;

	refresh_motion(c);
	if (!c->motion)
		return;
	step = LV_MIN(lv_tick_elaps(c->frame_tick), 150U);
	c->frame_tick = lv_tick_get();
	sec = (float)step / 1000.0f;
	scale_l = c->last_pack_l > 0 ? (float)PACK_MAX / (float)c->last_pack_l : 1.0f;
	scale_r = c->last_pack_r > 0 ? (float)PACK_MAX / (float)c->last_pack_r : 1.0f;
	c->angle_l = fmodf(c->angle_l + 150.0f * scale_l * sec, 360.0f);
	c->angle_r = fmodf(c->angle_r + 150.0f * scale_r * sec, 360.0f);
	update_counter_and_time(c);
}

static void refresh_motion(struct cassette_np *c)
{
	int fps = LV_CLAMP(4, set_get_int("ui.anim_fps"), 12);

	if (!visible(c) || !animations_enabled() || c->seek != SEEK_NONE || app.mpd.state != PS_PLAY) {
		stop_motion(c);
		return;
	}
	if (c->motion) {
		lv_timer_set_period(c->motion, 1000 / fps);
	} else {
		c->frame_tick = lv_tick_get();
		c->motion = lv_timer_create(motion_tick, 1000 / fps, c);
	}
}

static lv_obj_t *cassette_heart_icon(lv_obj_t *parent, bool filled)
{
	static const char *const solid[] = { ".##.##.", "#######", "#######", ".#####.", "..###..", "...#..." };
	static const lv_point_precise_t outline[] = { { 10, 18 }, { 2, 10 }, { 1, 7 }, { 1, 4 }, { 3, 2 }, { 6, 1 },
		{ 8, 2 }, { 10, 4 }, { 12, 2 }, { 14, 1 }, { 17, 2 }, { 19, 4 }, { 19, 7 }, { 18, 10 }, { 10, 18 } };
	lv_obj_t *icon = lv_obj_create(parent);

	lv_obj_remove_style_all(icon);
	lv_obj_set_size(icon, 24, 24);
	lv_obj_center(icon);
	lv_obj_set_clickable(icon, false);
	if (filled) {
		for (int y = 0; y < 6; y++) {
			for (int x = 0; x < 7; x++) {
				if (solid[y][x] != '#')
					continue;
				lv_obj_t *px = lv_obj_create(icon);
				lv_obj_remove_style_all(px);
				lv_obj_set_size(px, 3, 3);
				lv_obj_align(px, LV_ALIGN_CENTER, (x - 3) * 3, (y - 3) * 3 + 1);
				lv_obj_set_style_bg_color(px, ui_color_accent(), 0);
				lv_obj_set_style_bg_opa(px, LV_OPA_COVER, 0);
				lv_obj_set_clickable(px, false);
			}
		}
	} else {
		lv_obj_t *line = lv_line_create(icon);
		lv_line_set_points(line, outline, sizeof(outline) / sizeof(outline[0]));
		lv_obj_set_style_line_color(line, ui_color_text(), 0);
		lv_obj_set_style_line_width(line, 2, 0);
		lv_obj_set_style_line_rounded(line, true, 0);
		lv_obj_center(line);
		lv_obj_set_clickable(line, false);
	}
	return icon;
}

void cassette_np_favorite_changed(lv_obj_t *scr)
{
	struct cassette_np *c = lv_obj_get_user_data(scr);
	bool on = app.mpd.cur.uri[0] && favs_has(app.mpd.cur.uri);

	if (!c)
		return;
	lv_obj_set_hidden(c->fav_btn, !app.mpd.cur.uri[0]);
	lv_obj_set_hidden(c->fav_on, !on);
	lv_obj_set_hidden(c->fav_off, on);
	if (on) {
		lv_color_t col = ui_color_accent();
		uint32_t cnt = lv_obj_get_child_count(c->fav_on);
		for (uint32_t i = 0; i < cnt; i++)
			lv_obj_set_style_bg_color(lv_obj_get_child(c->fav_on, (int32_t)i), col, 0);
	} else {
		lv_obj_set_style_line_color(lv_obj_get_child(c->fav_off, 0), ui_color_text(), 0);
	}
}

static void update_song(struct cassette_np *c)
{
	const struct song *s = &app.mpd.cur;
	char line[600];
	lv_label_long_mode_t marquee = ui_marquee_mode(s->uri[0] != 0);

	if (lv_label_get_long_mode(c->title_lbl) != marquee) {
		lv_label_set_long_mode(c->title_lbl, marquee);
		lv_label_set_long_mode(c->artist_lbl, marquee);
	}
	if (!s->uri[0]) {
		set_label_if_changed(c->title_lbl, tr(app.mpd.connected ? "Nothing playing" : "Music service starting…"));
		set_label_if_changed(c->artist_lbl, "");
	} else {
		set_label_if_changed(c->title_lbl, s->title[0] ? s->title : s->uri);
		snprintf(line, sizeof(line), "%s%s%s", s->artist,
			 s->artist[0] && s->album[0] ? " — " : "", s->album);
		set_label_if_changed(c->artist_lbl, line);
	}
	cassette_np_favorite_changed(c->scr);
}

static void on_event(uint32_t evs, void *ctx)
{
	struct cassette_np *c = ctx;
	bool ready = visible(c);

	if (evs & (EV_COVER | EV_SONG))
		c->label_dirty = true;
	if (c->song_id != app.mpd.song_id) {
		c->song_id = app.mpd.song_id;
		c->seek = SEEK_NONE;
		c->tracking = false;
		c->label_dirty = true;
	}
	if (!ready) {
		c->seek = SEEK_NONE;
		c->tracking = false;
		stop_motion(c);
		return;
	}
	if (c->label_dirty)
		update_label_tint(c);
	if (!evs || (evs & (EV_SONG | EV_STATUS | EV_SETTINGS))) {
		update_song(c);
		set_label_if_changed(c->play_lbl, app.mpd.state == PS_PLAY ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
		update_format(c);
	}
	if (!evs || (evs & (EV_STATUS | EV_SONG | EV_SYS | EV_SETTINGS | EV_VOLUME)) ||
	    ((evs & EV_SECOND) && app.mpd.state == PS_PLAY && c->seek == SEEK_NONE))
		update_counter_and_time(c);
	refresh_motion(c);
}

static bool seek_valid(const struct cassette_np *c)
{
	return visible(c) && has_track() && duration_ms() && c->seek_song == app.mpd.song_id;
}

static void bar_seek_event(lv_event_t *e)
{
	struct cassette_np *c = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *indev = lv_indev_active();
	lv_point_t p;
	unsigned total;

	if (!indev || !visible(c) || !has_track() || !(total = duration_ms())) {
		c->seek = SEEK_NONE;
		refresh_motion(c);
		return;
	}
	lv_indev_get_point(indev, &p);
	if (code == LV_EVENT_PRESSED) {
		c->seek = SEEK_BAR;
		c->seek_song = app.mpd.song_id;
		refresh_motion(c);
	}
	if (c->seek != SEEK_BAR)
		return;
	if (code == LV_EVENT_PRESS_LOST || !seek_valid(c)) {
		c->seek = SEEK_NONE;
		on_event(0, c);
		return;
	}
	if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING || code == LV_EVENT_RELEASED) {
		int rel = LV_CLAMP(0, p.x - BAR_X, BAR_W);
		unsigned cap = total > 1000 ? total - 1000 : 0;

		c->seek_target = (unsigned)LV_MIN((uint64_t)rel * total / BAR_W, (uint64_t)cap);
		update_counter_and_time(c);
		if (code == LV_EVENT_RELEASED) {
			c->seek = SEEK_NONE;
			mpdc_seek_ms(c->seek_target);
			on_event(0, c);
		}
	}
}

static bool in_tape_zone(lv_point_t p)
{
	return p.x >= SHELL_X && p.x <= SHELL_X + SHELL_W && p.y >= SHELL_Y && p.y <= SHELL_Y + SHELL_H;
}

static void shell_touch(lv_event_t *e)
{
	struct cassette_np *c = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *indev = lv_indev_active();
	lv_point_t p;
	int dx, dy;

	if (!indev || !visible(c))
		return;
	lv_indev_get_point(indev, &p);
	dx = p.x - c->press.x;
	dy = p.y - c->press.y;

	switch (code) {
	case LV_EVENT_PRESSED:
		c->press = p;
		c->tracking = in_tape_zone(p);
		c->moved = c->held = false;
		break;
	case LV_EVENT_LONG_PRESSED:
		if (c->tracking && !c->moved && has_track() && duration_ms()) {
			c->held = true;
			c->seek = SEEK_TAPE;
			c->seek_song = app.mpd.song_id;
			c->seek_origin = LV_MIN(mpd_elapsed_now(), duration_ms());
			c->seek_target = c->seek_origin;
			refresh_motion(c);
			update_counter_and_time(c);
		}
		break;
	case LV_EVENT_PRESSING:
		if (!c->tracking)
			break;
		c->moved |= abs(dx) > 6 || abs(dy) > 6;
		if (c->seek == SEEK_TAPE && seek_valid(c)) {
			unsigned total = duration_ms();
			int64_t cap = total > 1000 ? (int64_t)total - 1000 : 0;
			int64_t cand = (int64_t)c->seek_origin + (int64_t)dx * 250;

			c->seek_target = (unsigned)LV_CLAMP(0, cand, cap);
			c->angle_l = fmodf((float)(c->seek_target / 1000U) * 35.0f, 360.0f);
			c->angle_r = c->angle_l;
			update_counter_and_time(c);
		}
		break;
	case LV_EVENT_RELEASED:
	case LV_EVENT_PRESS_LOST:
		if (!c->tracking)
			break;
		c->tracking = false;
		if (c->seek == SEEK_TAPE) {
			bool commit = code == LV_EVENT_RELEASED && seek_valid(c);

			c->seek = SEEK_NONE;
			if (commit)
				mpdc_seek_ms(c->seek_target);
			on_event(0, c);
		} else if (code == LV_EVENT_RELEASED && !c->held) {
			if (abs(dx) > 35 && abs(dx) > abs(dy)) {
				if (dx < 0)
					mpdc_next();
				else
					mpdc_prev();
			} else if (dy < -35 && -dy > abs(dx)) {
				coverview_open(lyrics_current() || lyrics_pending() ? 1 : 0);
			} else if (!c->moved && (cover_current() || lyrics_current() || lyrics_pending())) {
				coverview_open(-1);
			}
		}
		break;
	default:
		break;
	}
}

static void on_ctl(lv_event_t *e)
{
	switch ((int)(intptr_t)lv_event_get_user_data(e)) {
	case 0: mpdc_prev(); break;
	case 1: mpdc_toggle(); break;
	case 2: mpdc_next(); break;
	case 3: nav_push(&scr_queue, NULL); break;
	case 4: np_fixed_menu(e); break;
	}
}

static void on_fav(lv_event_t *e)
{
	struct cassette_np *c = lv_event_get_user_data(e);

	if (app.mpd.cur.uri[0])
		favs_toggle(app.mpd.cur.uri);
	cassette_np_favorite_changed(c->scr);
}

static lv_obj_t *deck_key(lv_obj_t *parent, int x, int y, int w, int h, const char *glyph,
			  bool primary, lv_event_cb_t cb, void *ctx)
{
	lv_obj_t *b = lv_button_create(parent);
	lv_obj_t *lbl = lv_label_create(b);

	lv_obj_remove_style_all(b);
	lv_obj_set_pos(b, x, y);
	lv_obj_set_size(b, w, h);
	lv_obj_set_scrollable(b, false);
	lv_obj_set_style_radius(b, 10, 0);
	lv_obj_set_style_border_width(b, 1, 0);
	if (primary) {
		lv_obj_set_style_bg_color(b, ui_color_accent(), 0);
		lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
		lv_obj_set_style_border_color(b, ui_color_accent(), 0);
		lv_obj_set_style_bg_color(b, lv_color_hex(0xD88F36), LV_STATE_PRESSED);
		lv_obj_set_style_text_color(lbl, ui_color_on_accent(), 0);
	} else {
		cassette_style_card(b, 10);
		lv_obj_set_style_bg_color(b, ui_color_raised(), LV_STATE_PRESSED);
		lv_obj_set_style_border_color(b, ui_color_accent(), LV_STATE_PRESSED);
		lv_obj_set_style_text_color(lbl, ui_color_text(), 0);
	}
	cassette_style_focus_ring(b, 2);
	lv_label_set_text(lbl, glyph);
	lv_obj_set_style_text_font(lbl, &lv_font_montserrat_20, 0);
	lv_obj_center(lbl);
	lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ctx);
	return b;
}

static void build_hub(lv_obj_t *window, int cx, int cy, lv_obj_t *spokes[3], lv_point_precise_t pts[3][2])
{
	lv_obj_t *hub = make_rect(window, cx - HUB_R, cy - HUB_R, HUB_PX, HUB_PX, LV_RADIUS_CIRCLE,
				  0x16181C, LV_OPA_COVER);

	lv_obj_set_style_border_width(hub, 2, 0);
	lv_obj_set_style_border_color(hub, lv_color_hex(0xDED8CC), 0);
	for (int i = 0; i < 3; ++i) {
		lv_obj_t *line = lv_line_create(hub);

		lv_obj_remove_style_all(line);
		lv_obj_set_size(line, HUB_PX, HUB_PX);
		lv_obj_set_clickable(line, false);
		lv_obj_set_style_line_color(line, lv_color_hex(0xDED8CC), 0);
		lv_obj_set_style_line_width(line, 3, 0);
		lv_obj_set_style_line_rounded(line, false, 0);
		spokes[i] = line;
	}
	update_hub_spokes(spokes, pts, 0);
	make_framed(hub, HUB_R - 5, HUB_R - 5, 10, 10, LV_RADIUS_CIRCLE, 0x111317, 0x8A857C, LV_OPA_COVER);
}

static void on_lifecycle(lv_event_t *e)
{
	struct cassette_np *c = lv_event_get_user_data(e);

	stop_motion(c);
	c->seek = SEEK_NONE;
	c->tracking = false;
	if (lv_event_get_code(e) == LV_EVENT_DELETE)
		free(c);
}

lv_obj_t *cassette_np_create(void)
{
	struct cassette_np *c = calloc(1, sizeof(*c));
	lv_obj_t *shell, *bridge, *bar_hit;

	if (!c)
		return NULL;
	c->song_id = -1;
	c->last_pack_l = -1;
	c->last_pack_r = -1;
	c->last_deg_l = -1;
	c->last_deg_r = -1;
	c->last_progress = -1;
	c->label_dirty = true;

	c->scr = ui_screen("", NULL);
	lv_obj_set_user_data(c->scr, c);
	lv_obj_set_clickable(c->scr, true);
	lv_obj_set_press_lock(c->scr, true);

	c->fmt_lbl = ui_label(c->scr, &lv_font_montserrat_14, "");
	lv_obj_set_clickable(c->fmt_lbl, false);
	lv_obj_set_size(c->fmt_lbl, 190, lv_font_get_line_height(&lv_font_montserrat_14));
	lv_label_set_long_mode(c->fmt_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_align(c->fmt_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(c->fmt_lbl, ui_color_muted(), 0);
	lv_obj_align(c->fmt_lbl, LV_ALIGN_TOP_MID, 0, 38);

	shell = make_framed(c->scr, SHELL_X, SHELL_Y, SHELL_W, SHELL_H, 12, 0x1E2126, 0x5B606B, LV_OPA_COVER);
	make_framed(shell, 6, 6, 6, 6, LV_RADIUS_CIRCLE, 0x353A44, 0x101216, LV_OPA_COVER);
	make_framed(shell, SHELL_W - 12, 6, 6, 6, LV_RADIUS_CIRCLE, 0x353A44, 0x101216, LV_OPA_COVER);
	make_framed(shell, 6, SHELL_H - 12, 6, 6, LV_RADIUS_CIRCLE, 0x353A44, 0x101216, LV_OPA_COVER);
	make_framed(shell, SHELL_W - 12, SHELL_H - 12, 6, 6, LV_RADIUS_CIRCLE, 0x353A44, 0x101216, LV_OPA_COVER);

	c->label_strip = make_framed(shell, 12, 9, 216, 48, 6, 0x22252B, 0x454B56, LV_OPA_COVER);
	lv_obj_set_style_clip_corner(c->label_strip, true, 0);
	c->label_stripe = make_rect(c->label_strip, 0, 0, 216, 3, 0, FALLBACK_ACCENT, LV_OPA_COVER);

	c->title_lbl = ui_label(c->label_strip, app.font.m, "");
	lv_obj_set_clickable(c->title_lbl, false);
	lv_obj_set_size(c->title_lbl, 200, lv_font_get_line_height(app.font.m));
	lv_label_set_long_mode(c->title_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_align(c->title_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(c->title_lbl, lv_color_hex(LABEL_FG), 0);
	lv_obj_set_pos(c->title_lbl, 8, 6);

	c->artist_lbl = ui_label(c->label_strip, app.font.s, "");
	lv_obj_set_clickable(c->artist_lbl, false);
	lv_obj_set_size(c->artist_lbl, 200, lv_font_get_line_height(app.font.s));
	lv_label_set_long_mode(c->artist_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_align(c->artist_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(c->artist_lbl, lv_color_hex(LABEL_SUB), 0);
	lv_obj_set_pos(c->artist_lbl, 8, 27);

	c->window = make_framed(shell, WIN_X, WIN_Y, WIN_W, WIN_H, 8, 0x101216, 0x4E545F, LV_OPA_COVER);
	lv_obj_set_style_clip_corner(c->window, true, 0);
	make_rect(c->window, 8, 3, WIN_W - 16, 1, 0, 0xFFFFFF, 22);
	make_rect(c->window, 17, 55, WIN_W - 34, 2, 0, 0x3B2D23, LV_OPA_COVER);
	make_rect(c->window, 14, 51, 6, 6, LV_RADIUS_CIRCLE, 0x6D7380, LV_OPA_COVER);
	make_rect(c->window, WIN_W - 20, 51, 6, 6, LV_RADIUS_CIRCLE, 0x6D7380, LV_OPA_COVER);

	c->tape_left = make_framed(c->window, REEL_L_X - PACK_MAX / 2, REEL_Y - PACK_MAX / 2,
				   PACK_MAX, PACK_MAX, LV_RADIUS_CIRCLE, 0x2D221B, 0x4E3C2F, LV_OPA_COVER);
	c->tape_right = make_framed(c->window, REEL_R_X - PACK_MIN / 2, REEL_Y - PACK_MIN / 2,
				    PACK_MIN, PACK_MIN, LV_RADIUS_CIRCLE, 0x2D221B, 0x4E3C2F, LV_OPA_COVER);
	build_hub(c->window, REEL_L_X, REEL_Y, c->spokes_left, c->pts_left);
	build_hub(c->window, REEL_R_X, REEL_Y, c->spokes_right, c->pts_right);

	bridge = make_framed(shell, 38, 132, 164, 13, 4, 0x262A32, 0x444A54, LV_OPA_COVER);
	make_rect(bridge, 14, 4, 4, 4, LV_RADIUS_CIRCLE, 0x101216, LV_OPA_COVER);
	make_rect(bridge, 146, 4, 4, 4, LV_RADIUS_CIRCLE, 0x101216, LV_OPA_COVER);

	c->progress = lv_bar_create(c->scr);
	lv_obj_set_clickable(c->progress, false);
	lv_obj_set_pos(c->progress, BAR_X, BAR_Y);
	lv_obj_set_size(c->progress, BAR_W, 5);
	lv_bar_set_range(c->progress, 0, 1000);
	lv_obj_set_style_radius(c->progress, 3, LV_PART_MAIN);
	lv_obj_set_style_radius(c->progress, 3, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(c->progress, lv_color_hex(0x101216), LV_PART_MAIN);
	lv_obj_set_style_bg_opa(c->progress, LV_OPA_COVER, LV_PART_MAIN);
	lv_obj_set_style_bg_color(c->progress, ui_color_accent(), LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(c->progress, LV_OPA_COVER, LV_PART_INDICATOR);

	bar_hit = make_rect(c->scr, BAR_X - 8, BAR_Y - 9, BAR_W + 16, 24, 0, 0x000000, LV_OPA_TRANSP);
	lv_obj_set_clickable(bar_hit, true);
	lv_obj_set_press_lock(bar_hit, true);
	lv_obj_add_event_cb(bar_hit, bar_seek_event, LV_EVENT_PRESSED, c);
	lv_obj_add_event_cb(bar_hit, bar_seek_event, LV_EVENT_PRESSING, c);
	lv_obj_add_event_cb(bar_hit, bar_seek_event, LV_EVENT_RELEASED, c);
	lv_obj_add_event_cb(bar_hit, bar_seek_event, LV_EVENT_PRESS_LOST, c);

	for (int i = 0; i < 4; ++i) {
		lv_obj_t *cell = make_framed(c->scr, 64 + i * 16, 223, 14, 20, 3,
					     0x0B0D10, 0x4A4F59, LV_OPA_COVER);
		c->digits[i] = ui_label(cell, &lv_font_montserrat_14, "0");
		lv_obj_set_clickable(c->digits[i], false);
		lv_obj_set_style_text_color(c->digits[i], ui_color_text(), 0);
		lv_obj_center(c->digits[i]);
	}

	c->time_lbl = ui_label(c->scr, &lv_font_montserrat_14, "");
	lv_obj_set_clickable(c->time_lbl, false);
	lv_obj_set_pos(c->time_lbl, 134, 225);
	lv_obj_set_size(c->time_lbl, 162, lv_font_get_line_height(&lv_font_montserrat_14));
	lv_obj_set_style_text_align(c->time_lbl, LV_TEXT_ALIGN_RIGHT, 0);
	lv_obj_set_style_text_color(c->time_lbl, ui_color_muted(), 0);

	deck_key(c->scr,  57, 252, 44, 44, LV_SYMBOL_LIST, false, on_ctl, (void *)(intptr_t)3);
	deck_key(c->scr, 105, 252, 44, 44, LV_SYMBOL_PREV, false, on_ctl, (void *)(intptr_t)0);
	c->play_lbl = lv_obj_get_child(
		deck_key(c->scr, 153, 251, 54, 46, LV_SYMBOL_PLAY, true, on_ctl, (void *)(intptr_t)1), 0);
	deck_key(c->scr, 211, 252, 44, 44, LV_SYMBOL_NEXT, false, on_ctl, (void *)(intptr_t)2);
	deck_key(c->scr, 259, 252, 44, 44, LV_SYMBOL_BARS, false, on_ctl, (void *)(intptr_t)4);

	c->fav_btn = deck_key(c->scr, 158, 302, 44, 44, "", false, on_fav, c);
	c->fav_on = cassette_heart_icon(c->fav_btn, true);
	c->fav_off = cassette_heart_icon(c->fav_btn, false);
	lv_obj_set_hidden(c->fav_on, true);

	lv_obj_add_event_cb(c->scr, shell_touch, LV_EVENT_PRESSED, c);
	lv_obj_add_event_cb(c->scr, shell_touch, LV_EVENT_LONG_PRESSED, c);
	lv_obj_add_event_cb(c->scr, shell_touch, LV_EVENT_PRESSING, c);
	lv_obj_add_event_cb(c->scr, shell_touch, LV_EVENT_RELEASED, c);
	lv_obj_add_event_cb(c->scr, shell_touch, LV_EVENT_PRESS_LOST, c);
	lv_obj_add_event_cb(c->scr, on_lifecycle, LV_EVENT_SCREEN_UNLOADED, c);
	lv_obj_add_event_cb(c->scr, on_lifecycle, LV_EVENT_DELETE, c);
	app_listen(c->scr, EV_STATUS | EV_SONG | EV_COVER | EV_SECOND | EV_SETTINGS | EV_SYS | EV_VOLUME, on_event, c);
	return c->scr;
}

void cassette_np_shown(lv_obj_t *scr)
{
	struct cassette_np *c = lv_obj_get_user_data(scr);

	if (!c)
		return;
	c->song_id = app.mpd.song_id;
	c->label_dirty = true;
	on_event(0, c);
}
