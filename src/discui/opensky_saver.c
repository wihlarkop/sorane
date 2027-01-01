/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Open Sky Constellation Clock Screensaver.
 * Pure-LVGL, zero animation loops, minimal minute-based updates with gentle
 * pixel shift to protect OLED/LCD panels from image retention.
 */
#include "ui.h"
#include "gif_saver.h"
#include "scr_desk.h"

#include <disc/settings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SAVER_BG_HEX          0x050B14U
#define SAVER_LINE_HEX        0x8FB6DCU
#define SAVER_STAR_HEX        0xDCEBFFU
#define SAVER_STAR_HERO_HEX   0xF0F6FFU
#define SAVER_STAR_HALO_HEX   0xA8CCF0U
#define SAVER_CLOCK_HEX       0xE6EFFAU
#define SAVER_AMPM_HEX        0x93AECBU
#define SAVER_DATE_HEX        0x8DA7C4U
#define SAVER_SONG_HEX        0x7E99B8U

#define CLOCK_Y               130
#define DATE_Y                210
#define DIV_Y                 240
#define SONG_Y                250
#define SONG_W                196

struct star_pt {
	int16_t x, y;
	uint8_t d;
	uint8_t opa;
	uint8_t accent; /* 0: plain dot, 1: soft halo ring, 2: delicate cross */
};

struct line_seg {
	lv_point_precise_t pts[2];
	uint8_t opa;
};

struct saver {
	lv_obj_t *root;
	lv_obj_t *sky_group;
	lv_obj_t *content;
	lv_obj_t *clock_lbl;
	lv_obj_t *ampm_lbl;
	lv_obj_t *date_lbl;
	lv_obj_t *div_line;
	lv_obj_t *song_row;
	lv_obj_t *song_icon;
	lv_obj_t *song_lbl;
	int last_min;
	int last_24h;
	int last_valid;
	int last_playing; /* -1: unset, 0: hidden, 1: playing, 2: paused */
	char last_date[64];
	char last_song[280];
};

static struct saver *cur_saver;
static int64_t last_activity_ms;

/* Constellation anchor stars and quiet perimeter dust (all inside r <= 157). */
static const struct star_pt stars[] = {
	/* Primary upper asymmetric constellation (Northern Crown / Lyra inspired) */
	{  82, 102, 2, 150, 0 }, /* 0 */
	{ 118,  70, 3, 220, 1 }, /* 1 */
	{ 156,  76, 2, 175, 0 }, /* 2 */
	{ 188,  48, 3, 238, 2 }, /* 3 hero zenith star */
	{ 234,  62, 2, 168, 0 }, /* 4 */
	{ 268,  92, 2, 152, 0 }, /* 5 */
	{ 206,  98, 2, 128, 0 }, /* 6 */

	/* Lower-right subtle constellation echo */
	{ 230, 314, 2, 136, 0 }, /* 7 */
	{ 260, 294, 3, 200, 1 }, /* 8 */
	{ 288, 276, 2, 150, 0 }, /* 9 */
	{ 256, 268, 1, 122, 0 }, /* 10 */

	/* Lower-left quiet binary pair */
	{ 104, 292, 2, 138, 0 }, /* 11 */
	{ 138, 314, 2, 122, 0 }, /* 12 */

	/* Faint unlinked perimeter starlight */
	{  56, 148, 1,  96, 0 },
	{  44, 186, 2, 116, 0 },
	{  62, 232, 1,  88, 0 },
	{  86, 264, 1, 106, 0 },
	{ 168, 326, 1,  92, 0 },
	{ 194, 330, 2, 108, 0 },
	{ 302, 134, 2, 116, 0 },
	{ 314, 184, 1,  92, 0 },
	{ 304, 228, 2, 106, 0 },
	{ 146,  36, 1,  98, 0 },
	{ 254,  42, 1,  92, 0 },
	{  92,  54, 1,  86, 0 },
	{ 290, 256, 1,  82, 0 },
	{  68, 128, 1,  78, 0 },
};

/* Whisper-thin 1 px hairlines connecting constellation stars. */
static const struct line_seg edges[] = {
	/* Upper arc */
	{ { {  82, 102 }, { 118,  70 } }, 50 },
	{ { { 118,  70 }, { 156,  76 } }, 52 },
	{ { { 156,  76 }, { 188,  48 } }, 56 },
	{ { { 188,  48 }, { 234,  62 } }, 50 },
	{ { { 234,  62 }, { 268,  92 } }, 44 },
	/* Upper delicate triangle */
	{ { { 156,  76 }, { 206,  98 } }, 40 },
	{ { { 206,  98 }, { 188,  48 } }, 40 },
	/* Lower-right echo */
	{ { { 230, 314 }, { 260, 294 } }, 38 },
	{ { { 260, 294 }, { 288, 276 } }, 38 },
	{ { { 260, 294 }, { 256, 268 } }, 32 },
	/* Lower-left quiet pair */
	{ { { 104, 292 }, { 138, 314 } }, 34 },
};

/* Gentle 12-minute loop for image-retention protection (+/-4 px x, +/-3 px y). */
static const int8_t pixel_shifts[12][2] = {
	{  0,  0 }, {  2, -1 }, {  4, -2 }, {  3,  0 },
	{  4,  2 }, {  2,  3 }, {  0,  2 }, { -2,  3 },
	{ -4,  2 }, { -3,  0 }, { -4, -2 }, { -2, -1 },
};

static bool lock_visible(void)
{
	return app.sys.locked && app.sys.screen_on && app.sys.connected;
}

static lv_obj_t *make_layer_obj(lv_obj_t *parent, int x, int y, int w, int h)
{
	lv_obj_t *o = lv_obj_create(parent);

	lv_obj_remove_style_all(o);
	lv_obj_set_clickable(o, false);
	lv_obj_set_scrollable(o, false);
	lv_obj_set_pos(o, x, y);
	lv_obj_set_size(o, w, h);
	return o;
}

static void add_dot(lv_obj_t *parent, int cx, int cy, int d, uint32_t hex, lv_opa_t opa)
{
	int r = d / 2;
	lv_obj_t *o = make_layer_obj(parent, cx - r, cy - r, d, d);

	lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(o, lv_color_hex(hex), 0);
	lv_obj_set_style_bg_opa(o, opa, 0);
}

static void build_constellation(lv_obj_t *parent)
{
	for (size_t i = 0; i < sizeof(edges) / sizeof(edges[0]); i++) {
		lv_obj_t *line = lv_line_create(parent);

		lv_line_set_points(line, edges[i].pts, 2);
		lv_obj_set_clickable(line, false);
		lv_obj_set_style_line_width(line, 1, 0);
		lv_obj_set_style_line_color(line, lv_color_hex(SAVER_LINE_HEX), 0);
		lv_obj_set_style_line_opa(line, edges[i].opa, 0);
	}

	for (size_t i = 0; i < sizeof(stars) / sizeof(stars[0]); i++) {
		const struct star_pt *st = &stars[i];

		if (st->accent == 1) {
			lv_obj_t *halo = make_layer_obj(parent, st->x - 4, st->y - 4, 9, 9);

			lv_obj_set_style_radius(halo, LV_RADIUS_CIRCLE, 0);
			lv_obj_set_style_bg_color(halo, lv_color_hex(SAVER_STAR_HALO_HEX), 0);
			lv_obj_set_style_bg_opa(halo, 26, 0);
		} else if (st->accent == 2) {
			lv_obj_t *h = make_layer_obj(parent, st->x - 5, st->y, 11, 1);
			lv_obj_t *v = make_layer_obj(parent, st->x, st->y - 5, 1, 11);

			lv_obj_set_style_bg_color(h, lv_color_hex(SAVER_STAR_HERO_HEX), 0);
			lv_obj_set_style_bg_opa(h, 68, 0);
			lv_obj_set_style_bg_color(v, lv_color_hex(SAVER_STAR_HERO_HEX), 0);
			lv_obj_set_style_bg_opa(v, 68, 0);
		}
		add_dot(parent, st->x, st->y, st->d, st->accent == 2 ? SAVER_STAR_HERO_HEX : SAVER_STAR_HEX, st->opa);
	}
}

static void refresh_song(struct saver *s)
{
	char buf[sizeof(s->last_song)];
	int mode = 0;
	const char *title;

	if (app.mpd.cur.uri[0]) {
		if (app.mpd.state == PS_PLAY)
			mode = 1;
		else if (app.mpd.state == PS_PAUSE)
			mode = 2;
	}
	if (!mode) {
		if (s->last_playing == 0)
			return;
		s->last_playing = 0;
		s->last_song[0] = 0;
		lv_obj_set_hidden(s->div_line, true);
		lv_obj_set_hidden(s->song_row, true);
		return;
	}
	title = app.mpd.cur.title[0] ? app.mpd.cur.title : app.mpd.cur.uri;
	if (app.mpd.cur.artist[0])
		snprintf(buf, sizeof(buf), "%.160s - %.110s", title, app.mpd.cur.artist);
	else
		snprintf(buf, sizeof(buf), "%.270s", title);

	if (s->last_playing == mode && !strcmp(buf, s->last_song))
		return;
	s->last_playing = mode;
	snprintf(s->last_song, sizeof(s->last_song), "%s", buf);
	lv_label_set_text(s->song_icon, mode == 1 ? LV_SYMBOL_AUDIO : LV_SYMBOL_PAUSE);
	lv_label_set_text(s->song_lbl, buf);
	lv_obj_set_hidden(s->div_line, false);
	lv_obj_set_hidden(s->song_row, false);
}

static void refresh(struct saver *s)
{
	time_t now = time(NULL);
	struct tm tm;
	int use_24h = set_get_bool("time.24h") ? 1 : 0;
	int valid;
	int sx, sy;

	localtime_r(&now, &tm);
	valid = tm.tm_year >= 125 ? 1 : 0;

	if (tm.tm_min != s->last_min || use_24h != s->last_24h || valid != s->last_valid) {
		int idx = ((tm.tm_hour * 60) + tm.tm_min) % 12;

		sx = pixel_shifts[idx][0];
		sy = pixel_shifts[idx][1];
		lv_obj_set_pos(s->sky_group, sx / 2, sy / 2);
		lv_obj_set_pos(s->content, sx, sy);

		if (!valid) {
			lv_label_set_text(s->clock_lbl, "--:--");
			lv_obj_align(s->clock_lbl, LV_ALIGN_TOP_MID, 0, CLOCK_Y);
			lv_obj_set_hidden(s->ampm_lbl, true);
			lv_obj_set_hidden(s->date_lbl, true);
			s->last_date[0] = 0;
		} else {
			char cbuf[16];
			char dbuf[sizeof(s->last_date)];

			if (use_24h) {
				strftime(cbuf, sizeof(cbuf), "%H:%M", &tm);
				lv_label_set_text(s->clock_lbl, cbuf);
				lv_obj_align(s->clock_lbl, LV_ALIGN_TOP_MID, 0, CLOCK_Y);
				lv_obj_set_hidden(s->ampm_lbl, true);
			} else {
				const char *p = cbuf;

				strftime(cbuf, sizeof(cbuf), "%I:%M", &tm);
				if (p[0] == '0')
					p++;
				lv_label_set_text(s->clock_lbl, p);
				lv_label_set_text(s->ampm_lbl, tm.tm_hour >= 12 ? "PM" : "AM");
				lv_obj_set_hidden(s->ampm_lbl, false);
				/* Slight left nudge balances clock + AM/PM visually around center. */
				lv_obj_align(s->clock_lbl, LV_ALIGN_TOP_MID, -13, CLOCK_Y);
				lv_obj_update_layout(s->clock_lbl);
				lv_obj_align_to(s->ampm_lbl, s->clock_lbl, LV_ALIGN_OUT_RIGHT_BOTTOM, 5, -13);
			}

			strftime(dbuf, sizeof(dbuf), "%A, %d %B", &tm);
			if (strcmp(dbuf, s->last_date)) {
				snprintf(s->last_date, sizeof(s->last_date), "%s", dbuf);
				lv_label_set_text(s->date_lbl, dbuf);
			}
			lv_obj_set_hidden(s->date_lbl, false);
		}
		s->last_min = tm.tm_min;
		s->last_24h = use_24h;
		s->last_valid = valid;
	}

	refresh_song(s);
}

static void on_event(uint32_t evs, void *ctx)
{
	struct saver *s = ctx;

	(void)evs;
	if (!s || s != cur_saver)
		return;
	refresh(s);
}

static void on_touch(lv_event_t *e)
{
	struct saver *s = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);

	if (!s || s != cur_saver)
		return;
	if (code == LV_EVENT_PRESSED) {
		sysc_send("screen activity");
	} else if (code == LV_EVENT_RELEASED) {
		opensky_saver_close();
	}
}

static void on_delete(lv_event_t *e)
{
	struct saver *s = lv_event_get_user_data(e);

	if (!s)
		return;
	if (cur_saver == s)
		cur_saver = NULL;
	free(s);
}

void opensky_saver_open(void)
{
	struct saver *s;
	const struct ui_theme *theme = ui_theme_current();

	if (!(theme->caps & UI_THEME_SKY) && !theme->saver_content && !gif_saver_selected())
		return;
	if (app.sys.shutting_down || !app.sys.screen_on)
		return;
	if (cur_saver) {
		lv_obj_move_foreground(cur_saver->root);
		status_set_visible(false);
		if (!theme->saver_content)
			refresh(cur_saver);
		return;
	}

	s = calloc(1, sizeof(*s));
	if (!s)
		return;
	s->last_min = -1;
	s->last_24h = -1;
	s->last_valid = -1;
	s->last_playing = -1;

	s->root = lv_obj_create(lv_layer_top());
	lv_obj_remove_style_all(s->root);
	lv_obj_set_size(s->root, SCR_W, SCR_H);
	lv_obj_set_pos(s->root, 0, 0);
	lv_obj_set_style_bg_color(s->root, lv_color_hex(SAVER_BG_HEX), 0);
	lv_obj_set_style_bg_opa(s->root, LV_OPA_COVER, 0);
	lv_obj_set_scrollable(s->root, false);
	lv_obj_set_clickable(s->root, true);
	lv_obj_add_event_cb(s->root, on_touch, LV_EVENT_PRESSED, s);
	lv_obj_add_event_cb(s->root, on_touch, LV_EVENT_RELEASED, s);
	lv_obj_add_event_cb(s->root, on_delete, LV_EVENT_DELETE, s);

	if (theme->saver_content) {
		theme->saver_content(s->root);
		cur_saver = s;
		status_set_visible(false);
		lv_obj_move_foreground(s->root);
		return;
	}

	s->sky_group = make_layer_obj(s->root, 0, 0, SCR_W, SCR_H);
	build_constellation(s->sky_group);

	s->content = make_layer_obj(s->root, 0, 0, SCR_W, SCR_H);

	s->clock_lbl = ui_label(s->content, app.font.clock, "");
	lv_obj_set_clickable(s->clock_lbl, false);
	lv_obj_set_style_text_color(s->clock_lbl, lv_color_hex(SAVER_CLOCK_HEX), 0);
	lv_obj_set_style_text_opa(s->clock_lbl, 238, 0);
	lv_obj_align(s->clock_lbl, LV_ALIGN_TOP_MID, 0, CLOCK_Y);

	s->ampm_lbl = ui_label(s->content, app.font.s, "");
	lv_obj_set_clickable(s->ampm_lbl, false);
	lv_obj_set_style_text_color(s->ampm_lbl, lv_color_hex(SAVER_AMPM_HEX), 0);
	lv_obj_set_style_text_opa(s->ampm_lbl, 165, 0);
	lv_obj_set_hidden(s->ampm_lbl, true);

	s->date_lbl = ui_label(s->content, app.font.s, "");
	lv_obj_set_clickable(s->date_lbl, false);
	lv_obj_set_style_text_color(s->date_lbl, lv_color_hex(SAVER_DATE_HEX), 0);
	lv_obj_set_style_text_opa(s->date_lbl, 180, 0);
	lv_obj_set_style_text_align(s->date_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_align(s->date_lbl, LV_ALIGN_TOP_MID, 0, DATE_Y);

	s->div_line = make_layer_obj(s->content, (SCR_W - 28) / 2, DIV_Y, 28, 1);
	lv_obj_set_style_bg_color(s->div_line, lv_color_hex(SAVER_LINE_HEX), 0);
	lv_obj_set_style_bg_opa(s->div_line, 56, 0);
	lv_obj_set_hidden(s->div_line, true);

	s->song_row = make_layer_obj(s->content, 0, 0, SONG_W, lv_font_get_line_height(app.font.s) + 2);
	lv_obj_set_layout(s->song_row, LV_LAYOUT_FLEX);
	lv_obj_set_flex_flow(s->song_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(s->song_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(s->song_row, 7, 0);
	lv_obj_align(s->song_row, LV_ALIGN_TOP_MID, 0, SONG_Y);
	lv_obj_set_hidden(s->song_row, true);

	s->song_icon = ui_label(s->song_row, &lv_font_montserrat_14, "");
	lv_obj_set_clickable(s->song_icon, false);
	lv_obj_set_style_text_color(s->song_icon, lv_color_hex(SAVER_SONG_HEX), 0);
	lv_obj_set_style_text_opa(s->song_icon, 175, 0);

	s->song_lbl = ui_label(s->song_row, app.font.s, "");
	lv_obj_set_clickable(s->song_lbl, false);
	lv_obj_set_style_max_width(s->song_lbl, SONG_W - 24, 0);
	lv_obj_set_height(s->song_lbl, lv_font_get_line_height(app.font.s));
	lv_obj_set_style_text_align(s->song_lbl, LV_TEXT_ALIGN_LEFT, 0);
	lv_obj_set_style_text_color(s->song_lbl, lv_color_hex(SAVER_SONG_HEX), 0);
	lv_obj_set_style_text_opa(s->song_lbl, 175, 0);
	lv_label_set_long_mode(s->song_lbl, LV_LABEL_LONG_MODE_DOTS);

	cur_saver = s;
	status_set_visible(false);
	lv_obj_move_foreground(s->root);
	refresh(s);
	app_listen(s->root, EV_SECOND | EV_SONG | EV_SETTINGS, on_event, s);
	if (gif_saver_selected())
		gif_saver_start(s->root);
}

void opensky_saver_close(void)
{
	opensky_saver_touch();
	if (!cur_saver)
		return;
	lv_obj_delete(cur_saver->root);
	status_set_visible(!lock_visible());
}

bool opensky_saver_active(void)
{
	return cur_saver != NULL;
}

void opensky_saver_touch(void)
{
	last_activity_ms = mono_ms();
}

void opensky_saver_tick(void)
{
	int64_t now = mono_ms();
	int idle_s;

	if (!last_activity_ms) {
		last_activity_ms = now;
		return;
	}
	if ((!ui_theme_is_opensky() && !ui_theme_current()->saver_content && !gif_saver_selected()) || cur_saver || desk_clock_active() || !app.sys.screen_on ||
	    app.sys.shutting_down || opensky_splash_active() || opensky_firstrun_active() || input_busy()) {
		last_activity_ms = now;
		return;
	}
	idle_s = set_get_int("saver.idle");
	if (idle_s <= 0)
		return;
	if (now - last_activity_ms >= (int64_t)idle_s * 1000LL)
		opensky_saver_open();
}

void opensky_saver_idle_advance(int sec)
{
	if (!last_activity_ms)
		last_activity_ms = mono_ms();
	if (sec > 0)
		last_activity_ms -= (int64_t)sec * 1000LL;
	opensky_saver_tick();
}
