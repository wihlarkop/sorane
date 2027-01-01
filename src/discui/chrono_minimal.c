/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Chrono Minimal theme for Sorane Next (360x360 round display).
 * Pure LVGL 9.6 primitives, zero per-frame heap allocations, and strict
 * change-gated redraws for low power and 117.5 MiB RAM safety.
 */
#include "cardio.h"
#include "chrono_minimal.h"
#include "lang.h"
#include "mpdc.h"
#include "ui.h"

#include <disc/lyrics.h>
#include <disc/paths.h>
#include <disc/settings.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define DIAL_CX 180
#define DIAL_CY 180
#define TICK_OUTER_R 170
#define TICK_HOUR_R 162
#define TICK_MIN_R 166
#define SEC_PIP_R 156

#define DISC_PX 128
#define DISC_CY 134
#define SCRUB_MS_PER_TURN 60000
#define UNLOCK_PX 60

/* OLED-dim palette tokens for Lock and Screensaver (high legibility on #000000). */
#define DIM_BG_HEX      0x000000U
#define DIM_SURFACE_HEX 0x0C1016U
#define DIM_BORDER_HEX  0x2E3642U
#define DIM_TICK_HEX    0x3E4856U
#define DIM_TEXT_HEX    0xCFD8E3U
#define DIM_MUTED_HEX   0x838E9EU
#define DIM_SUBTLE_HEX  0x8E99A8U
#define DIM_HINT_HEX    0x737D8CU

#define HOME_SUB_HOUR_HEX 0x838E9EU

enum { CM_NONE, CM_STATIC, CM_ROTATING, CM_VINYL };

/* Precomputed watch tick geometry with local bounding boxes so software
 * invalidation only checks tiny ~10x10 px regions around each tick. */
static lv_point_precise_t tick_pts[60][2];
static int16_t tick_box[60][4]; /* x, y, w, h */
static bool ticks_ready;

/* Gentle 12-minute loop for OLED image-retention protection (+/-3 px). */
static const int8_t pixel_shifts[12][2] = {
	{  0,  0 }, {  2, -1 }, {  3, -2 }, {  2,  0 },
	{  3,  2 }, {  1,  3 }, {  0,  2 }, { -2,  3 },
	{ -3,  2 }, { -2,  0 }, { -3, -2 }, { -1, -1 },
};

static const char *const np_orders[5] = { "seq", "random", "noloop", "single", "once" };
static const char *const np_order_tags[5] = { "SEQ", "SHF", "NO", "R1", "1X" };

static void ensure_ticks(void)
{
	if (ticks_ready)
		return;
	for (int i = 0; i < 60; i++) {
		double a = (i * 6.0 - 90.0) * M_PI / 180.0;
		int r_in = (i % 5 == 0) ? TICK_HOUR_R : TICK_MIN_R;
		int ox = DIAL_CX + (int)lround(cos(a) * TICK_OUTER_R);
		int oy = DIAL_CY + (int)lround(sin(a) * TICK_OUTER_R);
		int ix = DIAL_CX + (int)lround(cos(a) * r_in);
		int iy = DIAL_CY + (int)lround(sin(a) * r_in);
		int bx = LV_MIN(ox, ix) - 2;
		int by = LV_MIN(oy, iy) - 2;
		int bw = abs(ox - ix) + 5;
		int bh = abs(oy - iy) + 5;

		tick_box[i][0] = (int16_t)bx;
		tick_box[i][1] = (int16_t)by;
		tick_box[i][2] = (int16_t)bw;
		tick_box[i][3] = (int16_t)bh;
		tick_pts[i][0] = (lv_point_precise_t){ ix - bx, iy - by };
		tick_pts[i][1] = (lv_point_precise_t){ ox - bx, oy - by };
	}
	ticks_ready = true;
}

static void build_dial_ticks(lv_obj_t *parent, bool include_minor, bool dim)
{
	ensure_ticks();
	for (int i = 0; i < 60; i++) {
		bool hour = (i % 5 == 0);
		lv_obj_t *line;
		lv_color_t col;
		lv_opa_t opa;

		if (!hour && !include_minor)
			continue;
		line = lv_line_create(parent);
		lv_obj_remove_style_all(line);
		lv_obj_set_pos(line, tick_box[i][0], tick_box[i][1]);
		lv_obj_set_size(line, tick_box[i][2], tick_box[i][3]);
		lv_obj_set_clickable(line, false);
		lv_line_set_points(line, tick_pts[i], 2);
		if (dim) {
			col = lv_color_hex(DIM_TICK_HEX);
			opa = (i % 15 == 0) ? LV_OPA_90 : LV_OPA_60;
		} else if (i == 0) {
			col = ui_color_accent();
			opa = LV_OPA_COVER;
		} else if (i % 15 == 0) {
			col = ui_color_text();
			opa = LV_OPA_COVER;
		} else if (hour) {
			col = lv_color_hex(HOME_SUB_HOUR_HEX);
			opa = LV_OPA_90;
		} else {
			col = ui_color_border();
			opa = LV_OPA_70;
		}
		lv_obj_set_style_line_color(line, col, 0);
		lv_obj_set_style_line_width(line, hour ? 2 : 1, 0);
		lv_obj_set_style_line_opa(line, opa, 0);
		lv_obj_set_style_line_rounded(line, true, 0);
	}
}

static lv_obj_t *make_box(lv_obj_t *parent, int x, int y, int w, int h)
{
	lv_obj_t *o = lv_obj_create(parent);

	lv_obj_remove_style_all(o);
	lv_obj_set_pos(o, x, y);
	lv_obj_set_size(o, w, h);
	lv_obj_set_scrollable(o, false);
	lv_obj_set_clickable(o, false);
	return o;
}

static void set_text_if_changed(lv_obj_t *label, const char *text)
{
	if (label && text && strcmp(lv_label_get_text(label), text) != 0)
		lv_label_set_text(label, text);
}

static void set_marquee_if_changed(lv_obj_t *label, lv_label_long_mode_t mode)
{
	if (label && lv_label_get_long_mode(label) != mode)
		lv_label_set_long_mode(label, mode);
}

static void style_pill_surface(lv_obj_t *obj, int radius, bool pressed_feedback)
{
	lv_obj_set_style_radius(obj, radius, 0);
	lv_obj_set_style_bg_color(obj, ui_color_surface(), 0);
	lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(obj, 1, 0);
	lv_obj_set_style_border_color(obj, ui_color_border(), 0);
	lv_obj_set_style_border_opa(obj, LV_OPA_COVER, 0);
	lv_obj_set_style_shadow_width(obj, 0, 0);
	if (pressed_feedback) {
		lv_obj_set_style_bg_color(obj, ui_color_raised(), LV_STATE_PRESSED);
		lv_obj_set_style_border_color(obj, ui_color_accent(), LV_STATE_PRESSED);
	}
	chrono_style_focus(obj, 2);
}

void chrono_style_focus(lv_obj_t *obj, int pad)
{
	if (!obj)
		return;
	lv_obj_set_style_outline_width(obj, 2, LV_STATE_FOCUSED);
	lv_obj_set_style_outline_pad(obj, pad, LV_STATE_FOCUSED);
	lv_obj_set_style_outline_color(obj, ui_color_accent(), LV_STATE_FOCUSED);
	lv_obj_set_style_outline_opa(obj, LV_OPA_COVER, LV_STATE_FOCUSED);
	lv_obj_set_style_outline_width(obj, 2, LV_STATE_FOCUS_KEY);
	lv_obj_set_style_outline_pad(obj, pad, LV_STATE_FOCUS_KEY);
	lv_obj_set_style_outline_color(obj, ui_color_accent(), LV_STATE_FOCUS_KEY);
	lv_obj_set_style_outline_opa(obj, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
}

static void copy_first_glyph(const char *src, char *dst, size_t dst_len)
{
	const unsigned char *p = (const unsigned char *)src;
	size_t n = 0;

	if (!dst || dst_len < 2)
		return;
	while (p && (*p == ' ' || *p == '\t'))
		p++;
	if (!p || !*p) {
		dst[0] = 0;
		return;
	}
	if (*p < 0x80) {
		unsigned char c = *p;
		if (c >= 'a' && c <= 'z')
			c = (unsigned char)(c - 'a' + 'A');
		dst[0] = (char)c;
		dst[1] = 0;
		return;
	}
	dst[n++] = (char)*p++;
	while (*p && (*p & 0xC0) == 0x80 && n + 1 < dst_len)
		dst[n++] = (char)*p++;
	dst[n] = 0;
}

static void format_clock_pair(const struct tm *tm, bool use_24h, bool valid,
			      char *clock_out, size_t clock_len,
			      char *ampm_out, size_t ampm_len)
{
	if (!valid) {
		snprintf(clock_out, clock_len, "--:--");
		ampm_out[0] = 0;
		return;
	}
	if (use_24h) {
		strftime(clock_out, clock_len, "%H:%M", tm);
		ampm_out[0] = 0;
		return;
	}
	char raw[16];
	const char *p = raw;

	strftime(raw, sizeof(raw), "%I:%M", tm);
	if (p[0] == '0')
		p++;
	snprintf(clock_out, clock_len, "%s", p);
	snprintf(ampm_out, ampm_len, "%s", tm->tm_hour >= 12 ? "PM" : "AM");
}

static void layout_clock_labels(lv_obj_t *clock_lbl, lv_obj_t *ampm_lbl, int y, int ampm_dy)
{
	const char *ampm = lv_label_get_text(ampm_lbl);

	if (!ampm[0]) {
		lv_obj_set_hidden(ampm_lbl, true);
		lv_obj_align(clock_lbl, LV_ALIGN_TOP_MID, 0, y);
		return;
	}
	lv_obj_set_hidden(ampm_lbl, false);
	lv_obj_align(clock_lbl, LV_ALIGN_TOP_MID, -14, y);
	lv_obj_update_layout(clock_lbl);
	lv_obj_align_to(ampm_lbl, clock_lbl, LV_ALIGN_OUT_RIGHT_BOTTOM, 5, ampm_dy);
}

static void format_battery_line(char *buf, size_t len)
{
	buf[0] = 0;
	if (app.bat.valid)
		snprintf(buf, len, "%s%d%%",
			 !strcmp(app.bat.state, "charging") ? LV_SYMBOL_CHARGE " " : "",
			 app.bat.cap);
	if (app.sys.bt_bat >= 0)
		snprintf(buf + strlen(buf), len - strlen(buf),
			 "%s" LV_SYMBOL_BLUETOOTH " %d%%",
			 buf[0] ? "   " : "", app.sys.bt_bat);
}

/* ================================ HOME ==================================== */

struct chrono_home {
	lv_obj_t *scr;
	lv_obj_t *sec_pip;
	lv_obj_t *clock_lbl, *ampm_lbl, *date_lbl;
	lv_obj_t *nav_btns[3];
	lv_obj_t *mini, *mini_art, *mini_img, *mini_icon;
	lv_obj_t *mini_title, *mini_sub, *mini_bar, *mini_play_btn, *mini_play_lbl;
	lv_obj_t *more_btn;
	int last_sec, last_min, last_24h, last_valid;
	int last_state, last_pct;
	int press_x, press_y;
	bool moved, held;
	char last_date[48];
	char last_title[260];
	char last_sub[260];
	const lv_image_dsc_t *last_cover;
};

struct home_nav_item {
	const char *label, *icon;
	const struct screen_ops *screen;
};

static const struct home_nav_item home_navs[3] = {
	{ "Library",  LV_SYMBOL_AUDIO,    &scr_library },
	{ "Playing",  LV_SYMBOL_PLAY,     &scr_np },
	{ "Settings", LV_SYMBOL_SETTINGS, &scr_settings },
};

static void home_connect_pick(int idx, void *ctx)
{
	static const struct screen_ops *const screens[] = { &scr_mode, &scr_bt, &scr_beam, &scr_wifi };

	(void)ctx;
	if (idx >= 0 && idx < 4)
		nav_push(screens[idx], NULL);
}

static void home_browse_pick(int idx, void *ctx)
{
	static const struct screen_ops *const screens[] = { &scr_folders, &scr_playlists, &scr_queue };

	(void)ctx;
	if (idx >= 0 && idx < 3) {
		nav_push(screens[idx], NULL);
	} else if (idx == 3) {
		const char *items[] = { tr("Audio source"), tr("Bluetooth"), tr("Beam"), tr("Wi-Fi") };

		ui_menu(tr("Connect"), items, 4, home_connect_pick, NULL);
	}
}

static void home_more_click(lv_event_t *e)
{
	const char *items[] = { tr("Folders"), tr("Playlists"), tr("Queue"), tr("Connect") };

	(void)e;
	ui_menu(tr("Browse"), items, 4, home_browse_pick, NULL);
}

static void home_nav_click(lv_event_t *e)
{
	const struct home_nav_item *item = lv_event_get_user_data(e);

	if (item && item->screen)
		nav_push(item->screen, NULL);
}

static void home_idle_pick(int idx, void *ctx)
{
	(void)ctx;
	if (idx == 0) {
		if (app.mpd.queue_len > 0)
			mpdc_toggle();
		else
			ui_toast("No previous queue");
	} else if (idx == 1) {
		if (!card_present()) {
			ui_toast("No SD card inserted");
			return;
		}
		if (mpdc_set_order("random") && mpdc_play_all("library:Songs") == 0)
			ui_toast("No music here");
	}
}

static void home_play_click(lv_event_t *e)
{
	(void)e;
	if (app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE)
		mpdc_toggle();
	else
		ui_choice(tr("Nothing playing"), tr("Resume last"), tr("Shuffle all"), home_idle_pick, NULL);
}

static void home_mini_event(lv_event_t *e)
{
	struct chrono_home *h = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *in = lv_indev_active();
	lv_point_t p;

	if (!in)
		return;
	lv_indev_get_point(in, &p);
	if (code == LV_EVENT_PRESSED) {
		h->press_x = p.x;
		h->press_y = p.y;
		h->moved = h->held = false;
	} else if (code == LV_EVENT_LONG_PRESSED) {
		h->held = true;
		nav_push(&scr_queue, NULL);
	} else if (code == LV_EVENT_RELEASED) {
		int dx = p.x - h->press_x, dy = p.y - h->press_y;
		if (!h->held && abs(dx) > 35 && abs(dx) > abs(dy)) {
			h->moved = true;
			if (dx < 0)
				mpdc_next();
			else
				mpdc_prev();
		}
	} else if (code == LV_EVENT_CLICKED && !h->moved && !h->held) {
		if (app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE)
			nav_push(&scr_np, NULL);
		else
			home_play_click(e);
	}
}

static bool home_second_active(const struct chrono_home *h)
{
	return app.sys.screen_on && !app.sys.dimmed && !app.sys.locked &&
	       !opensky_saver_active() && !shade_is_open() && !ui_modal_active() &&
	       lv_screen_active() == h->scr;
}

static void home_update_clock(uint32_t evs, void *ctx)
{
	struct chrono_home *h = ctx;
	time_t now = time(NULL);
	struct tm tm = { 0 };
	int use_24h = set_get_bool("time.24h") ? 1 : 0;
	int valid;

	if (evs && (!app.sys.screen_on || lv_screen_active() != h->scr)) {
		if (!lv_obj_is_hidden(h->sec_pip))
			lv_obj_set_hidden(h->sec_pip, true);
		h->last_sec = -1;
		return;
	}
	valid = (localtime_r(&now, &tm) && tm.tm_year >= 125) ? 1 : 0;

	if (valid && home_second_active(h)) {
		if (tm.tm_sec != h->last_sec) {
			double a = (tm.tm_sec * 6.0 - 90.0) * M_PI / 180.0;
			int px = DIAL_CX + (int)lround(cos(a) * SEC_PIP_R) - 2;
			int py = DIAL_CY + (int)lround(sin(a) * SEC_PIP_R) - 2;

			lv_obj_set_pos(h->sec_pip, px, py);
			lv_obj_set_hidden(h->sec_pip, false);
			h->last_sec = tm.tm_sec;
		}
	} else if (!lv_obj_is_hidden(h->sec_pip)) {
		lv_obj_set_hidden(h->sec_pip, true);
		h->last_sec = -1;
	}

	if (tm.tm_min == h->last_min && use_24h == h->last_24h && valid == h->last_valid)
		return;
	h->last_min = tm.tm_min;
	h->last_24h = use_24h;
	h->last_valid = valid;

	char cbuf[16], ampm[8];

	format_clock_pair(&tm, use_24h != 0, valid != 0, cbuf, sizeof(cbuf), ampm, sizeof(ampm));
	set_text_if_changed(h->clock_lbl, cbuf);
	set_text_if_changed(h->ampm_lbl, ampm);
	layout_clock_labels(h->clock_lbl, h->ampm_lbl, 56, -12);

	if (!valid) {
		lv_obj_set_hidden(h->date_lbl, true);
		h->last_date[0] = 0;
	} else {
		char dbuf[sizeof(h->last_date)];

		strftime(dbuf, sizeof(dbuf), "%a · %d %b", &tm);
		if (strcmp(dbuf, h->last_date) != 0) {
			snprintf(h->last_date, sizeof(h->last_date), "%s", dbuf);
			set_text_if_changed(h->date_lbl, dbuf);
		}
		lv_obj_set_hidden(h->date_lbl, false);
	}
}

static void home_update_player(uint32_t evs, void *ctx)
{
	struct chrono_home *h = ctx;
	const char *uri = app.mpd.cur.uri;
	const lv_image_dsc_t *cover = cover_current();
	unsigned total = app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;
	int pct = 0;
	char tbuf[sizeof(h->last_title)], sbuf[sizeof(h->last_sub)];
	bool active = uri[0] && (app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE);

	if (evs && (!app.sys.screen_on || lv_screen_active() != h->scr))
		return;
	if ((evs & EV_SECOND) == evs && app.mpd.state != PS_PLAY)
		return;

	if (active) {
		snprintf(tbuf, sizeof(tbuf), "%s",
			 app.mpd.cur.title[0] ? app.mpd.cur.title : uri);
		snprintf(sbuf, sizeof(sbuf), "%s",
			 app.mpd.cur.artist[0] ? app.mpd.cur.artist :
			 tr(app.mpd.state == PS_PLAY ? "Playing" : "Paused"));
		pct = total ? (int)((uint64_t)mpd_elapsed_now() * 1000 / total) : 0;
	} else {
		snprintf(tbuf, sizeof(tbuf), "%s", tr("Nothing playing"));
		snprintf(sbuf, sizeof(sbuf), "%s", tr("Tap to play"));
		cover = NULL;
	}

	if (strcmp(tbuf, h->last_title) != 0) {
		snprintf(h->last_title, sizeof(h->last_title), "%s", tbuf);
		set_text_if_changed(h->mini_title, tbuf);
	}
	if (strcmp(sbuf, h->last_sub) != 0) {
		snprintf(h->last_sub, sizeof(h->last_sub), "%s", sbuf);
		set_text_if_changed(h->mini_sub, sbuf);
	}
	set_marquee_if_changed(h->mini_title, ui_marquee_mode(active));
	set_marquee_if_changed(h->mini_sub, ui_marquee_mode(false));

	if (cover != h->last_cover) {
		h->last_cover = cover;
		if (cover) {
			int cw = cover->header.w ? cover->header.w : 360;
			lv_image_set_src(h->mini_img, cover);
			lv_image_set_scale(h->mini_img, (256 * 38 + cw - 1) / cw);
			lv_obj_center(h->mini_img);
		}
		lv_obj_set_hidden(h->mini_img, !cover);
		lv_obj_set_hidden(h->mini_icon, cover != NULL);
	}

	if (h->last_state != (int)app.mpd.state) {
		bool playing = app.mpd.state == PS_PLAY;
		h->last_state = (int)app.mpd.state;
		set_text_if_changed(h->mini_play_lbl, playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
		lv_obj_align(h->mini_play_lbl, LV_ALIGN_CENTER, playing ? 0 : 1, 0);
		lv_obj_set_style_border_color(h->nav_btns[1],
					      active ? ui_color_accent() : ui_color_border(), 0);
		lv_obj_set_hidden(h->mini_bar, !active);
	}

	if (active && pct != h->last_pct) {
		h->last_pct = pct;
		lv_bar_set_value(h->mini_bar, pct, LV_ANIM_OFF);
	} else if (!active) {
		h->last_pct = -1;
	}
}

static void home_deleted(lv_event_t *e)
{
	free(lv_event_get_user_data(e));
}

lv_obj_t *chrono_home_create(void)
{
	struct chrono_home *h = calloc(1, sizeof(*h));
	lv_obj_t *ring;

	if (!h)
		return NULL;
	h->last_sec = -1;
	h->last_min = -1;
	h->last_24h = -1;
	h->last_valid = -1;
	h->last_state = -1;
	h->last_pct = -1;

	h->scr = ui_screen("", NULL);
	lv_obj_set_user_data(h->scr, h);

	/* Outer bezel hairline and 60 perimeter watch ticks. */
	ring = make_box(h->scr, (SCR_W - 350) / 2, (SCR_H - 350) / 2, 350, 350);
	lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_border_width(ring, 1, 0);
	lv_obj_set_style_border_color(ring, ui_color_border(), 0);
	lv_obj_set_style_border_opa(ring, LV_OPA_60, 0);
	build_dial_ticks(h->scr, true, false);

	h->sec_pip = make_box(h->scr, DIAL_CX - 2, DIAL_CY - SEC_PIP_R - 2, 4, 4);
	lv_obj_set_style_radius(h->sec_pip, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(h->sec_pip, ui_color_accent(), 0);
	lv_obj_set_style_bg_opa(h->sec_pip, LV_OPA_COVER, 0);
	lv_obj_set_hidden(h->sec_pip, true);

	h->clock_lbl = ui_label(h->scr, app.font.clock, "");
	lv_obj_set_style_text_color(h->clock_lbl, ui_color_text(), 0);
	lv_obj_align(h->clock_lbl, LV_ALIGN_TOP_MID, 0, 56);

	h->ampm_lbl = ui_label(h->scr, app.font.s, "");
	lv_obj_set_style_text_color(h->ampm_lbl, ui_color_muted(), 0);
	lv_obj_set_hidden(h->ampm_lbl, true);

	h->date_lbl = ui_label(h->scr, app.font.s, "");
	lv_obj_set_style_text_color(h->date_lbl, ui_color_muted(), 0);
	lv_obj_set_style_text_align(h->date_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_align(h->date_lbl, LV_ALIGN_TOP_MID, 0, 136);

	/* Three crisp destination pills inside the safe horizontal chord. */
	for (int i = 0; i < 3; i++) {
		lv_obj_t *b = lv_button_create(h->scr);
		lv_obj_t *icon, *lbl;

		lv_obj_remove_style_all(b);
		lv_obj_set_pos(b, 48 + i * 90, 166);
		lv_obj_set_size(b, 84, 48);
		lv_obj_set_scrollable(b, false);
		style_pill_surface(b, 14, true);
		lv_obj_add_event_cb(b, home_nav_click, LV_EVENT_CLICKED, (void *)&home_navs[i]);
		icon = ui_label(b, &lv_font_montserrat_20, home_navs[i].icon);
		lv_obj_set_style_text_color(icon, ui_color_accent(), 0);
		lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 5);
		lbl = ui_label(b, &lv_font_montserrat_14, tr(home_navs[i].label));
		lv_obj_set_size(lbl, 76, lv_font_get_line_height(&lv_font_montserrat_14));
		lv_label_set_long_mode(lbl, LV_LABEL_LONG_MODE_DOTS);
		lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_set_style_text_color(lbl, ui_color_text(), 0);
		lv_obj_align(lbl, LV_ALIGN_BOTTOM_MID, 0, -4);
		h->nav_btns[i] = b;
	}

	/* Subtle bottom mini-player pill: (68, 228, 224, 58) fits inside r = 154 px. */
	h->mini = lv_obj_create(h->scr);
	lv_obj_remove_style_all(h->mini);
	lv_obj_set_pos(h->mini, 68, 228);
	lv_obj_set_size(h->mini, 224, 60);
	lv_obj_set_scrollable(h->mini, false);
	lv_obj_set_clickable(h->mini, true);
	style_pill_surface(h->mini, LV_RADIUS_CIRCLE, true);
	lv_obj_add_event_cb(h->mini, home_mini_event, LV_EVENT_ALL, h);

	h->mini_art = make_box(h->mini, 11, 11, 38, 38);
	lv_obj_set_style_radius(h->mini_art, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_clip_corner(h->mini_art, true, 0);
	lv_obj_set_style_bg_color(h->mini_art, ui_color_raised(), 0);
	lv_obj_set_style_bg_opa(h->mini_art, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(h->mini_art, 1, 0);
	lv_obj_set_style_border_color(h->mini_art, ui_color_border(), 0);
	h->mini_img = lv_image_create(h->mini_art);
	lv_obj_set_clickable(h->mini_img, false);
	lv_obj_set_hidden(h->mini_img, true);
	h->mini_icon = ui_label(h->mini_art, &lv_font_montserrat_16, LV_SYMBOL_AUDIO);
	lv_obj_set_style_text_color(h->mini_icon, ui_color_accent(), 0);
	lv_obj_center(h->mini_icon);

	h->mini_title = ui_label(h->mini, app.font.s, "");
	lv_obj_set_size(h->mini_title, 114, lv_font_get_line_height(app.font.s));
	lv_obj_set_pos(h->mini_title, 55, 7);
	lv_obj_set_style_text_color(h->mini_title, ui_color_text(), 0);
	lv_label_set_long_mode(h->mini_title, ui_marquee_mode(false));

	h->mini_sub = ui_label(h->mini, &lv_font_montserrat_14, "");
	lv_obj_set_size(h->mini_sub, 114, lv_font_get_line_height(&lv_font_montserrat_14));
	lv_obj_set_pos(h->mini_sub, 55, 29);
	lv_obj_set_style_text_color(h->mini_sub, ui_color_muted(), 0);
	lv_label_set_long_mode(h->mini_sub, ui_marquee_mode(false));

	h->mini_bar = lv_bar_create(h->mini);
	lv_obj_set_size(h->mini_bar, 108, 2);
	lv_obj_set_pos(h->mini_bar, 55, 50);
	lv_bar_set_range(h->mini_bar, 0, 1000);
	lv_obj_set_style_bg_color(h->mini_bar, ui_color_border(), LV_PART_MAIN);
	lv_obj_set_style_bg_opa(h->mini_bar, LV_OPA_COVER, LV_PART_MAIN);
	lv_obj_set_style_bg_color(h->mini_bar, ui_color_accent(), LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(h->mini_bar, LV_OPA_COVER, LV_PART_INDICATOR);
	lv_obj_set_clickable(h->mini_bar, false);

	h->mini_play_btn = ui_round_button(h->mini, LV_SYMBOL_PLAY, 44, home_play_click, h);
	lv_obj_set_pos(h->mini_play_btn, 173, 8);
	lv_obj_set_style_bg_color(h->mini_play_btn, ui_color_accent_soft(), 0);
	lv_obj_set_style_border_width(h->mini_play_btn, 1, 0);
	lv_obj_set_style_border_color(h->mini_play_btn, ui_color_accent(), 0);
	h->mini_play_lbl = lv_obj_get_child(h->mini_play_btn, 0);
	lv_obj_set_style_text_font(h->mini_play_lbl, &lv_font_montserrat_16, 0);
	lv_obj_set_style_text_color(h->mini_play_lbl, ui_color_accent(), 0);
	chrono_style_focus(h->mini_play_btn, 1);

	/* 6 o'clock Browse subdial button: (158, 294, 44, 44) -> r_max = 159.5 px. */
	h->more_btn = ui_round_button(h->scr, LV_SYMBOL_DIRECTORY, 44, home_more_click, h);
	lv_obj_set_pos(h->more_btn, 158, 294);
	style_pill_surface(h->more_btn, LV_RADIUS_CIRCLE, true);
	lv_obj_set_style_text_font(lv_obj_get_child(h->more_btn, 0), &lv_font_montserrat_16, 0);
	lv_obj_set_style_text_color(lv_obj_get_child(h->more_btn, 0), ui_color_muted(), 0);

	app_listen(h->scr, EV_SECOND | EV_SETTINGS | EV_SYS, home_update_clock, h);
	app_listen(h->scr, EV_STATUS | EV_SONG | EV_COVER | EV_SECOND | EV_SETTINGS, home_update_player, h);
	lv_obj_add_event_cb(h->scr, home_deleted, LV_EVENT_DELETE, h);

	home_update_clock(0, h);
	home_update_player(0, h);
	return h->scr;
}

void chrono_home_shown(lv_obj_t *scr)
{
	struct chrono_home *h = scr ? lv_obj_get_user_data(scr) : NULL;

	if (!h)
		return;
	home_update_clock(0, h);
	home_update_player(0, h);
}

/* ============================= NOW PLAYING ================================ */

struct chrono_np {
	lv_obj_t *scr;
	lv_obj_t *bezel;
	lv_obj_t *meta_lbl;
	lv_obj_t *disc, *img, *monogram_ring, *monogram_lbl;
	lv_obj_t *title, *artist;
	lv_obj_t *elapsed_lbl, *rem_lbl;
	lv_obj_t *play_btn, *play_lbl, *fav_btn, *fav_on, *fav_off, *order_btn, *order_lbl;
	lv_timer_t *anim;
	int mode, angle, song_id;
	int last_elapsed_s, last_total_s, last_state;
	int press_x, press_y;
	bool scrub, moved, held;
	unsigned scrub_start, scrub_target;
	float scrub_last, scrub_acc;
	char last_order[16];
	char last_title[260], last_artist[520], last_meta[96];
	const lv_image_dsc_t *last_cover;
};

static unsigned np_total_ms(void)
{
	return app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;
}

static bool np_visible(const struct chrono_np *n)
{
	return app.sys.screen_on && !app.sys.dimmed && !app.sys.locked &&
	       !app.sys.shutting_down && !opensky_saver_active() &&
	       !shade_is_open() && !ui_modal_active() && lv_screen_active() == n->scr;
}

static bool np_animate_ok(const struct chrono_np *n)
{
	char key[48];

	snprintf(key, sizeof(key), "power.%s.anim", app.sys.profile[0] ? app.sys.profile : "balanced");
	return !n->scrub && (n->mode == CM_ROTATING || n->mode == CM_VINYL) &&
	       app.mpd.state == PS_PLAY && np_visible(n) && set_get_bool(key);
}

static void np_anim_cb(lv_timer_t *t)
{
	struct chrono_np *n = lv_timer_get_user_data(t);
	int fps = LV_CLAMP(4, set_get_int("ui.anim_fps"), 20);
	int per_s = n->mode == CM_VINYL ? 2000 : 300;

	if (!np_animate_ok(n)) {
		lv_timer_delete(n->anim);
		n->anim = NULL;
		return;
	}
	n->angle = (n->angle + per_s / fps) % 3600;
	lv_image_set_rotation(n->img, n->angle);
}

static void np_update_anim(struct chrono_np *n)
{
	int fps = LV_CLAMP(4, set_get_int("ui.anim_fps"), 20);
	uint32_t period = (uint32_t)(1000 / fps);

	if (np_animate_ok(n)) {
		if (!n->anim)
			n->anim = lv_timer_create(np_anim_cb, period, n);
		else
			lv_timer_set_period(n->anim, period);
	} else if (n->anim) {
		lv_timer_delete(n->anim);
		n->anim = NULL;
	}
	if (n->mode != CM_ROTATING && n->mode != CM_VINYL && n->angle) {
		n->angle = 0;
		lv_image_set_rotation(n->img, 0);
	}
}

static lv_obj_t *chrono_heart_icon(lv_obj_t *parent, bool filled)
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
		lv_obj_set_style_line_color(line, ui_color_muted(), 0);
		lv_obj_set_style_line_width(line, 2, 0);
		lv_obj_set_style_line_rounded(line, true, 0);
		lv_obj_center(line);
		lv_obj_set_clickable(line, false);
	}
	return icon;
}

void chrono_np_favorite_changed(lv_obj_t *scr)
{
	struct chrono_np *n = scr ? lv_obj_get_user_data(scr) : NULL;
	const char *uri = app.mpd.cur.uri;
	bool on = uri[0] && favs_has(uri);

	if (!n)
		return;
	lv_obj_set_hidden(n->fav_btn, !uri[0]);
	lv_obj_set_hidden(n->fav_on, !on);
	lv_obj_set_hidden(n->fav_off, on);
	if (on) {
		lv_color_t c = ui_color_accent();
		uint32_t cnt = lv_obj_get_child_count(n->fav_on);
		for (uint32_t i = 0; i < cnt; i++)
			lv_obj_set_style_bg_color(lv_obj_get_child(n->fav_on, (int32_t)i), c, 0);
	} else {
		lv_obj_set_style_line_color(lv_obj_get_child(n->fav_off, 0), ui_color_muted(), 0);
	}
	lv_obj_set_style_border_color(n->fav_btn, on ? ui_color_accent() : ui_color_border(), 0);
}

static void np_update_order(struct chrono_np *n)
{
	const char *ord = mpdc_order();
	const char *tag = "SEQ";

	if (!strcmp(ord, n->last_order))
		return;
	snprintf(n->last_order, sizeof(n->last_order), "%s", ord);
	for (int i = 0; i < 5; i++) {
		if (!strcmp(ord, np_orders[i])) {
			tag = np_order_tags[i];
			break;
		}
	}
	set_text_if_changed(n->order_lbl, tag);
	lv_obj_set_style_text_color(n->order_lbl,
				    strcmp(ord, "seq") ? ui_color_accent() : ui_color_muted(), 0);
}

static void np_update_meta(struct chrono_np *n)
{
	const char *uri = app.mpd.cur.uri;
	const char *dot = strrchr(uri, '.');
	char ext[8] = "", rate[24] = "", buf[96];

	if (dot && strlen(dot) < sizeof(ext)) {
		for (int i = 0; dot[i + 1]; i++) {
			char c = dot[i + 1];
			ext[i] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
			ext[i + 1] = 0;
		}
	}
	if (app.mpd.rate) {
		if (app.mpd.bits == MPD_SAMPLE_FORMAT_FLOAT)
			snprintf(rate, sizeof(rate), "%u.%uk/F",
				 app.mpd.rate / 1000, app.mpd.rate % 1000 / 100);
		else if (app.mpd.bits && app.mpd.bits <= 32)
			snprintf(rate, sizeof(rate), "%u.%uk/%u",
				 app.mpd.rate / 1000, app.mpd.rate % 1000 / 100, app.mpd.bits);
		else
			snprintf(rate, sizeof(rate), "%u.%uk",
				 app.mpd.rate / 1000, app.mpd.rate % 1000 / 100);
	}
	if (ext[0] && rate[0])
		snprintf(buf, sizeof(buf), "%s %d%%  |  %s %s", ui_out_symbol(), app.sys.volume, ext, rate);
	else if (ext[0])
		snprintf(buf, sizeof(buf), "%s %d%%  |  %s", ui_out_symbol(), app.sys.volume, ext);
	else
		snprintf(buf, sizeof(buf), "%s %d%%", ui_out_symbol(), app.sys.volume);

	if (strcmp(buf, n->last_meta) != 0) {
		snprintf(n->last_meta, sizeof(n->last_meta), "%s", buf);
		set_text_if_changed(n->meta_lbl, buf);
	}
}

static void np_update_time(struct chrono_np *n, bool force)
{
	unsigned total = np_total_ms();
	unsigned elapsed = n->scrub ? n->scrub_target : mpd_elapsed_now();
	int es = (int)(elapsed / 1000);
	int ts = (int)(total / 1000);
	char a[16], b[16], rbuf[20];

	if (!force && !n->scrub && es == n->last_elapsed_s && ts == n->last_total_s)
		return;
	if (app.mpd.state == PS_STOP || app.mpd.state == PS_UNKNOWN) {
		if (!n->scrub) {
			n->last_elapsed_s = -1;
			n->last_total_s = -1;
			set_text_if_changed(n->elapsed_lbl, "");
			set_text_if_changed(n->rem_lbl, "");
			lv_arc_set_value(n->bezel, 0);
			return;
		}
	}
	n->last_elapsed_s = es;
	n->last_total_s = ts;

	if (n->scrub) {
		snprintf(rbuf, sizeof(rbuf), "/ %s", total ? fmt_time(b, sizeof(b), total) : "--:--");
		lv_label_set_text_fmt(n->elapsed_lbl, ">> %s", fmt_time(a, sizeof(a), elapsed));
		lv_obj_set_style_text_color(n->elapsed_lbl, ui_color_accent(), 0);
		set_text_if_changed(n->rem_lbl, rbuf);
	} else {
		unsigned rem = total > elapsed ? total - elapsed : 0;

		set_text_if_changed(n->elapsed_lbl, fmt_time(a, sizeof(a), elapsed));
		lv_obj_set_style_text_color(n->elapsed_lbl, ui_color_text(), 0);
		if (total)
			snprintf(rbuf, sizeof(rbuf), "-%s", fmt_time(b, sizeof(b), rem));
		else
			snprintf(rbuf, sizeof(rbuf), "--:--");
		set_text_if_changed(n->rem_lbl, rbuf);
	}
	lv_arc_set_value(n->bezel, total ? (int)((uint64_t)elapsed * 1000 / total) : 0);
}

static void np_update_artwork(struct chrono_np *n, bool force)
{
	const lv_image_dsc_t *c = cover_current();
	int mode = set_get_enum("ui.cover_mode");
	bool show_art = (mode != CM_NONE) && c != NULL;

	if (!force && mode == n->mode && c == n->last_cover && show_art)
		return;
	n->mode = mode;
	n->last_cover = c;

	if (show_art) {
		int cw = c->header.w ? c->header.w : 360;

		lv_image_set_src(n->img, c);
		lv_image_set_pivot(n->img, cw / 2, (c->header.h ? c->header.h : cw) / 2);
		lv_image_set_scale(n->img, (256 * (DISC_PX - 2) + cw - 1) / cw);
		lv_obj_center(n->img);
		lv_obj_set_hidden(n->img, false);
		lv_obj_set_hidden(n->monogram_ring, true);
		lv_obj_set_hidden(n->monogram_lbl, true);
	} else {
		char glyph[8] = "";
		const struct song *s = &app.mpd.cur;

		if (s->uri[0])
			copy_first_glyph(s->title[0] ? s->title : s->artist, glyph, sizeof(glyph));
		set_text_if_changed(n->monogram_lbl, glyph[0] ? glyph : LV_SYMBOL_AUDIO);
		lv_obj_set_style_text_color(n->monogram_lbl,
					    s->uri[0] ? ui_color_accent() : ui_color_muted(), 0);
		lv_obj_set_hidden(n->img, true);
		lv_obj_set_hidden(n->monogram_ring, false);
		lv_obj_set_hidden(n->monogram_lbl, false);
	}
	np_update_anim(n);
}

static void np_update_song(struct chrono_np *n)
{
	const struct song *s = &app.mpd.cur;
	char tbuf[sizeof(n->last_title)], abuf[sizeof(n->last_artist)];
	lv_label_long_mode_t marquee = ui_marquee_mode(s->uri[0] != 0);

	chrono_np_favorite_changed(n->scr);
	set_marquee_if_changed(n->title, marquee);
	set_marquee_if_changed(n->artist, marquee);

	if (!s->uri[0]) {
		snprintf(tbuf, sizeof(tbuf), "%s",
			 tr(app.mpd.connected ? "Nothing playing" : "Music service starting…"));
		abuf[0] = 0;
	} else {
		snprintf(tbuf, sizeof(tbuf), "%s", s->title[0] ? s->title : s->uri);
		snprintf(abuf, sizeof(abuf), "%s%s%s", s->artist,
			 s->artist[0] && s->album[0] ? " — " : "", s->album);
	}
	if (strcmp(tbuf, n->last_title) != 0) {
		snprintf(n->last_title, sizeof(n->last_title), "%s", tbuf);
		set_text_if_changed(n->title, tbuf);
	}
	if (strcmp(abuf, n->last_artist) != 0) {
		snprintf(n->last_artist, sizeof(n->last_artist), "%s", abuf);
		set_text_if_changed(n->artist, abuf);
	}
}

static void np_scrub_end(struct chrono_np *n, bool commit)
{
	if (!n->scrub)
		return;
	n->scrub = false;
	if (commit)
		mpdc_seek_ms(n->scrub_target);
	lv_image_set_rotation(n->img, n->angle);
	np_update_time(n, true);
	np_update_anim(n);
}

static float np_touch_angle(struct chrono_np *n)
{
	lv_point_t p;
	lv_area_t a;

	lv_indev_get_point(lv_indev_active(), &p);
	lv_obj_get_coords(n->disc, &a);
	return atan2f(p.y - (a.y1 + a.y2) / 2.0f, p.x - (a.x1 + a.x2) / 2.0f);
}

static void np_disc_event(lv_event_t *e)
{
	struct chrono_np *n = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *in = lv_indev_active();
	lv_point_t p;
	unsigned dur = np_total_ms();

	if (!in)
		return;
	lv_indev_get_point(in, &p);
	if (code == LV_EVENT_PRESSED) {
		n->press_x = p.x;
		n->press_y = p.y;
		n->moved = n->held = false;
		return;
	}
	if (code == LV_EVENT_LONG_PRESSED) {
		n->held = true;
		if (!dur || app.mpd.state == PS_STOP || app.mpd.state == PS_UNKNOWN)
			return;
		n->scrub = true;
		n->scrub_last = np_touch_angle(n);
		n->scrub_acc = 0;
		n->scrub_start = n->scrub_target = mpd_elapsed_now();
		np_update_anim(n);
		np_update_time(n, true);
		return;
	}
	if (code == LV_EVENT_PRESSING) {
		if (!n->scrub) {
			if (abs(p.x - n->press_x) > 8 || abs(p.y - n->press_y) > 8)
				n->moved = true;
			return;
		}
		if (!dur || app.mpd.state == PS_STOP || app.mpd.state == PS_UNKNOWN) {
			np_scrub_end(n, false);
			return;
		}
		float ang = np_touch_angle(n), d = ang - n->scrub_last;
		int64_t t;

		if (d > (float)M_PI)
			d -= 2 * (float)M_PI;
		else if (d < -(float)M_PI)
			d += 2 * (float)M_PI;
		n->scrub_last = ang;
		n->scrub_acc += d;
		t = (int64_t)n->scrub_start + (int64_t)(n->scrub_acc / (2 * (float)M_PI) * SCRUB_MS_PER_TURN);
		if (t < 0)
			t = 0;
		if (t > (int64_t)dur - 1000)
			t = dur > 1000 ? dur - 1000 : 0;
		n->scrub_target = (unsigned)t;
		if (!lv_obj_is_hidden(n->img))
			lv_image_set_rotation(n->img, n->angle + (int)(n->scrub_acc * 1800 / (float)M_PI));
		np_update_time(n, true);
		return;
	}
	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		if (n->scrub) {
			np_scrub_end(n, code == LV_EVENT_RELEASED);
			return;
		}
		if (code == LV_EVENT_RELEASED && !n->held) {
			int dx = p.x - n->press_x, dy = p.y - n->press_y;
			if (abs(dx) > 35 && abs(dx) > abs(dy)) {
				n->moved = true;
				if (dx < 0)
					mpdc_next();
				else
					mpdc_prev();
			} else if (dy < -35 && -dy > abs(dx)) {
				n->moved = true;
				if (cover_current() || lyrics_current() || lyrics_pending())
					coverview_open(lyrics_current() || lyrics_pending() ? 1 : 0);
			}
		}
		return;
	}
	if (code == LV_EVENT_SHORT_CLICKED && !n->moved && !n->held) {
		if (cover_current() || lyrics_current() || lyrics_pending())
			coverview_open(-1);
	}
}

static void np_on_ctl(lv_event_t *e)
{
	switch ((int)(intptr_t)lv_event_get_user_data(e)) {
	case 0: mpdc_prev(); break;
	case 1: mpdc_toggle(); break;
	case 2: mpdc_next(); break;
	}
}

static void np_on_queue(lv_event_t *e)
{
	(void)e;
	nav_push(&scr_queue, NULL);
}

static void np_on_order(lv_event_t *e)
{
	struct chrono_np *n = lv_event_get_user_data(e);
	const char *ord = mpdc_order();
	int i = 0;

	for (; i < 5; i++)
		if (!strcmp(ord, np_orders[i]))
			break;
	mpdc_set_order(np_orders[(i + 1) % 5]);
	np_update_order(n);
}

static void np_on_fav(lv_event_t *e)
{
	struct chrono_np *n = lv_event_get_user_data(e);

	if (app.mpd.cur.uri[0])
		favs_toggle(app.mpd.cur.uri);
	chrono_np_favorite_changed(n->scr);
}

static void np_on_event(uint32_t evs, void *ctx)
{
	struct chrono_np *n = ctx;

	if (evs & EV_SONG) {
		np_scrub_end(n, false);
		n->song_id = app.mpd.song_id;
		np_update_song(n);
		np_update_artwork(n, true);
	}
	if (evs & (EV_COVER | EV_SETTINGS))
		np_update_artwork(n, true);
	if (evs & (EV_STATUS | EV_SYS | EV_SETTINGS | EV_VOLUME)) {
		if (n->scrub && (!np_total_ms() || app.mpd.state == PS_STOP || app.mpd.state == PS_UNKNOWN))
			np_scrub_end(n, false);
		if (n->last_state != (int)app.mpd.state) {
			bool playing = app.mpd.state == PS_PLAY;
			n->last_state = (int)app.mpd.state;
			set_text_if_changed(n->play_lbl, playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
			lv_obj_align(n->play_lbl, LV_ALIGN_CENTER, playing ? 0 : 1, 0);
		}
		np_update_meta(n);
		np_update_order(n);
		np_update_time(n, true);
		np_update_anim(n);
	}
	if (evs & EV_SECOND) {
		if (app.mpd.state == PS_PLAY && np_visible(n))
			np_update_time(n, false);
		np_update_anim(n);
	}
}

static void np_lifecycle(lv_event_t *e)
{
	struct chrono_np *n = lv_event_get_user_data(e);

	if (n->anim) {
		lv_timer_delete(n->anim);
		n->anim = NULL;
	}
	if (lv_event_get_code(e) == LV_EVENT_DELETE)
		free(n);
}

static lv_obj_t *np_side_btn(lv_obj_t *parent, int x, int y, const char *sym, const lv_font_t *font,
			     lv_event_cb_t cb, void *ctx)
{
	lv_obj_t *b = ui_round_button(parent, sym, 44, cb, ctx);
	lv_obj_t *lbl = lv_obj_get_child(b, 0);

	lv_obj_set_pos(b, x, y);
	style_pill_surface(b, LV_RADIUS_CIRCLE, true);
	lv_obj_set_style_text_font(lbl, font, 0);
	lv_obj_set_style_text_color(lbl, ui_color_text(), 0);
	return b;
}

lv_obj_t *chrono_np_create(void)
{
	struct chrono_np *n = calloc(1, sizeof(*n));
	lv_obj_t *b, *bp, *bn;

	if (!n)
		return NULL;
	n->mode = -1;
	n->song_id = -1;
	n->last_elapsed_s = -1;
	n->last_total_s = -1;
	n->last_state = -1;

	n->scr = ui_screen("", NULL);
	lv_obj_set_user_data(n->scr, n);

	/* Outer circular progress bezel (352x352) + 12 inner dial ticks (r=162..170). */
	build_dial_ticks(n->scr, false, false);
	n->bezel = lv_arc_create(n->scr);
	lv_obj_set_size(n->bezel, 352, 352);
	lv_obj_center(n->bezel);
	lv_arc_set_rotation(n->bezel, 270);
	lv_arc_set_bg_angles(n->bezel, 0, 360);
	lv_arc_set_range(n->bezel, 0, 1000);
	lv_obj_set_style_arc_width(n->bezel, 4, LV_PART_MAIN);
	lv_obj_set_style_arc_width(n->bezel, 4, LV_PART_INDICATOR);
	lv_obj_set_style_arc_color(n->bezel, ui_color_border(), LV_PART_MAIN);
	lv_obj_set_style_arc_opa(n->bezel, LV_OPA_70, LV_PART_MAIN);
	lv_obj_set_style_arc_color(n->bezel, ui_color_accent(), LV_PART_INDICATOR);
	lv_obj_set_style_arc_opa(n->bezel, LV_OPA_COVER, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(n->bezel, ui_color_text(), LV_PART_KNOB);
	lv_obj_set_style_bg_opa(n->bezel, LV_OPA_COVER, LV_PART_KNOB);
	lv_obj_set_style_border_width(n->bezel, 1, LV_PART_KNOB);
	lv_obj_set_style_border_color(n->bezel, ui_color_accent(), LV_PART_KNOB);
	lv_obj_set_style_pad_all(n->bezel, 2, LV_PART_KNOB);
	lv_obj_set_clickable(n->bezel, false);

	/* Top volume/output/format strip inside upper dial chord. */
	n->meta_lbl = ui_label(n->scr, &lv_font_montserrat_14, "");
	lv_obj_set_size(n->meta_lbl, 190, lv_font_get_line_height(&lv_font_montserrat_14));
	lv_obj_set_style_text_color(n->meta_lbl, ui_color_muted(), 0);
	lv_obj_set_style_text_align(n->meta_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(n->meta_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_align(n->meta_lbl, LV_ALIGN_TOP_MID, 0, 46);

	/* Centered 128x128 album art / minimal monogram disc. */
	n->disc = lv_obj_create(n->scr);
	lv_obj_remove_style_all(n->disc);
	lv_obj_set_pos(n->disc, DIAL_CX - DISC_PX / 2, DISC_CY - DISC_PX / 2);
	lv_obj_set_size(n->disc, DISC_PX, DISC_PX);
	lv_obj_set_style_radius(n->disc, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_clip_corner(n->disc, true, 0);
	lv_obj_set_style_bg_color(n->disc, ui_color_surface(), 0);
	lv_obj_set_style_bg_opa(n->disc, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(n->disc, 1, 0);
	lv_obj_set_style_border_color(n->disc, ui_color_border(), 0);
	lv_obj_set_scrollable(n->disc, false);
	lv_obj_set_clickable(n->disc, true);
	lv_obj_set_press_lock(n->disc, true);
	lv_obj_add_event_cb(n->disc, np_disc_event, LV_EVENT_ALL, n);

	n->img = lv_image_create(n->disc);
	lv_obj_set_clickable(n->img, false);
	lv_obj_set_hidden(n->img, true);

	n->monogram_ring = make_box(n->disc, 12, 12, DISC_PX - 24, DISC_PX - 24);
	lv_obj_set_style_radius(n->monogram_ring, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_border_width(n->monogram_ring, 1, 0);
	lv_obj_set_style_border_color(n->monogram_ring, ui_color_border(), 0);
	lv_obj_set_style_border_opa(n->monogram_ring, LV_OPA_70, 0);

	n->monogram_lbl = ui_label(n->disc, app.font.big, LV_SYMBOL_AUDIO);
	lv_obj_set_clickable(n->monogram_lbl, false);
	lv_obj_center(n->monogram_lbl);

	/* Flanking 44x44 side buttons (clear of edge swipe zones & inside r = 154 px). */
	np_side_btn(n->scr, 42, 112, LV_SYMBOL_LIST, &lv_font_montserrat_16, np_on_queue, n);
	n->order_btn = np_side_btn(n->scr, 42, 162, "SEQ", &lv_font_montserrat_14, np_on_order, n);
	n->order_lbl = lv_obj_get_child(n->order_btn, 0);
	np_side_btn(n->scr, 274, 112, LV_SYMBOL_BARS, &lv_font_montserrat_16, chrono_np_menu, n);
	n->fav_btn = np_side_btn(n->scr, 274, 162, "", &lv_font_montserrat_20, np_on_fav, n);
	n->fav_on = chrono_heart_icon(n->fav_btn, true);
	n->fav_off = chrono_heart_icon(n->fav_btn, false);
	lv_obj_set_hidden(n->fav_on, true);

	/* Track title & artist / album (dynamic spacing handles all ui.font sizes). */
	int title_h = lv_font_get_line_height(app.font.l);
	int artist_y = 200 + title_h + 1;

	n->title = ui_label(n->scr, app.font.l, "");
	lv_obj_set_size(n->title, 240, title_h);
	lv_obj_set_style_text_color(n->title, ui_color_text(), 0);
	lv_obj_set_style_text_align(n->title, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(n->title, ui_marquee_mode(false));
	lv_obj_align(n->title, LV_ALIGN_TOP_MID, 0, 200);

	n->artist = ui_label(n->scr, app.font.s, "");
	lv_obj_set_size(n->artist, 224, lv_font_get_line_height(app.font.s));
	lv_obj_set_style_text_color(n->artist, ui_color_muted(), 0);
	lv_obj_set_style_text_align(n->artist, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(n->artist, ui_marquee_mode(false));
	lv_obj_align(n->artist, LV_ALIGN_TOP_MID, 0, artist_y);

	/* Thin elapsed / remaining numerals. */
	n->elapsed_lbl = ui_label(n->scr, &lv_font_montserrat_14, "");
	lv_obj_set_size(n->elapsed_lbl, 84, lv_font_get_line_height(&lv_font_montserrat_14));
	lv_obj_set_pos(n->elapsed_lbl, 92, 250);
	lv_obj_set_style_text_align(n->elapsed_lbl, LV_TEXT_ALIGN_RIGHT, 0);
	lv_obj_set_style_text_color(n->elapsed_lbl, ui_color_text(), 0);

	n->rem_lbl = ui_label(n->scr, &lv_font_montserrat_14, "");
	lv_obj_set_size(n->rem_lbl, 84, lv_font_get_line_height(&lv_font_montserrat_14));
	lv_obj_set_pos(n->rem_lbl, 184, 250);
	lv_obj_set_style_text_align(n->rem_lbl, LV_TEXT_ALIGN_LEFT, 0);
	lv_obj_set_style_text_color(n->rem_lbl, ui_color_muted(), 0);

	/* Clean transport row inside safe area (r_max = 162.9 px). */
	bp = ui_round_button(n->scr, LV_SYMBOL_PREV, 46, np_on_ctl, (void *)0);
	lv_obj_set_pos(bp, 95, 273);
	style_pill_surface(bp, LV_RADIUS_CIRCLE, true);
	lv_obj_set_style_text_font(lv_obj_get_child(bp, 0), &lv_font_montserrat_16, 0);
	lv_obj_set_style_text_color(lv_obj_get_child(bp, 0), ui_color_text(), 0);

	b = ui_round_button(n->scr, LV_SYMBOL_PLAY, 52, np_on_ctl, (void *)1);
	lv_obj_set_pos(b, 154, 270);
	lv_obj_set_style_bg_color(b, ui_color_accent(), 0);
	lv_obj_set_style_bg_color(b, ui_color_raised(), LV_STATE_PRESSED);
	lv_obj_set_style_border_width(b, 0, 0);
	n->play_btn = b;
	n->play_lbl = lv_obj_get_child(b, 0);
	lv_obj_set_style_text_font(n->play_lbl, &lv_font_montserrat_20, 0);
	lv_obj_set_style_text_color(n->play_lbl, ui_color_on_accent(), 0);
	chrono_style_focus(b, 2);

	bn = ui_round_button(n->scr, LV_SYMBOL_NEXT, 46, np_on_ctl, (void *)2);
	lv_obj_set_pos(bn, 219, 273);
	style_pill_surface(bn, LV_RADIUS_CIRCLE, true);
	lv_obj_set_style_text_font(lv_obj_get_child(bn, 0), &lv_font_montserrat_16, 0);
	lv_obj_set_style_text_color(lv_obj_get_child(bn, 0), ui_color_text(), 0);

	np_on_event(EV_SONG | EV_COVER | EV_STATUS | EV_SETTINGS | EV_SYS | EV_VOLUME, n);
	app_listen(n->scr, EV_STATUS | EV_SONG | EV_COVER | EV_SECOND | EV_SETTINGS | EV_SYS | EV_VOLUME,
		   np_on_event, n);
	lv_obj_add_event_cb(n->scr, np_lifecycle, LV_EVENT_SCREEN_UNLOADED, n);
	lv_obj_add_event_cb(n->scr, np_lifecycle, LV_EVENT_DELETE, n);
	return n->scr;
}

void chrono_np_shown(lv_obj_t *scr)
{
	struct chrono_np *n = scr ? lv_obj_get_user_data(scr) : NULL;

	if (!n)
		return;
	n->song_id = app.mpd.song_id;
	np_on_event(EV_SONG | EV_COVER | EV_STATUS | EV_SETTINGS | EV_SYS | EV_VOLUME, n);
}

/* =========================== LOCK SCREEN ================================== */

struct chrono_lock {
	lv_obj_t *root, *content;
	lv_obj_t *bat_lbl, *clock_lbl, *ampm_lbl, *date_lbl;
	lv_obj_t *cover_solo, *cover_solo_img;
	lv_obj_t *song_pill, *badge, *badge_img, *badge_dot, *song_lbl, *artist_lbl;
	lv_obj_t *hint_lbl;
	int press_y;
	int last_min, last_24h, last_valid, last_show_time, last_show_date, last_unsync;
	int last_state;
	int cover_y, cover_s;
	char last_bat[48], last_date[64], last_title[260], last_artist[260];
	const lv_image_dsc_t *badge_src, *solo_src;
};

static struct chrono_lock *cur_lock;

static void lock_set_cover(lv_obj_t *img, const lv_image_dsc_t *c, const lv_image_dsc_t **prev, int px)
{
	int w;

	if (!c) {
		*prev = NULL;
		return;
	}
	if (c == *prev)
		return;
	*prev = c;
	w = c->header.w ? c->header.w : 360;
	lv_image_set_src(img, c);
	lv_image_set_scale(img, (256 * px + w - 1) / w);
	lv_obj_center(img);
}

static void lock_refresh(void)
{
	struct chrono_lock *l = cur_lock;
	time_t now = time(NULL);
	struct tm tm = { 0 };
	bool synced = access(disc_run_path("time.synced"), F_OK) == 0;
	const char *unsynced = set_get("lock.unsynced");
	bool valid;
	int show_time, show_date, unsync_mode, use_24h;
	bool show_bat, show_song, show_cov;
	const lv_image_dsc_t *c;
	char bbuf[48];

	if (!l || lv_obj_is_hidden(l->root))
		return;

	localtime_r(&now, &tm);
	valid = tm.tm_year >= 125 && (synced || strcmp(unsynced, "hide") != 0);
	show_time = (valid && set_get_bool("lock.time")) ? 1 : 0;
	show_date = (valid && set_get_bool("lock.date")) ? 1 : 0;
	unsync_mode = (!synced && !strcmp(unsynced, "mark")) ? 1 : 0;
	use_24h = set_get_bool("time.24h") ? 1 : 0;

	if (tm.tm_min != l->last_min || use_24h != l->last_24h ||
	    (int)valid != l->last_valid || show_time != l->last_show_time ||
	    show_date != l->last_show_date || unsync_mode != l->last_unsync) {
		int idx = ((tm.tm_hour * 60) + tm.tm_min) % 12;
		char cbuf[20], ampm[8], dbuf[64];

		lv_obj_set_pos(l->content, pixel_shifts[idx][0], pixel_shifts[idx][1]);
		lv_obj_set_hidden(l->clock_lbl, !show_time);
		if (show_time) {
			format_clock_pair(&tm, use_24h != 0, tm.tm_year >= 125,
					  cbuf, sizeof(cbuf), ampm, sizeof(ampm));
			if (unsync_mode && strlen(cbuf) + 2 < sizeof(cbuf))
				strcat(cbuf, "?");
			set_text_if_changed(l->clock_lbl, cbuf);
			set_text_if_changed(l->ampm_lbl, ampm);
			layout_clock_labels(l->clock_lbl, l->ampm_lbl, 56, -12);
		} else {
			lv_obj_set_hidden(l->ampm_lbl, true);
		}
		lv_obj_set_hidden(l->date_lbl, !show_date);
		if (show_date) {
			int date_y = show_time ? 134 : 56;
			strftime(dbuf, sizeof(dbuf), "%a · %d %b", &tm);
			if (strcmp(dbuf, l->last_date) != 0) {
				snprintf(l->last_date, sizeof(l->last_date), "%s", dbuf);
				set_text_if_changed(l->date_lbl, dbuf);
			}
			lv_obj_align(l->date_lbl, LV_ALIGN_TOP_MID, 0, date_y);
		}
		l->last_min = tm.tm_min;
		l->last_24h = use_24h;
		l->last_valid = (int)valid;
		l->last_show_time = show_time;
		l->last_show_date = show_date;
		l->last_unsync = unsync_mode;
	}

	show_bat = set_get_bool("lock.battery") && (app.bat.valid || app.sys.bt_bat >= 0);
	lv_obj_set_hidden(l->bat_lbl, !show_bat);
	if (show_bat) {
		format_battery_line(bbuf, sizeof(bbuf));
		if (strcmp(bbuf, l->last_bat) != 0) {
			snprintf(l->last_bat, sizeof(l->last_bat), "%s", bbuf);
			set_text_if_changed(l->bat_lbl, bbuf);
		}
	}

	show_song = set_get_bool("lock.song") && app.mpd.cur.uri[0] != 0;
	c = cover_current();
	show_cov = set_get_bool("lock.cover") && c != NULL;

	lv_obj_set_hidden(l->song_pill, !show_song);
	if (show_song) {
		const struct song *s = &app.mpd.cur;
		const char *title = s->title[0] ? s->title : s->uri;
		bool has_artist = s->artist[0] != 0;
		lv_label_long_mode_t marquee = ui_marquee_mode(true);

		set_marquee_if_changed(l->song_lbl, marquee);
		set_marquee_if_changed(l->artist_lbl, marquee);
		if (strcmp(title, l->last_title) != 0) {
			snprintf(l->last_title, sizeof(l->last_title), "%s", title);
			set_text_if_changed(l->song_lbl, title);
		}
		if (strcmp(s->artist, l->last_artist) != 0) {
			snprintf(l->last_artist, sizeof(l->last_artist), "%s", s->artist);
			set_text_if_changed(l->artist_lbl, s->artist);
		}
		lv_obj_set_hidden(l->artist_lbl, !has_artist);
		if (has_artist) {
			lv_obj_align(l->song_lbl, LV_ALIGN_TOP_LEFT, 56, 6);
			lv_obj_align(l->artist_lbl, LV_ALIGN_BOTTOM_LEFT, 56, -6);
		} else {
			lv_obj_align(l->song_lbl, LV_ALIGN_LEFT_MID, 56, 0);
		}

		lv_obj_set_hidden(l->badge_img, !show_cov);
		lv_obj_set_hidden(l->badge_dot, show_cov);
		if (show_cov) {
			lock_set_cover(l->badge_img, c, &l->badge_src, 36);
		} else if (l->last_state != (int)app.mpd.state) {
			l->last_state = (int)app.mpd.state;
			lv_obj_set_style_bg_color(l->badge_dot,
						  app.mpd.state == PS_PLAY ? ui_color_accent() :
						  lv_color_hex(DIM_MUTED_HEX),
						  0);
		}
	}

	lv_obj_set_hidden(l->cover_solo, show_song || !show_cov);
	if (!show_song && show_cov) {
		int cy = show_date ? 162 : (show_time ? 148 : 112);

		lv_obj_align(l->cover_solo, LV_ALIGN_TOP_MID, 0, cy);
		lock_set_cover(l->cover_solo_img, c, &l->solo_src, 84);
		l->cover_y = cy;
		l->cover_s = 84;
	} else if (show_song && show_cov) {
		l->cover_y = 236 + (56 - 36) / 2;
		l->cover_s = 36;
	} else {
		l->cover_y = 0;
		l->cover_s = 0;
	}
}

static void lock_on_event(uint32_t evs, void *ctx)
{
	(void)evs;
	(void)ctx;
	lock_refresh();
}

static void lock_touch(lv_event_t *e)
{
	struct chrono_lock *l = cur_lock;
	lv_point_t p;
	lv_event_code_t c = lv_event_get_code(e);

	if (!l || !lv_indev_active())
		return;
	lv_indev_get_point(lv_indev_active(), &p);
	if (c == LV_EVENT_PRESSED) {
		l->press_y = p.y;
		sysc_send("screen activity");
	} else if (c == LV_EVENT_RELEASED && l->press_y - p.y >= UNLOCK_PX) {
		app.sys.locked = false;
		chrono_lock_update();
		sysc_send("screen unlock");
	}
}

static void lock_deleted(lv_event_t *e)
{
	struct chrono_lock *l = lv_event_get_user_data(e);

	if (cur_lock == l)
		cur_lock = NULL;
	free(l);
}

void chrono_lock_init(void)
{
	struct chrono_lock *l = calloc(1, sizeof(*l));

	if (!l)
		return;
	l->last_min = -1;
	l->last_24h = -1;
	l->last_valid = -1;
	l->last_show_time = -1;
	l->last_show_date = -1;
	l->last_unsync = -1;
	l->last_state = -1;

	l->root = lv_obj_create(lv_layer_top());
	lv_obj_remove_style_all(l->root);
	lv_obj_set_size(l->root, SCR_W, SCR_H);
	lv_obj_set_style_radius(l->root, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_clip_corner(l->root, true, 0);
	lv_obj_set_style_bg_color(l->root, lv_color_hex(DIM_BG_HEX), 0);
	lv_obj_set_style_bg_opa(l->root, LV_OPA_COVER, 0);
	lv_obj_set_scrollable(l->root, false);
	lv_obj_add_event_cb(l->root, lock_touch, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(l->root, lock_touch, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(l->root, lock_deleted, LV_EVENT_DELETE, l);

	build_dial_ticks(l->root, false, true);

	l->content = make_box(l->root, 0, 0, SCR_W, SCR_H);

	l->bat_lbl = ui_label(l->content, &lv_font_montserrat_14, "");
	lv_obj_set_clickable(l->bat_lbl, false);
	lv_obj_set_style_text_color(l->bat_lbl, lv_color_hex(DIM_SUBTLE_HEX), 0);
	lv_obj_align(l->bat_lbl, LV_ALIGN_TOP_MID, 0, 28);

	l->clock_lbl = ui_label(l->content, app.font.clock, "");
	lv_obj_set_clickable(l->clock_lbl, false);
	lv_obj_set_style_text_color(l->clock_lbl, lv_color_hex(DIM_TEXT_HEX), 0);
	lv_obj_align(l->clock_lbl, LV_ALIGN_TOP_MID, 0, 56);

	l->ampm_lbl = ui_label(l->content, app.font.s, "");
	lv_obj_set_clickable(l->ampm_lbl, false);
	lv_obj_set_style_text_color(l->ampm_lbl, lv_color_hex(DIM_SUBTLE_HEX), 0);
	lv_obj_set_hidden(l->ampm_lbl, true);

	l->date_lbl = ui_label(l->content, app.font.s, "");
	lv_obj_set_clickable(l->date_lbl, false);
	lv_obj_set_style_text_color(l->date_lbl, lv_color_hex(DIM_MUTED_HEX), 0);
	lv_obj_align(l->date_lbl, LV_ALIGN_TOP_MID, 0, 134);

	l->cover_solo = make_box(l->content, (SCR_W - 84) / 2, 162, 84, 84);
	lv_obj_set_style_radius(l->cover_solo, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_clip_corner(l->cover_solo, true, 0);
	lv_obj_set_style_border_width(l->cover_solo, 1, 0);
	lv_obj_set_style_border_color(l->cover_solo, lv_color_hex(DIM_BORDER_HEX), 0);
	l->cover_solo_img = lv_image_create(l->cover_solo);
	lv_obj_set_clickable(l->cover_solo_img, false);
	lv_obj_set_hidden(l->cover_solo, true);

	l->song_pill = make_box(l->content, 68, 236, 224, 56);
	lv_obj_set_style_radius(l->song_pill, 16, 0);
	lv_obj_set_style_bg_color(l->song_pill, lv_color_hex(DIM_SURFACE_HEX), 0);
	lv_obj_set_style_bg_opa(l->song_pill, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(l->song_pill, 1, 0);
	lv_obj_set_style_border_color(l->song_pill, lv_color_hex(DIM_BORDER_HEX), 0);

	l->badge = make_box(l->song_pill, 10, 10, 36, 36);
	lv_obj_set_style_radius(l->badge, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_clip_corner(l->badge, true, 0);
	lv_obj_set_style_border_width(l->badge, 1, 0);
	lv_obj_set_style_border_color(l->badge, lv_color_hex(DIM_BORDER_HEX), 0);

	l->badge_img = lv_image_create(l->badge);
	lv_obj_set_clickable(l->badge_img, false);

	l->badge_dot = make_box(l->badge, 13, 13, 10, 10);
	lv_obj_set_style_radius(l->badge_dot, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(l->badge_dot, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_color(l->badge_dot, lv_color_hex(DIM_MUTED_HEX), 0);

	l->song_lbl = ui_label(l->song_pill, app.font.m, "");
	lv_obj_set_clickable(l->song_lbl, false);
	lv_obj_set_size(l->song_lbl, 156, lv_font_get_line_height(app.font.m));
	lv_obj_set_style_text_color(l->song_lbl, lv_color_hex(DIM_TEXT_HEX), 0);
	lv_label_set_long_mode(l->song_lbl, ui_marquee_mode(false));

	l->artist_lbl = ui_label(l->song_pill, app.font.s, "");
	lv_obj_set_clickable(l->artist_lbl, false);
	lv_obj_set_size(l->artist_lbl, 156, lv_font_get_line_height(app.font.s));
	lv_obj_align(l->artist_lbl, LV_ALIGN_BOTTOM_LEFT, 56, -6);
	lv_obj_set_style_text_color(l->artist_lbl, lv_color_hex(DIM_MUTED_HEX), 0);
	lv_label_set_long_mode(l->artist_lbl, ui_marquee_mode(false));

	l->hint_lbl = ui_label(l->root, &lv_font_montserrat_14, "");
	lv_label_set_text_fmt(l->hint_lbl, "%s %s", LV_SYMBOL_UP, tr("swipe up"));
	lv_obj_set_clickable(l->hint_lbl, false);
	lv_obj_set_style_text_color(l->hint_lbl, lv_color_hex(DIM_HINT_HEX), 0);
	lv_obj_align(l->hint_lbl, LV_ALIGN_TOP_MID, 0, 316);

	cur_lock = l;
	app_listen(l->root, EV_SECOND | EV_SONG | EV_STATUS | EV_BAT | EV_SYS | EV_COVER | EV_SETTINGS,
		   lock_on_event, NULL);
	lv_obj_set_hidden(l->root, true);
}

void chrono_lock_update(void)
{
	struct chrono_lock *l = cur_lock;
	bool show = app.sys.locked && app.sys.screen_on && app.sys.connected;

	if (!l)
		return;
	lv_obj_set_hidden(l->root, !show);
	status_set_visible(!show);
	if (show) {
		ui_modal_close_all();
		shade_close();
		lv_obj_move_foreground(l->root);
		l->badge_src = NULL;
		l->solo_src = NULL;
		l->last_min = -1;
		l->last_state = -1;
		lock_refresh();
	}
}

int chrono_lock_cover_px(int *y)
{
	struct chrono_lock *l = cur_lock;

	*y = l ? l->cover_y : 0;
	return l && !lv_obj_is_hidden(l->root) ? l->cover_s : 0;
}

/* =========================== SCREENSAVER ================================== */

struct chrono_saver {
	lv_obj_t *root, *content;
	lv_obj_t *clock_lbl, *ampm_lbl, *rule, *date_lbl, *song_lbl;
	int last_min, last_24h, last_valid, last_playing;
	char last_date[64], last_song[280];
};

static void saver_refresh(uint32_t evs, void *ctx)
{
	struct chrono_saver *s = ctx;
	time_t now = time(NULL);
	struct tm tm = { 0 };
	int use_24h = set_get_bool("time.24h") ? 1 : 0;
	int valid, mode = 0;

	(void)evs;
	if (!s || !app.sys.screen_on || app.sys.shutting_down)
		return;
	valid = (localtime_r(&now, &tm) && tm.tm_year >= 125) ? 1 : 0;

	if (tm.tm_min != s->last_min || use_24h != s->last_24h || valid != s->last_valid) {
		int idx = ((tm.tm_hour * 60) + tm.tm_min) % 12;
		char cbuf[16], ampm[8];

		lv_obj_set_pos(s->content, pixel_shifts[idx][0], pixel_shifts[idx][1]);
		format_clock_pair(&tm, use_24h != 0, valid != 0, cbuf, sizeof(cbuf), ampm, sizeof(ampm));
		set_text_if_changed(s->clock_lbl, cbuf);
		set_text_if_changed(s->ampm_lbl, ampm);
		layout_clock_labels(s->clock_lbl, s->ampm_lbl, 118, -12);

		if (!valid) {
			lv_obj_set_hidden(s->date_lbl, true);
			s->last_date[0] = 0;
		} else {
			char dbuf[sizeof(s->last_date)];

			strftime(dbuf, sizeof(dbuf), "%a · %d %b", &tm);
			if (strcmp(dbuf, s->last_date) != 0) {
				snprintf(s->last_date, sizeof(s->last_date), "%s", dbuf);
				set_text_if_changed(s->date_lbl, dbuf);
			}
			lv_obj_set_hidden(s->date_lbl, false);
		}
		s->last_min = tm.tm_min;
		s->last_24h = use_24h;
		s->last_valid = valid;
	}

	if (app.mpd.cur.uri[0]) {
		if (app.mpd.state == PS_PLAY)
			mode = 1;
		else if (app.mpd.state == PS_PAUSE)
			mode = 2;
	}
	if (!mode) {
		if (s->last_playing != 0) {
			s->last_playing = 0;
			s->last_song[0] = 0;
			lv_obj_set_hidden(s->rule, true);
			lv_obj_set_hidden(s->song_lbl, true);
		}
		return;
	}
	const char *title = app.mpd.cur.title[0] ? app.mpd.cur.title : app.mpd.cur.uri;
	char buf[sizeof(s->last_song)];

	if (app.mpd.cur.artist[0])
		snprintf(buf, sizeof(buf), "%s  %.150s — %.100s",
			 mode == 1 ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE, title, app.mpd.cur.artist);
	else
		snprintf(buf, sizeof(buf), "%s  %.260s",
			 mode == 1 ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE, title);

	if (mode != s->last_playing || strcmp(buf, s->last_song) != 0) {
		s->last_playing = mode;
		snprintf(s->last_song, sizeof(s->last_song), "%s", buf);
		set_text_if_changed(s->song_lbl, buf);
		lv_obj_set_hidden(s->rule, false);
		lv_obj_set_hidden(s->song_lbl, false);
	}
}

static void saver_deleted(lv_event_t *e)
{
	free(lv_event_get_user_data(e));
}

void chrono_saver_content(lv_obj_t *root)
{
	struct chrono_saver *s = calloc(1, sizeof(*s));

	if (!s)
		return;
	s->root = root;
	s->last_min = -1;
	s->last_24h = -1;
	s->last_valid = -1;
	s->last_playing = -1;

	/* Pitch-black OLED background with 12 ultra-dim dial index ticks. */
	lv_obj_set_style_bg_color(root, lv_color_hex(DIM_BG_HEX), 0);
	build_dial_ticks(root, false, true);

	s->content = make_box(root, 0, 0, SCR_W, SCR_H);

	s->clock_lbl = ui_label(s->content, app.font.clock, "");
	lv_obj_set_clickable(s->clock_lbl, false);
	lv_obj_set_style_text_color(s->clock_lbl, lv_color_hex(DIM_TEXT_HEX), 0);
	lv_obj_set_style_text_opa(s->clock_lbl, LV_OPA_90, 0);
	lv_obj_align(s->clock_lbl, LV_ALIGN_TOP_MID, 0, 118);

	s->ampm_lbl = ui_label(s->content, app.font.s, "");
	lv_obj_set_clickable(s->ampm_lbl, false);
	lv_obj_set_style_text_color(s->ampm_lbl, lv_color_hex(DIM_SUBTLE_HEX), 0);
	lv_obj_set_hidden(s->ampm_lbl, true);

	s->date_lbl = ui_label(s->content, app.font.s, "");
	lv_obj_set_clickable(s->date_lbl, false);
	lv_obj_set_style_text_color(s->date_lbl, lv_color_hex(DIM_MUTED_HEX), 0);
	lv_obj_align(s->date_lbl, LV_ALIGN_TOP_MID, 0, 198);

	s->rule = make_box(s->content, (SCR_W - 28) / 2, 228, 28, 1);
	lv_obj_set_style_bg_color(s->rule, ui_color_accent(), 0);
	lv_obj_set_style_bg_opa(s->rule, LV_OPA_60, 0);
	lv_obj_set_hidden(s->rule, true);

	s->song_lbl = ui_label(s->content, &lv_font_montserrat_14, "");
	lv_obj_set_clickable(s->song_lbl, false);
	lv_obj_set_size(s->song_lbl, 204, lv_font_get_line_height(&lv_font_montserrat_14));
	lv_label_set_long_mode(s->song_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_align(s->song_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(s->song_lbl, lv_color_hex(DIM_MUTED_HEX), 0);
	lv_obj_align(s->song_lbl, LV_ALIGN_TOP_MID, 0, 238);
	lv_obj_set_hidden(s->song_lbl, true);

	saver_refresh(0, s);
	app_listen(root, EV_SECOND | EV_SONG | EV_SETTINGS, saver_refresh, s);
	lv_obj_add_event_cb(root, saver_deleted, LV_EVENT_DELETE, s);
}
