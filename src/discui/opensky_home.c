#include "cardio.h"
#include "ui.h"
#include "lang.h"
#include "mpdc.h"
#include "opensky_meter.h"
#include "weather.h"

#include <disc/settings.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct home {
	lv_obj_t *scr, *clock, *date, *temp_btn, *temp_icon, *temp, *carousel, *player;
	lv_obj_t *sleep_chip, *sleep_icon, *sleep_lbl;
	lv_obj_t *icons[3], *labels[3], *dots[7];
	lv_obj_t *cover, *note, *title, *artist, *format, *progress, *play;
	struct opensky_meter *meter;
	int selected, press_x, press_y;
	bool moved, held;
};

static const struct {
	const char *label, *icon;
	const struct screen_ops *screen;
} items[] = {
	{ "Library", LV_SYMBOL_AUDIO, &scr_library },
	{ "Albums", LV_SYMBOL_DIRECTORY, NULL },
	{ "Favorites", LV_SYMBOL_OK, NULL },
	{ "Playlists", LV_SYMBOL_FILE, &scr_playlists },
	{ "Folders", LV_SYMBOL_DIRECTORY, &scr_folders },
	{ "Connect", LV_SYMBOL_BLUETOOTH, NULL },
	{ "Settings", LV_SYMBOL_SETTINGS, &scr_settings },
};

static void connect_pick(int idx, void *ctx)
{
	static const struct screen_ops *const screens[] = { &scr_mode, &scr_bt, &scr_beam, &scr_wifi };

	(void)ctx;
	if (idx >= 0 && idx < 4)
		nav_push(screens[idx], NULL);
}

static void connect_open(void)
{
	const char *items[] = { tr("Audio source"), tr("Bluetooth"), tr("Beam"), tr("Wi-Fi") };

	ui_menu(tr("Connect"), items, 4, connect_pick, NULL);
}

static void carousel_update(struct home *h)
{
	for (int i = 0; i < 3; i++) {
		int n = (h->selected + i + 6) % 7;
		lv_label_set_text(h->icons[i], items[n].icon);
		lv_label_set_text(h->labels[i], tr(items[n].label));
	}
	for (int i = 0; i < 7; i++) {
		lv_obj_set_size(h->dots[i], i == h->selected ? 10 : 6, i == h->selected ? 10 : 6);
		lv_obj_align(h->dots[i], LV_ALIGN_BOTTOM_MID, (i - 3) * 15, -6);
		lv_obj_set_style_bg_color(h->dots[i], i == h->selected ? ui_color_accent() : ui_color_muted(), 0);
	}
}

static void carousel_event(lv_event_t *e)
{
	struct home *h = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	lv_point_t p;
	lv_indev_t *in = lv_indev_active();

	if (!in)
		return;
	lv_indev_get_point(in, &p);
	if (code == LV_EVENT_PRESSED) {
		h->press_x = p.x;
		h->press_y = p.y;
		h->moved = false;
	} else if (code == LV_EVENT_RELEASED) {
		int dx = p.x - h->press_x, dy = p.y - h->press_y;
		if (abs(dx) > 35 && abs(dx) > abs(dy)) {
			h->selected = (h->selected + (dx < 0 ? 1 : 6)) % 7;
			h->moved = true;
			carousel_update(h);
		}
	} else if (code == LV_EVENT_CLICKED && !h->moved) {
		if (h->selected == 1 || h->selected == 2)
			library_open_category(h->selected == 1);
		else if (h->selected == 5)
			connect_open();
		else
			nav_push(items[h->selected].screen, NULL);
	}
}

static void player_update(uint32_t evs, void *ctx)
{
	struct home *h = ctx;
	const lv_image_dsc_t *cover = cover_current();
	const char *uri = app.mpd.cur.uri, *ext = strrchr(uri, '.');
	bool show_format = uri[0] && app.mpd.cur.artist[0] && ext && ext[1] && strlen(ext + 1) <= 4;
	unsigned total = app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;

	if (evs && (!app.sys.screen_on || lv_screen_active() != h->scr))
		return;
	if (show_format) {
		lv_point_t size;

		for (const char *p = ext + 1; *p; p++)
			if (!isalnum((unsigned char)*p))
				show_format = false;
		lv_text_get_size(&size, ext + 1, app.font.s, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
		if (size.x > 32)
			show_format = false;
		lv_text_get_size(&size, app.mpd.cur.artist, app.font.s, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
		if (size.x > 88)
			show_format = false;
	}
	if (cover) {
		lv_image_set_src(h->cover, cover);
		lv_image_set_scale(h->cover, 256 * 42 / (cover->header.w ? cover->header.w : 360));
	}
	lv_obj_set_hidden(h->cover, !uri[0] || !cover);
	lv_obj_set_hidden(h->note, uri[0] && cover);
	lv_obj_set_hidden(h->progress, !uri[0]);
	lv_label_set_long_mode(h->title, ui_marquee_mode(uri[0] != 0));
	lv_label_set_text(h->title, uri[0] ? (app.mpd.cur.title[0] ? app.mpd.cur.title : uri) : tr("Nothing playing"));
	lv_label_set_text(h->artist, uri[0] ? app.mpd.cur.artist : tr("Tap to play"));
	lv_label_set_text(h->format, show_format ? ext + 1 : "");
	lv_obj_set_hidden(h->format, !show_format);
	lv_obj_set_width(h->artist, show_format ? 88 : 124);
	lv_obj_align(h->title, LV_ALIGN_TOP_LEFT, 54, uri[0] && !app.mpd.cur.artist[0] && !show_format ? (53 - lv_font_get_line_height(app.font.s)) / 2 : 7);
	lv_label_set_text(h->play, app.mpd.state == PS_PLAY ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
	lv_obj_align(h->play, LV_ALIGN_CENTER, app.mpd.state == PS_PLAY ? 0 : 2, 0);
	lv_bar_set_value(h->progress, total ? (int)((uint64_t)mpd_elapsed_now() * 100 / total) : 0, LV_ANIM_OFF);
}

static void idle_pick(int idx, void *ctx)
{
	(void)ctx;
	if (idx == 0) {
		if (app.mpd.queue_len > 0)
			mpdc_toggle();
		else
			ui_toast(tr("No previous queue"));
	} else if (idx == 1) {
		if (!card_present()) {
			ui_toast("No SD card inserted");
			return;
		}
		if (mpdc_set_order("random") && mpdc_play_all("library:Songs") == 0)
			ui_toast(tr("No music here"));
	}
}

static void player_play(lv_event_t *e)
{
	(void)e;
	if (app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE)
		mpdc_toggle();
	else
		ui_choice(tr("Nothing playing"), tr("Resume last"), tr("Shuffle all"), idle_pick, NULL);
}

static void player_event(lv_event_t *e)
{
	struct home *h = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	lv_point_t p;
	lv_indev_t *in = lv_indev_active();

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
			player_play(e);
	}
}

__attribute__((weak)) void opensky_sky_create(lv_obj_t *scr)
{
	(void)scr;
}

static void update_clock(uint32_t evs, void *ctx)
{
	struct home *h = ctx;
	time_t now = time(NULL);
	struct tm tm;
	char buf[64];

	if (evs && (!app.sys.screen_on || lv_screen_active() != h->scr))
		return;
	localtime_r(&now, &tm);
	strftime(buf, sizeof(buf), set_get_bool("time.24h") ? "%H:%M" : "%I:%M", &tm);
	lv_label_set_text(h->clock, buf);
	strftime(buf, sizeof(buf), "%A, %d %B", &tm);
	lv_label_set_text(h->date, buf);
}

static void weather_pill_click(lv_event_t *e)
{
	(void)e;
	if (set_get_bool("weather.enabled"))
		opensky_weather_card_open();
}

static void update_weather_sleep(uint32_t evs, void *ctx)
{
	struct home *h = ctx;
	struct weather_data w;
	bool has_wx, show_sleep, dark;
	char buf[32];

	if (evs && (!app.sys.screen_on || lv_screen_active() != h->scr))
		return;
	has_wx = weather_current(&w);
	dark = ui_sky_is_dark();
	if (has_wx) {
		weather_format_temp(&w, buf, sizeof(buf));
		lv_image_set_src(h->temp_icon, opensky_weather_pill_icon(w.mood, dark));
		lv_obj_set_style_image_recolor(h->temp_icon, ui_color_sky_text(), 0);
		lv_label_set_text(h->temp, buf);
		lv_obj_set_style_text_color(h->temp, ui_color_sky_text(), 0);
		lv_obj_set_style_bg_color(h->temp_btn, dark ? ui_color_sky_frame() : ui_color_surface(), 0);
		lv_obj_set_style_bg_opa(h->temp_btn, dark ? 24 : 56, 0);
		lv_obj_set_style_border_color(h->temp_btn, dark ? ui_color_sky_frame() : ui_color_border(), 0);
		lv_obj_set_style_border_opa(h->temp_btn, dark ? 38 : 48, 0);
		lv_obj_set_hidden(h->temp_btn, false);
		lv_obj_align(h->clock, LV_ALIGN_TOP_MID, 0, 48);
		lv_obj_align(h->date, LV_ALIGN_TOP_MID, 0, 103);
		lv_obj_align(h->temp_btn, LV_ALIGN_TOP_MID, 0, 122);
		lv_obj_align(h->carousel, LV_ALIGN_TOP_MID, 0, 143);
		lv_obj_align(h->player, LV_ALIGN_TOP_MID, 0, 239);
	} else {
		lv_obj_set_hidden(h->temp_btn, true);
		lv_obj_align(h->clock, LV_ALIGN_TOP_MID, 0, 52);
		lv_obj_align(h->date, LV_ALIGN_TOP_MID, 0, 111);
		lv_obj_align(h->carousel, LV_ALIGN_TOP_MID, 0, 133);
		lv_obj_align(h->player, LV_ALIGN_TOP_MID, 0, 229);
	}

	show_sleep = app.sys.sleep_left > 0;
	lv_obj_set_hidden(h->sleep_chip, !show_sleep);
	if (show_sleep) {
		snprintf(buf, sizeof(buf), "%dm", (app.sys.sleep_left + 59) / 60);
		lv_label_set_text(h->sleep_lbl, buf);
		lv_obj_set_style_bg_color(h->sleep_chip, lv_color_hex(dark ? 0x24162E : 0xFFF4E6), 0);
		lv_obj_set_style_bg_opa(h->sleep_chip, dark ? 215 : 230, 0);
		lv_obj_set_style_border_color(h->sleep_chip, lv_color_hex(dark ? 0xFFAE66 : 0xD97D3A), 0);
		lv_obj_set_style_border_opa(h->sleep_chip, dark ? 150 : 130, 0);
		lv_obj_set_style_image_recolor(h->sleep_icon, lv_color_hex(dark ? 0xFFD078 : 0xB85200), 0);
		lv_obj_set_style_text_color(h->sleep_lbl, lv_color_hex(dark ? 0xFFF2DC : 0x4A2300), 0);
		lv_obj_align(h->sleep_chip, LV_ALIGN_TOP_MID, 0, has_wx ? 309 : 304);
	}
}

static void deleted(lv_event_t *e)
{
	free(lv_event_get_user_data(e));
}

void opensky_home_shown(lv_obj_t *scr)
{
	struct home *h = scr ? lv_obj_get_user_data(scr) : NULL;

	if (!h)
		return;
	player_update(0, h);
	update_clock(0, h);
	update_weather_sleep(0, h);
	opensky_meter_sync(h->meter);
}

lv_obj_t *opensky_home_create(void)
{
	lv_obj_t *scr = ui_screen("", NULL);
	lv_obj_t *carousel, *player, *button, *cover_box, *focus;
	struct home *h = calloc(1, sizeof(*h));

	h->scr = scr;
	lv_obj_set_user_data(scr, h);

	opensky_sky_create(scr);
	h->meter = opensky_meter_create(scr, false);
	h->clock = ui_label(scr, app.font.big, "");
	lv_obj_align(h->clock, LV_ALIGN_TOP_MID, 0, 52);
	h->date = ui_label(scr, app.font.s, "");
	lv_obj_align(h->date, LV_ALIGN_TOP_MID, 0, 111);
	h->temp_btn = lv_obj_create(scr);
	lv_obj_remove_style_all(h->temp_btn);
	lv_obj_set_size(h->temp_btn, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_style_radius(h->temp_btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_border_width(h->temp_btn, 1, 0);
	lv_obj_set_style_pad_hor(h->temp_btn, 9, 0);
	lv_obj_set_style_pad_ver(h->temp_btn, 1, 0);
	lv_obj_set_flex_flow(h->temp_btn, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(h->temp_btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(h->temp_btn, 4, 0);
	lv_obj_set_clickable(h->temp_btn, true);
	lv_obj_set_scrollable(h->temp_btn, false);
	lv_obj_set_ext_click_area(h->temp_btn, 8);
	lv_obj_add_event_cb(h->temp_btn, weather_pill_click, LV_EVENT_CLICKED, NULL);
	h->temp_icon = lv_image_create(h->temp_btn);
	lv_obj_set_style_image_recolor_opa(h->temp_icon, LV_OPA_COVER, 0);
	lv_obj_set_clickable(h->temp_icon, false);
	h->temp = ui_label(h->temp_btn, app.font.s, "");
	lv_obj_set_style_text_opa(h->temp, LV_OPA_90, 0);
	lv_obj_set_clickable(h->temp, false);
	lv_obj_set_hidden(h->temp_btn, true);
	carousel = lv_obj_create(scr);
	h->carousel = carousel;
	lv_obj_remove_style_all(carousel);
	lv_obj_set_size(carousel, 300, 96);
	lv_obj_align(carousel, LV_ALIGN_TOP_MID, 0, 133);
	lv_obj_set_clickable(carousel, true);
	lv_obj_set_scrollable(carousel, false);
	lv_obj_add_event_cb(carousel, carousel_event, LV_EVENT_ALL, h);
	focus = lv_obj_create(carousel);
	lv_obj_remove_style_all(focus);
	lv_obj_set_size(focus, 84, 76);
	lv_obj_align(focus, LV_ALIGN_TOP_MID, 0, 0);
	lv_obj_set_style_bg_color(focus, ui_theme_is_dark() ? ui_color_text() : ui_color_surface(), 0);
	lv_obj_set_style_bg_opa(focus, ui_theme_is_dark() ? LV_OPA_20 : LV_OPA_80, 0);
	lv_obj_set_style_radius(focus, 18, 0);
	lv_obj_set_clickable(focus, false);
	for (int i = 0; i < 3; i++) {
		h->icons[i] = ui_label(carousel, i == 1 ? app.font.icon_big : app.font.icon, "");
		lv_obj_align(h->icons[i], LV_ALIGN_TOP_MID, (i - 1) * 94, i == 1 ? 8 : 22);
		lv_obj_set_style_text_color(h->icons[i], i == 1 ? ui_color_accent() : ui_color_muted(), 0);
		h->labels[i] = ui_label(carousel, app.font.s, "");
		lv_obj_set_width(h->labels[i], 84);
		lv_label_set_long_mode(h->labels[i], LV_LABEL_LONG_MODE_DOTS);
		lv_obj_set_style_text_align(h->labels[i], LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_align(h->labels[i], LV_ALIGN_TOP_MID, (i - 1) * 94, 57);
		lv_obj_set_style_text_color(h->labels[i], i == 1 ? ui_color_text() : ui_color_muted(), 0);
	}
	for (int i = 0; i < 7; i++) {
		h->dots[i] = lv_obj_create(carousel);
		lv_obj_remove_style_all(h->dots[i]);
		lv_obj_set_size(h->dots[i], 6, 6);
		lv_obj_set_style_radius(h->dots[i], LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_opa(h->dots[i], LV_OPA_COVER, 0);
		lv_obj_align(h->dots[i], LV_ALIGN_BOTTOM_MID, (i - 3) * 13, -2);
	}
	carousel_update(h);
	player = lv_obj_create(scr);
	h->player = player;
	lv_obj_set_size(player, 224, 64);
	lv_obj_align(player, LV_ALIGN_TOP_MID, 0, 229);
	lv_obj_set_scrollable(player, false);
	discui_opensky_style_card(player);
	lv_obj_set_style_pad_all(player, 0, 0);
	lv_obj_add_event_cb(player, player_event, LV_EVENT_ALL, h);
	cover_box = lv_obj_create(player);
	lv_obj_remove_style_all(cover_box);
	lv_obj_set_size(cover_box, 42, 42);
	lv_obj_align(cover_box, LV_ALIGN_LEFT_MID, 6, 0);
	lv_obj_set_scrollable(cover_box, false);
	h->cover = lv_image_create(cover_box);
	lv_obj_center(h->cover);
	h->note = ui_label(cover_box, app.font.icon, LV_SYMBOL_AUDIO);
	lv_obj_center(h->note);
	h->title = ui_label(player, app.font.s, "");
	lv_obj_set_size(h->title, 124, lv_font_get_line_height(app.font.s));
	lv_label_set_long_mode(h->title, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_align(h->title, LV_ALIGN_TOP_LEFT, 54, 7);
	h->artist = ui_label(player, app.font.s, "");
	lv_obj_set_size(h->artist, 124, lv_font_get_line_height(app.font.s));
	lv_label_set_long_mode(h->artist, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_align(h->artist, LV_ALIGN_TOP_LEFT, 54, 26);
	h->format = ui_label(player, app.font.s, "");
	lv_obj_set_size(h->format, 32, lv_font_get_line_height(app.font.s));
	lv_label_set_long_mode(h->format, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_align(h->format, LV_ALIGN_TOP_LEFT, 146, 26);
	h->progress = lv_bar_create(player);
	lv_obj_set_size(h->progress, 124, 3);
	lv_obj_align(h->progress, LV_ALIGN_BOTTOM_LEFT, 54, -8);
	button = ui_round_button(player, LV_SYMBOL_PLAY, 32, player_play, NULL);
	lv_obj_align(button, LV_ALIGN_RIGHT_MID, -7, 0);
	h->play = lv_obj_get_child(button, 0);
	lv_obj_set_style_text_font(h->play, &lv_font_montserrat_20, 0);
	h->sleep_chip = lv_obj_create(scr);
	lv_obj_remove_style_all(h->sleep_chip);
	lv_obj_set_size(h->sleep_chip, LV_SIZE_CONTENT, 22);
	lv_obj_set_style_radius(h->sleep_chip, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_border_width(h->sleep_chip, 1, 0);
	lv_obj_set_style_pad_hor(h->sleep_chip, 9, 0);
	lv_obj_set_style_pad_ver(h->sleep_chip, 0, 0);
	lv_obj_set_flex_flow(h->sleep_chip, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(h->sleep_chip, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(h->sleep_chip, 4, 0);
	lv_obj_set_clickable(h->sleep_chip, false);
	lv_obj_set_scrollable(h->sleep_chip, false);
	h->sleep_icon = lv_image_create(h->sleep_chip);
	lv_image_set_src(h->sleep_icon, opensky_sleep_crescent_icon());
	lv_obj_set_style_image_recolor_opa(h->sleep_icon, LV_OPA_COVER, 0);
	lv_obj_set_clickable(h->sleep_icon, false);
	h->sleep_lbl = ui_label(h->sleep_chip, &lv_font_montserrat_14, "");
	lv_obj_set_clickable(h->sleep_lbl, false);
	lv_obj_set_hidden(h->sleep_chip, true);
	app_listen(scr, EV_STATUS | EV_SONG | EV_COVER | EV_SECOND | EV_SETTINGS, player_update, h);
	player_update(0, h);
	app_listen(scr, EV_SECOND | EV_SETTINGS, update_clock, h);
	app_listen(scr, EV_WEATHER | EV_SYS | EV_SETTINGS | EV_SECOND, update_weather_sleep, h);
	lv_obj_add_event_cb(scr, deleted, LV_EVENT_DELETE, h);
	update_clock(0, h);
	update_weather_sleep(0, h);
	return scr;
}
