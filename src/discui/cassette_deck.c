/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "cassette_deck.h"
#include "ui.h"
#include "lang.h"

#include <disc/settings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct cassette_home {
	lv_obj_t *scr;
	lv_obj_t *status_lbl;
	lv_obj_t *title_lbl;
	lv_obj_t *artist_lbl;
	lv_obj_t *progress;
	lv_obj_t *led_l;
	lv_obj_t *led_r;
};

struct cassette_saver {
	lv_obj_t *root;
	lv_obj_t *content;
	lv_obj_t *clock_lbl;
	lv_obj_t *digits[4];
	lv_obj_t *song_lbl;
	int last_min;
	int last_24h;
	int last_valid;
	int last_song_id;
	int last_state;
	char last_digits[5];
};

static const int8_t saver_shifts[12][2] = {
	{  0,  0 }, {  2, -1 }, {  3, -1 }, {  2,  0 },
	{  3,  1 }, {  1,  2 }, {  0,  1 }, { -2,  2 },
	{ -3,  1 }, { -2,  0 }, { -3, -1 }, { -1, -1 },
};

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

void cassette_style_focus_ring(lv_obj_t *obj, int pad)
{
	if (!obj)
		return;
	lv_obj_set_style_outline_width(obj, 2, LV_STATE_FOCUS_KEY);
	lv_obj_set_style_outline_color(obj, ui_color_accent(), LV_STATE_FOCUS_KEY);
	lv_obj_set_style_outline_opa(obj, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
	lv_obj_set_style_outline_pad(obj, pad, LV_STATE_FOCUS_KEY);
}

void cassette_style_card(lv_obj_t *obj, int radius)
{
	if (!obj)
		return;
	lv_obj_set_style_bg_color(obj, ui_color_surface(), 0);
	lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(obj, radius, 0);
	lv_obj_set_style_border_width(obj, 1, 0);
	lv_obj_set_style_border_color(obj, ui_color_border(), 0);
	lv_obj_set_style_border_opa(obj, LV_OPA_60, 0);
	lv_obj_set_style_shadow_width(obj, 0, 0);
	lv_obj_set_style_text_color(obj, ui_color_text(), 0);
}

void cassette_style_dialog_btn(lv_obj_t *btn, bool primary)
{
	lv_obj_t *lbl;

	if (!btn)
		return;
	lbl = lv_obj_get_child_count(btn) > 0 ? lv_obj_get_child(btn, 0) : NULL;
	lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_shadow_width(btn, 0, 0);
	if (primary) {
		lv_obj_set_style_bg_color(btn, ui_color_accent(), 0);
		lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
		lv_obj_set_style_border_width(btn, 0, 0);
		if (lbl)
			lv_obj_set_style_text_color(lbl, ui_color_on_accent(), 0);
	} else {
		cassette_style_card(btn, LV_RADIUS_CIRCLE);
		lv_obj_set_style_bg_color(btn, ui_color_raised(), LV_STATE_PRESSED);
		lv_obj_set_style_border_color(btn, ui_color_accent(), LV_STATE_PRESSED);
		if (lbl)
			lv_obj_set_style_text_color(lbl, ui_color_text(), 0);
	}
	cassette_style_focus_ring(btn, 2);
}

void cassette_style_vlist_row(lv_obj_t *obj, const struct vrow *d, bool empty)
{
	if (!obj || !d)
		return;
	if (d->header) {
		lv_obj_set_style_bg_color(obj, ui_color_bg(), 0);
		lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
		lv_obj_set_style_radius(obj, 0, 0);
		lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_BOTTOM, 0);
		lv_obj_set_style_border_width(obj, 1, 0);
		lv_obj_set_style_border_color(obj, ui_color_border(), 0);
		lv_obj_set_style_border_opa(obj, 90, 0);
	} else if (empty) {
		lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
		lv_obj_set_style_border_width(obj, 0, 0);
	} else if (d->active || d->accent_tint) {
		lv_obj_set_style_bg_color(obj, ui_color_accent_soft(), 0);
		lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
		lv_obj_set_style_radius(obj, 14, 0);
		lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_FULL, 0);
		lv_obj_set_style_border_width(obj, 1, 0);
		lv_obj_set_style_border_color(obj, ui_color_accent(), 0);
		lv_obj_set_style_border_opa(obj, LV_OPA_80, 0);
	} else {
		lv_obj_set_style_bg_color(obj, ui_color_surface(), 0);
		lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
		lv_obj_set_style_radius(obj, 14, 0);
		lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_FULL, 0);
		lv_obj_set_style_border_width(obj, 1, 0);
		lv_obj_set_style_border_color(obj, ui_color_border(), 0);
		lv_obj_set_style_border_opa(obj, LV_OPA_50, 0);
	}
	lv_obj_set_style_border_color(obj, ui_color_accent(), LV_STATE_PRESSED);
	cassette_style_focus_ring(obj, 1);
}

void cassette_style_text_input(lv_obj_t *ta, lv_obj_t *kb)
{
	if (ta) {
		cassette_style_card(ta, 14);
		lv_obj_set_style_pad_hor(ta, 12, 0);
		lv_obj_set_style_border_color(ta, ui_color_accent(), LV_PART_CURSOR | LV_STATE_FOCUSED);
		cassette_style_focus_ring(ta, 1);
	}
	if (kb) {
		lv_obj_set_style_radius(kb, 10, LV_PART_ITEMS);
		lv_obj_set_style_shadow_width(kb, 0, LV_PART_ITEMS);
		lv_obj_set_style_bg_color(kb, ui_color_surface(), LV_PART_ITEMS);
		lv_obj_set_style_bg_opa(kb, LV_OPA_COVER, LV_PART_ITEMS);
		lv_obj_set_style_text_color(kb, ui_color_text(), LV_PART_ITEMS);
		lv_obj_set_style_border_width(kb, 1, LV_PART_ITEMS);
		lv_obj_set_style_border_color(kb, ui_color_border(), LV_PART_ITEMS);
		lv_obj_set_style_border_opa(kb, LV_OPA_60, LV_PART_ITEMS);
		lv_obj_set_style_bg_color(kb, ui_color_accent_soft(), LV_PART_ITEMS | LV_STATE_CHECKED);
		lv_obj_set_style_text_color(kb, ui_color_text(), LV_PART_ITEMS | LV_STATE_CHECKED);
		lv_obj_set_style_border_color(kb, ui_color_accent(), LV_PART_ITEMS | LV_STATE_CHECKED);
		lv_obj_set_style_bg_color(kb, ui_color_accent(), LV_PART_ITEMS | LV_STATE_PRESSED);
		lv_obj_set_style_text_color(kb, ui_color_on_accent(), LV_PART_ITEMS | LV_STATE_PRESSED);
		lv_obj_set_style_outline_width(kb, 2, LV_PART_ITEMS | LV_STATE_FOCUS_KEY);
		lv_obj_set_style_outline_color(kb, ui_color_accent(), LV_PART_ITEMS | LV_STATE_FOCUS_KEY);
		lv_obj_set_style_outline_pad(kb, 1, LV_PART_ITEMS | LV_STATE_FOCUS_KEY);
	}
}

static void draw_cassette_silhouette(lv_obj_t *parent, int ox, int oy)
{
	make_framed(parent, 58 + ox, 112 + oy, 244, 140, 12, 0x090A0C, 0x242830, LV_OPA_COVER);
	make_framed(parent, 84 + ox, 152 + oy, 192, 58, 7, 0x050608, 0x1E2229, LV_OPA_COVER);
	make_framed(parent, 117 + ox, 166 + oy, 30, 30, LV_RADIUS_CIRCLE, 0x07080A, 0x303540, LV_OPA_COVER);
	make_framed(parent, 213 + ox, 166 + oy, 30, 30, LV_RADIUS_CIRCLE, 0x07080A, 0x303540, LV_OPA_COVER);
	make_rect(parent, 129 + ox, 178 + oy, 6, 6, LV_RADIUS_CIRCLE, 0x5B411F, LV_OPA_COVER);
	make_rect(parent, 225 + ox, 178 + oy, 6, 6, LV_RADIUS_CIRCLE, 0x5B411F, LV_OPA_COVER);
	make_framed(parent, 96 + ox, 222 + oy, 168, 24, 5, 0x0C0D10, 0x22262E, LV_OPA_COVER);
}

void cassette_lock_background(lv_obj_t *root)
{
	make_rect(root, 0, 0, SCR_W, SCR_H, 0, 0x050608, 230);
	draw_cassette_silhouette(root, 0, 0);
}

static void saver_refresh_digits(struct cassette_saver *s)
{
	char buf[5];
	unsigned sec = (app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE) ?
		(mpd_elapsed_now() / 1000U) % 10000U : 0U;

	snprintf(buf, sizeof(buf), "%04u", sec);
	for (int i = 0; i < 4; ++i) {
		if (buf[i] != s->last_digits[i]) {
			char ch[2] = { buf[i], 0 };

			lv_label_set_text(s->digits[i], ch);
			s->last_digits[i] = buf[i];
		}
	}
}

static void saver_refresh(struct cassette_saver *s, bool force_counter)
{
	time_t now = time(NULL);
	struct tm tm = { 0 };
	int use_24h = set_get_bool("time.24h") ? 1 : 0;
	int valid, min;
	int song_id = app.mpd.song_id;
	int st = app.mpd.state;

	if (!app.sys.screen_on || app.sys.shutting_down)
		return;
	valid = localtime_r(&now, &tm) && tm.tm_year >= 125 ? 1 : 0;
	min = valid ? tm.tm_min : -1;
	if (min != s->last_min || use_24h != s->last_24h || valid != s->last_valid) {
		int idx = valid ? ((tm.tm_hour * 60) + tm.tm_min) % 12 : 0;
		char cbuf[16];

		lv_obj_set_pos(s->content, saver_shifts[idx][0], saver_shifts[idx][1]);
		if (!valid)
			snprintf(cbuf, sizeof(cbuf), "--:--");
		else
			strftime(cbuf, sizeof(cbuf), use_24h ? "%H:%M" : "%I:%M", &tm);
		if (strcmp(lv_label_get_text(s->clock_lbl), cbuf))
			lv_label_set_text(s->clock_lbl, cbuf);
		s->last_min = min;
		s->last_24h = use_24h;
		s->last_valid = valid;
	}
	if (force_counter || song_id != s->last_song_id || st != s->last_state) {
		char line[160];
		const char *title = app.mpd.cur.title[0] ? app.mpd.cur.title : app.mpd.cur.uri;

		saver_refresh_digits(s);
		if (!app.mpd.cur.uri[0] || (st != PS_PLAY && st != PS_PAUSE))
			snprintf(line, sizeof(line), "%s", tr("Paused"));
		else
			snprintf(line, sizeof(line), "%s  %s", st == PS_PLAY ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE, title);
		if (strcmp(lv_label_get_text(s->song_lbl), line))
			lv_label_set_text(s->song_lbl, line);
		s->last_song_id = song_id;
		s->last_state = st;
	}
}

static void saver_event(uint32_t evs, void *ctx)
{
	struct cassette_saver *s = ctx;

	saver_refresh(s, (evs & (EV_SONG | EV_STATUS)) != 0);
}

static void saver_delete(lv_event_t *e)
{
	free(lv_event_get_user_data(e));
}

void cassette_saver_content(lv_obj_t *root)
{
	struct cassette_saver *s = calloc(1, sizeof(*s));

	if (!s)
		return;
	s->root = root;
	s->last_min = -1;
	s->last_24h = -1;
	s->last_valid = -1;
	s->last_song_id = -2;
	s->last_state = -1;
	lv_obj_set_style_bg_color(root, lv_color_hex(0x040506), 0);
	lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);

	s->content = make_rect(root, 0, 0, SCR_W, SCR_H, 0, 0x040506, LV_OPA_TRANSP);
	draw_cassette_silhouette(s->content, 0, 0);

	s->clock_lbl = ui_label(s->content, app.font.clock, "");
	lv_obj_set_clickable(s->clock_lbl, false);
	lv_obj_set_style_text_color(s->clock_lbl, lv_color_hex(0xCFC9BE), 0);
	lv_obj_set_style_text_opa(s->clock_lbl, 220, 0);
	lv_obj_align(s->clock_lbl, LV_ALIGN_TOP_MID, 0, 34);

	for (int i = 0; i < 4; ++i) {
		lv_obj_t *cell = make_framed(s->content, 145 + i * 18, 224, 16, 20, 3,
					     0x07080A, 0x2A2E36, LV_OPA_COVER);
		s->digits[i] = ui_label(cell, &lv_font_montserrat_14, "0");
		lv_obj_set_clickable(s->digits[i], false);
		lv_obj_set_style_text_color(s->digits[i], lv_color_hex(0xA67C43), 0);
		lv_obj_center(s->digits[i]);
	}

	s->song_lbl = ui_label(s->content, app.font.s, "");
	lv_obj_set_clickable(s->song_lbl, false);
	lv_obj_set_size(s->song_lbl, 210, lv_font_get_line_height(app.font.s));
	lv_label_set_long_mode(s->song_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_align(s->song_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(s->song_lbl, lv_color_hex(0x8A857C), 0);
	lv_obj_align(s->song_lbl, LV_ALIGN_TOP_MID, 0, 266);

	saver_refresh(s, true);
	app_listen(root, EV_SECOND | EV_SONG | EV_STATUS | EV_SETTINGS, saver_event, s);
	lv_obj_add_event_cb(root, saver_delete, LV_EVENT_DELETE, s);
}

static const struct home_pill {
	const char *title;
	const char *icon;
	const struct screen_ops *screen;
	bool favs;
	int16_t x, y, w;
} pills[] = {
	{ "Library",   LV_SYMBOL_AUDIO,     &scr_library,   false,  50, 158, 124 },
	{ "Favorites", "♥",                 NULL,           true,  186, 158, 124 },
	{ "Folders",   LV_SYMBOL_DIRECTORY, &scr_folders,   false,  54, 210, 120 },
	{ "Playlists", LV_SYMBOL_FILE,      &scr_playlists, false, 186, 210, 120 },
	{ "Queue",     LV_SYMBOL_LIST,      &scr_queue,     false,  70, 262, 104 },
	{ "Settings",  LV_SYMBOL_SETTINGS,  &scr_settings,  false, 186, 262, 104 },
};

static void home_pill_clicked(lv_event_t *e)
{
	const struct home_pill *p = lv_event_get_user_data(e);

	if (p->screen)
		nav_push(p->screen, NULL);
	else if (p->favs)
		library_open_category(false);
}

static void mini_deck_clicked(lv_event_t *e)
{
	(void)e;
	nav_push(&scr_np, NULL);
}

static bool home_visible(const struct cassette_home *h)
{
	return lv_screen_active() == h->scr && app.sys.screen_on && !app.sys.locked &&
	       !app.sys.shutting_down && !ui_modal_active() && !shade_is_open() && !opensky_saver_active();
}

static void home_refresh(struct cassette_home *h)
{
	char status_buf[32], tbuf[16];
	const struct song *s = &app.mpd.cur;
	unsigned total = app.mpd.total_ms ? app.mpd.total_ms : s->duration_ms;
	unsigned elapsed = (app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE) ? mpd_elapsed_now() : 0;
	bool playing = app.mpd.state == PS_PLAY;
	bool has = s->uri[0] && (playing || app.mpd.state == PS_PAUSE);
	lv_color_t led_col = playing ? ui_color_accent() : ui_color_faint();
	const char *title;

	if (has)
		snprintf(status_buf, sizeof(status_buf), "%s  %s",
			 playing ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE,
			 fmt_time(tbuf, sizeof(tbuf), elapsed));
	else
		snprintf(status_buf, sizeof(status_buf), "%s", tr("Deck ready"));
	if (strcmp(lv_label_get_text(h->status_lbl), status_buf))
		lv_label_set_text(h->status_lbl, status_buf);

	title = s->uri[0] ? (s->title[0] ? s->title : s->uri)
			  : tr(app.mpd.connected ? "Nothing playing" : "Music service starting…");
	if (strcmp(lv_label_get_text(h->title_lbl), title))
		lv_label_set_text(h->title_lbl, title);
	if (strcmp(lv_label_get_text(h->artist_lbl), s->uri[0] ? s->artist : ""))
		lv_label_set_text(h->artist_lbl, s->uri[0] ? s->artist : "");

	lv_bar_set_value(h->progress, has && total ? (int)((uint64_t)LV_MIN(elapsed, total) * 1000 / total) : 0,
			 LV_ANIM_OFF);
	lv_obj_set_style_bg_color(h->led_l, led_col, 0);
	lv_obj_set_style_bg_color(h->led_r, led_col, 0);
}

static void home_event(uint32_t evs, void *ctx)
{
	struct cassette_home *h = ctx;

	if (evs == EV_SECOND && (!home_visible(h) || app.mpd.state != PS_PLAY))
		return;
	home_refresh(h);
}

static void home_delete(lv_event_t *e)
{
	free(lv_event_get_user_data(e));
}

lv_obj_t *cassette_home_create(void)
{
	struct cassette_home *h = calloc(1, sizeof(*h));
	lv_obj_t *scr = ui_screen(tr("Home"), NULL);
	lv_obj_t *deck, *win;

	if (!h)
		return scr;
	h->scr = scr;
	lv_obj_set_user_data(scr, h);

	deck = lv_button_create(scr);
	lv_obj_remove_style_all(deck);
	lv_obj_set_pos(deck, 56, 62);
	lv_obj_set_size(deck, 248, 86);
	lv_obj_set_scrollable(deck, false);
	cassette_style_card(deck, 12);
	lv_obj_set_style_bg_color(deck, ui_color_raised(), LV_STATE_PRESSED);
	lv_obj_set_style_border_color(deck, ui_color_accent(), LV_STATE_PRESSED);
	cassette_style_focus_ring(deck, 2);
	lv_obj_add_event_cb(deck, mini_deck_clicked, LV_EVENT_CLICKED, NULL);

	win = make_framed(deck, 10, 12, 72, 46, 6, 0x101216, 0x454B56, LV_OPA_COVER);
	make_framed(win, 9, 12, 22, 22, LV_RADIUS_CIRCLE, 0x241C17, 0x5A4A3C, LV_OPA_COVER);
	make_framed(win, 41, 12, 22, 22, LV_RADIUS_CIRCLE, 0x241C17, 0x5A4A3C, LV_OPA_COVER);
	make_framed(win, 14, 17, 12, 12, LV_RADIUS_CIRCLE, 0x14161A, 0xD8D2C6, LV_OPA_COVER);
	make_framed(win, 46, 17, 12, 12, LV_RADIUS_CIRCLE, 0x14161A, 0xD8D2C6, LV_OPA_COVER);
	h->led_l = make_rect(win, 18, 21, 4, 4, LV_RADIUS_CIRCLE, 0xF2A649, LV_OPA_COVER);
	h->led_r = make_rect(win, 50, 21, 4, 4, LV_RADIUS_CIRCLE, 0xF2A649, LV_OPA_COVER);

	h->status_lbl = ui_label(deck, &lv_font_montserrat_14, "");
	lv_obj_set_clickable(h->status_lbl, false);
	lv_obj_set_style_text_color(h->status_lbl, ui_color_accent(), 0);
	lv_obj_set_pos(h->status_lbl, 90, 9);

	h->title_lbl = ui_label(deck, app.font.m, "");
	lv_obj_set_clickable(h->title_lbl, false);
	lv_obj_set_size(h->title_lbl, 148, lv_font_get_line_height(app.font.m));
	lv_label_set_long_mode(h->title_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_color(h->title_lbl, ui_color_text(), 0);
	lv_obj_set_pos(h->title_lbl, 90, 27);

	h->artist_lbl = ui_label(deck, app.font.s, "");
	lv_obj_set_clickable(h->artist_lbl, false);
	lv_obj_set_size(h->artist_lbl, 148, lv_font_get_line_height(app.font.s));
	lv_label_set_long_mode(h->artist_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_color(h->artist_lbl, ui_color_muted(), 0);
	lv_obj_set_pos(h->artist_lbl, 90, 49);

	h->progress = lv_bar_create(deck);
	lv_obj_set_clickable(h->progress, false);
	lv_obj_set_pos(h->progress, 10, 73);
	lv_obj_set_size(h->progress, 228, 4);
	lv_bar_set_range(h->progress, 0, 1000);
	lv_obj_set_style_radius(h->progress, 2, LV_PART_MAIN);
	lv_obj_set_style_radius(h->progress, 2, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(h->progress, lv_color_hex(0x101216), LV_PART_MAIN);
	lv_obj_set_style_bg_opa(h->progress, LV_OPA_COVER, LV_PART_MAIN);
	lv_obj_set_style_bg_color(h->progress, ui_color_accent(), LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(h->progress, LV_OPA_COVER, LV_PART_INDICATOR);

	for (size_t i = 0; i < sizeof(pills) / sizeof(pills[0]); ++i) {
		lv_obj_t *pill = lv_button_create(scr);
		lv_obj_t *icon, *lbl;

		lv_obj_remove_style_all(pill);
		lv_obj_set_pos(pill, pills[i].x, pills[i].y);
		lv_obj_set_size(pill, pills[i].w, 44);
		lv_obj_set_scrollable(pill, false);
		cassette_style_card(pill, LV_RADIUS_CIRCLE);
		lv_obj_set_style_bg_color(pill, ui_color_raised(), LV_STATE_PRESSED);
		lv_obj_set_style_border_color(pill, ui_color_accent(), LV_STATE_PRESSED);
		cassette_style_focus_ring(pill, 2);
		lv_obj_add_event_cb(pill, home_pill_clicked, LV_EVENT_CLICKED, (void *)&pills[i]);

		icon = ui_label(pill, &lv_font_montserrat_16, pills[i].icon);
		lv_obj_set_clickable(icon, false);
		lv_obj_set_style_text_color(icon, ui_color_accent(), 0);
		lv_obj_align(icon, LV_ALIGN_LEFT_MID, 12, 0);

		lbl = ui_label(pill, app.font.s, tr(pills[i].title));
		lv_obj_set_clickable(lbl, false);
		lv_obj_set_size(lbl, pills[i].w - 38, lv_font_get_line_height(app.font.s));
		lv_label_set_long_mode(lbl, LV_LABEL_LONG_MODE_DOTS);
		lv_obj_set_style_text_color(lbl, ui_color_text(), 0);
		lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 32, 0);
	}

	home_refresh(h);
	app_listen(scr, EV_SONG | EV_STATUS | EV_SECOND | EV_SETTINGS, home_event, h);
	lv_obj_add_event_cb(scr, home_delete, LV_EVENT_DELETE, h);
	return scr;
}

void cassette_home_shown(lv_obj_t *scr)
{
	struct cassette_home *h = lv_obj_get_user_data(scr);

	if (h)
		home_refresh(h);
}
