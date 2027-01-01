/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui.h"
#include "lang.h"
#include "weather.h"

#include <disc/paths.h>
#include <disc/settings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define UNLOCK_PX 60
#define BAT_Y 38
#define CLOCK_Y 56
#define CARD_X 66
#define CARD_Y 196
#define CARD_W 228
#define CARD_H 62
#define BADGE_D 36
#define COVER_SOLO_D 96
#define HINT_LINE_Y 304
#define HINT_TEXT_Y 318

static lv_obj_t *lock, *bat_lbl, *clock_lbl, *date_lbl, *temp_btn, *temp_icon, *temp_lbl;
static lv_obj_t *sleep_chip, *sleep_icon, *sleep_lbl;
static lv_obj_t *song_card, *badge, *pause_bars[2], *badge_play, *badge_cov_img, *song_lbl, *artist_lbl;
static lv_obj_t *cover_solo, *cover_solo_img;
static lv_obj_t *hint_line, *hint_lbl;
static struct sky *sky;
static int press_y, last_dark = -1, cover_y, cover_s;
static const lv_image_dsc_t *badge_src, *solo_src;

static bool shown(lv_obj_t *o)
{
	return !lv_obj_is_hidden(o);
}

static int line_h(lv_obj_t *o)
{
	return lv_font_get_line_height(lv_obj_get_style_text_font(o, 0));
}

static void apply_colors(void)
{
	bool dark = ui_sky_is_dark();
	lv_color_t fg = ui_color_sky_text();
	lv_color_t badge_bg = dark ? (ui_theme_is_dark() ? app.accent : ui_color_sky_frame()) : app.accent;
	lv_color_t badge_fg = dark ? (ui_theme_is_dark() ? ui_color_on_accent() : ui_color_sky_ink()) : ui_color_on_accent();

	if (last_dark == (int)dark)
		return;
	last_dark = (int)dark;
	lv_obj_set_style_text_color(bat_lbl, fg, 0);
	lv_obj_set_style_text_color(clock_lbl, fg, 0);
	lv_obj_set_style_text_color(date_lbl, fg, 0);
	lv_obj_set_style_text_opa(date_lbl, LV_OPA_90, 0);
	lv_obj_set_style_bg_color(temp_btn, dark ? ui_color_sky_frame() : ui_color_surface(), 0);
	lv_obj_set_style_bg_opa(temp_btn, dark ? 24 : 56, 0);
	lv_obj_set_style_border_color(temp_btn, dark ? ui_color_sky_frame() : ui_color_border(), 0);
	lv_obj_set_style_border_opa(temp_btn, dark ? 38 : 48, 0);
	lv_obj_set_style_image_recolor(temp_icon, fg, 0);
	lv_obj_set_style_text_color(temp_lbl, fg, 0);
	lv_obj_set_style_text_opa(temp_lbl, LV_OPA_90, 0);
	lv_obj_set_style_bg_color(sleep_chip, lv_color_hex(dark ? 0x24162E : 0xFFF4E6), 0);
	lv_obj_set_style_bg_opa(sleep_chip, dark ? 215 : 230, 0);
	lv_obj_set_style_border_color(sleep_chip, lv_color_hex(dark ? 0xFFAE66 : 0xD97D3A), 0);
	lv_obj_set_style_border_opa(sleep_chip, dark ? 150 : 130, 0);
	lv_obj_set_style_image_recolor(sleep_icon, lv_color_hex(dark ? 0xFFD078 : 0xB85200), 0);
	lv_obj_set_style_text_color(sleep_lbl, lv_color_hex(dark ? 0xFFF2DC : 0x4A2300), 0);
	lv_obj_set_style_bg_color(song_card, dark ? ui_color_sky_frame() : ui_color_surface(), 0);
	lv_obj_set_style_bg_opa(song_card, dark ? 34 : LV_OPA_70, 0);
	lv_obj_set_style_border_width(song_card, 1, 0);
	lv_obj_set_style_border_color(song_card, dark ? ui_color_sky_frame() : ui_color_border(), 0);
	lv_obj_set_style_border_opa(song_card, dark ? LV_OPA_20 : LV_OPA_50, 0);
	lv_obj_set_style_bg_color(badge, badge_bg, 0);
	for (int i = 0; i < 2; i++)
		lv_obj_set_style_bg_color(pause_bars[i], badge_fg, 0);
	lv_obj_set_style_text_color(badge_play, badge_fg, 0);
	lv_obj_set_style_text_color(song_lbl, fg, 0);
	lv_obj_set_style_text_color(artist_lbl, fg, 0);
	lv_obj_set_style_text_opa(artist_lbl, LV_OPA_80, 0);
	lv_obj_set_style_line_color(hint_line, fg, 0);
	lv_obj_set_style_line_opa(hint_line, LV_OPA_80, 0);
	lv_obj_set_style_text_color(hint_lbl, fg, 0);
	lv_obj_set_style_text_opa(hint_lbl, LV_OPA_80, 0);
}

static void set_cover_img(lv_obj_t *img, const lv_image_dsc_t *c, const lv_image_dsc_t **prev, int px)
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

static void refresh(void)
{
	char buf[64];
	time_t now = time(NULL);
	struct tm tm;
	bool synced = access(disc_run_path("time.synced"), F_OK) == 0, valid;
	const char *unsynced = set_get("lock.unsynced");
	const lv_image_dsc_t *c;
	bool song, show_cov, playing, show_temp, show_sleep;
	int date_y, temp_y;
	struct weather_data w;

	if (!lock || lv_obj_is_hidden(lock))
		return;
	opensky_sky_refresh(sky);
	apply_colors();
	localtime_r(&now, &tm);
	valid = tm.tm_year >= 125 && (synced || strcmp(unsynced, "hide"));
	lv_obj_set_hidden(clock_lbl, !valid || !set_get_bool("lock.time"));
	if (shown(clock_lbl)) {
		strftime(buf, sizeof(buf), set_get_bool("time.24h") ? "%H:%M" : "%I:%M", &tm);
		if (!synced && !strcmp(unsynced, "mark"))
			strcat(buf, "?");
		lv_label_set_text(clock_lbl, buf);
	}
	lv_obj_set_hidden(date_lbl, !valid || !set_get_bool("lock.date"));
	strftime(buf, sizeof(buf), "%A, %d %B", &tm);
	lv_label_set_text(date_lbl, buf);

	lv_obj_set_hidden(bat_lbl, !set_get_bool("lock.battery") || (!app.bat.valid && app.sys.bt_bat < 0));
	buf[0] = 0;
	if (app.bat.valid)
		snprintf(buf, sizeof(buf), "%s%d%%", !strcmp(app.bat.state, "charging") ? LV_SYMBOL_CHARGE " " : "", app.bat.cap);
	if (app.sys.bt_bat >= 0)
		snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf), "%s" LV_SYMBOL_BLUETOOTH " %d%%", buf[0] ? "   " : "", app.sys.bt_bat);
	lv_label_set_text(bat_lbl, buf);

	date_y = shown(clock_lbl) ? CLOCK_Y + line_h(clock_lbl) - 2 : (shown(bat_lbl) ? BAT_Y + line_h(bat_lbl) + 8 : BAT_Y);
	lv_obj_align(date_lbl, LV_ALIGN_TOP_MID, 0, date_y);

	show_temp = weather_current(&w);
	temp_y = shown(date_lbl) ? date_y + line_h(date_lbl) + 2 :
		 (shown(clock_lbl) ? CLOCK_Y + line_h(clock_lbl) + 2 :
		  (shown(bat_lbl) ? BAT_Y + line_h(bat_lbl) + 8 : BAT_Y));
	lv_obj_set_hidden(temp_btn, !show_temp);
	if (show_temp) {
		weather_format_temp(&w, buf, sizeof(buf));
		lv_image_set_src(temp_icon, opensky_weather_pill_icon(w.mood, ui_sky_is_dark()));
		lv_label_set_text(temp_lbl, buf);
		lv_obj_align(temp_btn, LV_ALIGN_TOP_MID, 0, temp_y);
	}

	show_sleep = app.sys.sleep_left > 0;
	lv_obj_set_hidden(sleep_chip, !show_sleep);
	if (show_sleep) {
		snprintf(buf, sizeof(buf), "%dm", (app.sys.sleep_left + 59) / 60);
		lv_label_set_text(sleep_lbl, buf);
		lv_obj_align(sleep_chip, LV_ALIGN_TOP_MID, 0, 272);
	}

	song = set_get_bool("lock.song") && app.mpd.cur.uri[0];
	c = cover_current();
	show_cov = set_get_bool("lock.cover") && c != NULL;

	lv_obj_set_hidden(song_card, !song);
	if (song) {
		lv_label_long_mode_t marquee = ui_marquee_mode(true);
		const char *title = app.mpd.cur.title[0] ? app.mpd.cur.title : app.mpd.cur.uri;
		bool has_artist = app.mpd.cur.artist[0] != 0;

		if (lv_label_get_long_mode(song_lbl) != marquee) {
			lv_label_set_long_mode(song_lbl, marquee);
			lv_label_set_long_mode(artist_lbl, marquee);
		}
		lv_label_set_text(song_lbl, title);
		lv_label_set_text(artist_lbl, app.mpd.cur.artist);
		lv_obj_set_hidden(artist_lbl, !has_artist);
		lv_obj_set_pos(song_lbl, 60, has_artist ? 9 : (CARD_H - line_h(song_lbl)) / 2);

		playing = app.mpd.state == PS_PLAY;
		lv_obj_set_style_bg_opa(badge, show_cov ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
		lv_obj_set_hidden(badge_cov_img, !show_cov);
		for (int i = 0; i < 2; i++)
			lv_obj_set_hidden(pause_bars[i], show_cov || !playing);
		lv_obj_set_hidden(badge_play, show_cov || playing);
		if (show_cov)
			set_cover_img(badge_cov_img, c, &badge_src, BADGE_D);
	}

	lv_obj_set_hidden(cover_solo, song || !show_cov);
	if (!song && show_cov) {
		int top = show_temp ? temp_y + line_h(temp_lbl) + 10 :
			  (shown(date_lbl) ? date_y + line_h(date_lbl) + 12 : (shown(clock_lbl) ? CLOCK_Y + line_h(clock_lbl) + 12 : BAT_Y + 32));
		int bottom = show_sleep ? 266 : HINT_LINE_Y - 12;
		int cy = top + (bottom - top - COVER_SOLO_D) / 2;

		lv_obj_align(cover_solo, LV_ALIGN_TOP_MID, 0, cy);
		set_cover_img(cover_solo_img, c, &solo_src, COVER_SOLO_D);
		cover_y = cy;
		cover_s = COVER_SOLO_D;
	} else if (song && show_cov) {
		cover_y = CARD_Y + (CARD_H - BADGE_D) / 2;
		cover_s = BADGE_D;
	} else {
		cover_y = 0;
		cover_s = 0;
	}
}

static void on_event(uint32_t evs, void *ctx)
{
	(void)evs;
	(void)ctx;
	refresh();
}

int opensky_lock_cover_px(int *y)
{
	*y = cover_y;
	return lock && shown(lock) ? cover_s : 0;
}

void opensky_lock_update(void)
{
	bool show = app.sys.locked && app.sys.screen_on && app.sys.connected;

	if (!lock)
		return;
	lv_obj_set_hidden(lock, !show);
	status_set_visible(!show);
	if (show) {
		ui_modal_close_all();
		shade_close();
		lv_obj_move_foreground(lock);
		badge_src = NULL;
		solo_src = NULL;
		refresh();
	}
}

static void touch(lv_event_t *e)
{
	lv_point_t p;
	lv_event_code_t c = lv_event_get_code(e);

	lv_indev_get_point(lv_indev_active(), &p);
	if (c == LV_EVENT_PRESSED) {
		press_y = p.y;
		sysc_send("screen activity");
	} else if (c == LV_EVENT_RELEASED && press_y - p.y >= UNLOCK_PX) {
		app.sys.locked = false;
		opensky_lock_update();
		sysc_send("screen unlock");
	}
}

static void weather_pill_touch(lv_event_t *e)
{
	lv_point_t p;
	lv_event_code_t c = lv_event_get_code(e);

	if (!lv_indev_active())
		return;
	lv_indev_get_point(lv_indev_active(), &p);
	if (c == LV_EVENT_PRESSED) {
		press_y = p.y;
		sysc_send("screen activity");
	} else if (c == LV_EVENT_RELEASED && press_y - p.y >= UNLOCK_PX) {
		app.sys.locked = false;
		opensky_lock_update();
		sysc_send("screen unlock");
	} else if (c == LV_EVENT_SHORT_CLICKED && abs(p.y - press_y) < 16 && set_get_bool("weather.enabled")) {
		opensky_weather_card_open();
	}
}

static lv_obj_t *non_click_obj(lv_obj_t *parent)
{
	lv_obj_t *o = lv_obj_create(parent);

	lv_obj_remove_style_all(o);
	lv_obj_set_clickable(o, false);
	lv_obj_set_scrollable(o, false);
	return o;
}

void opensky_lock_init(void)
{
	static const lv_point_precise_t chevron[] = { { 0, 8 }, { 8, 0 }, { 16, 8 } };

	lock = lv_obj_create(lv_layer_top());
	lv_obj_remove_style_all(lock);
	lv_obj_set_size(lock, SCR_W, SCR_H);
	lv_obj_set_style_radius(lock, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_clip_corner(lock, true, 0);
	lv_obj_set_scrollable(lock, false);
	lv_obj_add_event_cb(lock, touch, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(lock, touch, LV_EVENT_RELEASED, NULL);

	sky = opensky_sky_lock_create(lock);

	bat_lbl = ui_label(lock, &lv_font_montserrat_16, "");
	lv_obj_set_clickable(bat_lbl, false);
	lv_obj_align(bat_lbl, LV_ALIGN_TOP_MID, 0, BAT_Y);

	clock_lbl = ui_label(lock, app.font.clock, "");
	lv_obj_set_clickable(clock_lbl, false);
	lv_obj_align(clock_lbl, LV_ALIGN_TOP_MID, 0, CLOCK_Y);

	date_lbl = ui_label(lock, app.font.m, "");
	lv_obj_set_clickable(date_lbl, false);

	temp_btn = lv_obj_create(lock);
	lv_obj_remove_style_all(temp_btn);
	lv_obj_set_size(temp_btn, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_style_radius(temp_btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_border_width(temp_btn, 1, 0);
	lv_obj_set_style_pad_hor(temp_btn, 9, 0);
	lv_obj_set_style_pad_ver(temp_btn, 1, 0);
	lv_obj_set_flex_flow(temp_btn, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(temp_btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(temp_btn, 4, 0);
	lv_obj_set_clickable(temp_btn, true);
	lv_obj_set_scrollable(temp_btn, false);
	lv_obj_set_ext_click_area(temp_btn, 8);
	lv_obj_add_event_cb(temp_btn, weather_pill_touch, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(temp_btn, weather_pill_touch, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(temp_btn, weather_pill_touch, LV_EVENT_SHORT_CLICKED, NULL);
	temp_icon = lv_image_create(temp_btn);
	lv_obj_set_style_image_recolor_opa(temp_icon, LV_OPA_COVER, 0);
	lv_obj_set_clickable(temp_icon, false);
	temp_lbl = ui_label(temp_btn, app.font.s, "");
	lv_obj_set_clickable(temp_lbl, false);
	lv_obj_set_hidden(temp_btn, true);

	sleep_chip = non_click_obj(lock);
	lv_obj_set_size(sleep_chip, LV_SIZE_CONTENT, 22);
	lv_obj_set_style_radius(sleep_chip, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_border_width(sleep_chip, 1, 0);
	lv_obj_set_style_pad_hor(sleep_chip, 8, 0);
	lv_obj_set_style_pad_ver(sleep_chip, 0, 0);
	lv_obj_set_flex_flow(sleep_chip, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(sleep_chip, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(sleep_chip, 4, 0);
	sleep_icon = lv_image_create(sleep_chip);
	lv_image_set_src(sleep_icon, opensky_sleep_crescent_icon());
	lv_obj_set_style_image_recolor_opa(sleep_icon, LV_OPA_COVER, 0);
	lv_obj_set_clickable(sleep_icon, false);
	sleep_lbl = ui_label(sleep_chip, &lv_font_montserrat_14, "");
	lv_obj_set_clickable(sleep_lbl, false);
	lv_obj_set_hidden(sleep_chip, true);

	song_card = non_click_obj(lock);
	lv_obj_set_pos(song_card, CARD_X, CARD_Y);
	lv_obj_set_size(song_card, CARD_W, CARD_H);
	lv_obj_set_style_radius(song_card, 20, 0);

	badge = non_click_obj(song_card);
	lv_obj_set_size(badge, BADGE_D, BADGE_D);
	lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_clip_corner(badge, true, 0);
	lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
	lv_obj_align(badge, LV_ALIGN_LEFT_MID, 14, 0);

	badge_cov_img = lv_image_create(badge);
	lv_obj_set_clickable(badge_cov_img, false);

	for (int i = 0; i < 2; i++) {
		pause_bars[i] = non_click_obj(badge);
		lv_obj_set_size(pause_bars[i], 4, 16);
		lv_obj_set_style_radius(pause_bars[i], 1, 0);
		lv_obj_set_style_bg_opa(pause_bars[i], LV_OPA_COVER, 0);
		lv_obj_align(pause_bars[i], LV_ALIGN_CENTER, i ? 4 : -4, 0);
	}
	badge_play = ui_label(badge, &lv_font_montserrat_16, LV_SYMBOL_PLAY);
	lv_obj_set_clickable(badge_play, false);
	lv_obj_align(badge_play, LV_ALIGN_CENTER, 1, 0);

	song_lbl = ui_label(song_card, app.font.m, "");
	lv_obj_set_clickable(song_lbl, false);
	lv_obj_set_size(song_lbl, CARD_W - 60 - 14, line_h(song_lbl));
	lv_obj_set_style_text_align(song_lbl, LV_TEXT_ALIGN_LEFT, 0);
	lv_label_set_long_mode(song_lbl, ui_marquee_mode(false));

	artist_lbl = ui_label(song_card, app.font.s, "");
	lv_obj_set_clickable(artist_lbl, false);
	lv_obj_set_size(artist_lbl, CARD_W - 60 - 14, line_h(artist_lbl));
	lv_obj_set_style_text_align(artist_lbl, LV_TEXT_ALIGN_LEFT, 0);
	lv_label_set_long_mode(artist_lbl, ui_marquee_mode(false));
	lv_obj_set_pos(artist_lbl, 60, 34);

	cover_solo = non_click_obj(lock);
	lv_obj_set_size(cover_solo, COVER_SOLO_D, COVER_SOLO_D);
	lv_obj_set_style_radius(cover_solo, 16, 0);
	lv_obj_set_style_clip_corner(cover_solo, true, 0);
	cover_solo_img = lv_image_create(cover_solo);
	lv_obj_set_clickable(cover_solo_img, false);
	lv_obj_set_hidden(cover_solo, true);

	hint_line = lv_line_create(lock);
	lv_obj_set_size(hint_line, 18, 10);
	lv_obj_set_pos(hint_line, 171, HINT_LINE_Y);
	lv_line_set_points(hint_line, chevron, 3);
	lv_obj_set_style_line_width(hint_line, 3, 0);
	lv_obj_set_style_line_rounded(hint_line, true, 0);
	lv_obj_set_clickable(hint_line, false);

	hint_lbl = ui_label(lock, &lv_font_montserrat_14, tr("swipe up"));
	lv_obj_set_clickable(hint_lbl, false);
	lv_obj_align(hint_lbl, LV_ALIGN_TOP_MID, 0, HINT_TEXT_Y);

	apply_colors();
	app_listen(lock, EV_SECOND | EV_SONG | EV_STATUS | EV_BAT | EV_SYS | EV_COVER | EV_SETTINGS | EV_WEATHER, on_event, NULL);
	lv_obj_set_hidden(lock, true);
}
