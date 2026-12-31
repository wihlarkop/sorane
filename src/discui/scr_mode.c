#include "ui.h"
#include "lang.h"
#include "usbdac_view.h"

#include <disc/paths.h>
#include <disc/settings.h>
#include <stdio.h>
#include <string.h>

#define ALWAYS "Starts at every power-on."

enum kind { K_STORAGE, K_USBDAC, K_BTRX, K_AIRPLAY, K_RTP };

static lv_obj_t *status, *detail, *vol, *title, *artist, *controls, *play_lbl, *pair, *wifi, *wifi_pill;
static enum kind kind;

static void style_glass_obj(lv_obj_t *o, int radius)
{
	bool dark = ui_theme_is_dark();

	lv_obj_set_style_bg_color(o, dark ? ui_color_sky_frame() : ui_color_surface(), 0);
	lv_obj_set_style_bg_opa(o, dark ? 34 : LV_OPA_70, 0);
	lv_obj_set_style_radius(o, radius, 0);
	lv_obj_set_style_border_width(o, 1, 0);
	lv_obj_set_style_border_color(o, dark ? ui_color_sky_frame() : ui_color_border(), 0);
	lv_obj_set_style_border_opa(o, dark ? LV_OPA_20 : LV_OPA_50, 0);
	lv_obj_set_style_shadow_width(o, 0, 0);
}

static void style_glass_btn(lv_obj_t *b)
{
	style_glass_obj(b, LV_RADIUS_CIRCLE);
	lv_obj_set_style_text_color(lv_obj_get_child(b, 0), ui_color_text(), 0);
	lv_obj_set_style_bg_opa(b, ui_theme_is_dark() ? LV_OPA_30 : LV_OPA_COVER, LV_STATE_PRESSED);
}

static void style_sky_slider(lv_obj_t *s, int width)
{
	bool dark = ui_theme_is_dark();

	lv_obj_set_size(s, width, 8);
	lv_obj_set_ext_click_area(s, 8);
	lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, LV_PART_MAIN);
	lv_obj_set_style_bg_color(s, dark ? ui_color_sky_frame() : ui_color_border(), LV_PART_MAIN);
	lv_obj_set_style_bg_opa(s, dark ? 34 : LV_OPA_50, LV_PART_MAIN);
	lv_obj_set_style_bg_color(s, app.accent, LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(s, app.accent, LV_PART_KNOB);
	lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_KNOB);
	lv_obj_set_style_border_width(s, dark ? 0 : 2, LV_PART_KNOB);
	lv_obj_set_style_border_color(s, ui_color_surface(), LV_PART_KNOB);
	lv_obj_set_style_pad_all(s, 5, LV_PART_KNOB);
}

static lv_obj_t *make_sky_ring(lv_obj_t *scr)
{
	lv_obj_t *ring = lv_obj_create(scr);

	lv_obj_remove_style_all(ring);
	lv_obj_set_size(ring, 336, 336);
	lv_obj_center(ring);
	lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(ring, 1, 0);
	lv_obj_set_style_border_color(ring, ui_color_sky_frame(), 0);
	lv_obj_set_style_border_opa(ring, ui_theme_is_dark() ? LV_OPA_20 : LV_OPA_60, 0);
	lv_obj_set_clickable(ring, false);
	lv_obj_set_scrollable(ring, false);
	return ring;
}

static void rate_text(char *buf, size_t len, int r)
{
	if (r % 1000)
		snprintf(buf, len, "%d.%d kHz", r / 1000, r % 1000 / 100);
	else
		snprintf(buf, len, "%d kHz", r / 1000);
}

static void set_marquee(lv_obj_t *l, bool active)
{
	lv_label_long_mode_t m = ui_marquee_mode(active);

	if (lv_label_get_long_mode(l) != m)
		lv_label_set_long_mode(l, m);
}

static void refresh_btrx(bool spdif)
{
	bool phone = app.sys.bt_dev[0] != 0;
	char line[160], rate[16];

	set_marquee(title, false);
	set_marquee(status, false);
	set_marquee(detail, app.sys.rx.title[0] != 0);
	set_marquee(artist, app.sys.rx.artist[0] != 0);

	lv_label_set_text(title, phone && app.sys.bt_name[0] ? app.sys.bt_name : tr("Bluetooth receiver"));
	if (!phone) {
		if (app.sys.rx.visible)
			snprintf(line, sizeof(line), tr("Pair from the phone: %s"), app.sys.rx.name[0] ? app.sys.rx.name : tr("this player"));
		else
			snprintf(line, sizeof(line), "%s", tr("Waiting for a phone"));
	} else if (app.sys.rx.rate) {
		rate_text(rate, sizeof(rate), app.sys.rx.rate);
		snprintf(line, sizeof(line), "%s · %s", app.sys.bt_codec[0] ? app.sys.bt_codec : "?", rate);
	} else {
		snprintf(line, sizeof(line), "%s", tr("Connected"));
	}
	lv_label_set_text(status, line);
	lv_label_set_text(detail, app.sys.rx.title[0] ? app.sys.rx.title : phone ? "" : spdif ? tr("S/PDIF, fixed level") : "");
	lv_label_set_text(artist, app.sys.rx.artist);
	lv_label_set_text(play_lbl, !strcmp(app.sys.rx.status, "playing") ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
	lv_obj_set_hidden(controls, !phone);
	lv_obj_set_hidden(pair, phone || app.sys.rx.visible);
}

static void wifi_line(const char *ssid, const char *ip)
{
	char line[160];

	if (ip[0])
		snprintf(line, sizeof(line), tr("Wi-Fi: %s · %s"), ssid[0] ? ssid : "?", ip);
	else
		snprintf(line, sizeof(line), "%s", tr("Connecting to Wi-Fi…"));
	lv_label_set_text(wifi, line);
}

static void refresh_rtp(bool spdif)
{
	const char *st = app.sys.rtp.state, *who = app.sys.rtp.peer[0] ? app.sys.rtp.peer : tr("a PC");
	bool idle = !st[0] || !strcmp(st, "idle"), held = !strcmp(st, "held");
	char line[160], rate[16];

	lv_label_set_text(title, app.sys.rtp.name[0] ? app.sys.rtp.name : tr("RTP receiver"));
	set_marquee(title, false);
	set_marquee(status, false);
	set_marquee(detail, false);
	set_marquee(artist, false);
	set_marquee(wifi, false);
	if (idle)
		snprintf(line, sizeof(line), "%s", tr("Waiting for a PC"));
	else
		snprintf(line, sizeof(line), tr(held ? "Paused · %s" : "Playing from %s"), who);
	lv_label_set_text(status, line);
	if (!idle && app.sys.rtp.rate) {
		rate_text(rate, sizeof(rate), app.sys.rtp.rate);
		snprintf(line, sizeof(line), "%s · %d-bit%s", rate, app.sys.rtp.bits ? app.sys.rtp.bits : 24, spdif ? " · S/PDIF" : "");
	} else {
		snprintf(line, sizeof(line), "%s", spdif ? tr("S/PDIF, fixed level") : "");
	}
	lv_label_set_text(detail, line);
	lv_label_set_text(artist, "");
	lv_label_set_text(play_lbl, held ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE);
	lv_obj_set_hidden(controls, idle);
	wifi_line(app.sys.rtp.ssid, app.sys.rtp.ip);
	lv_obj_set_hidden(wifi, !idle);
	if (wifi_pill)
		lv_obj_set_hidden(wifi_pill, !idle);
}

static void refresh_airplay(bool spdif)
{
	bool idle = !strcmp(app.sys.ap.state, "idle") || !app.sys.ap.state[0];
	bool show_controls = !idle && app.sys.ap.remote;
	const char *who = app.sys.ap.client[0] ? app.sys.ap.client : tr("a Mac or iPhone");
	char line[160];

	lv_label_set_text(title, app.sys.ap.name[0] ? app.sys.ap.name : "AirPlay");
	set_marquee(title, false);
	set_marquee(status, false);
	set_marquee(detail, app.sys.ap.title[0] != 0);
	set_marquee(artist, app.sys.ap.artist[0] != 0);
	set_marquee(wifi, false);
	if (idle)
		snprintf(line, sizeof(line), "%s", tr("Waiting for a Mac or iPhone"));
	else if (!strcmp(app.sys.ap.state, "paused"))
		snprintf(line, sizeof(line), tr("Paused · %s"), who);
	else
		snprintf(line, sizeof(line), tr("Playing from %s"), who);
	lv_label_set_text(status, line);
	lv_label_set_text(detail, app.sys.ap.title[0] ? app.sys.ap.title : idle && spdif ? tr("S/PDIF, fixed level") : "");
	lv_label_set_text(artist, app.sys.ap.artist);
	lv_label_set_text(play_lbl, !strcmp(app.sys.ap.state, "playing") ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
	lv_obj_set_hidden(controls, !show_controls);
	wifi_line(app.sys.ap.ssid, app.sys.ap.ip);
	lv_obj_set_hidden(wifi, show_controls);
	if (wifi_pill)
		lv_obj_set_hidden(wifi_pill, show_controls);
}

static void refresh(uint32_t evs, void *ctx)
{
	char line[48];
	int r = app.sys.uac_rate;
	bool spdif = set_get_bool("audio.spdif");

	(void)evs;
	(void)ctx;
	if (kind == K_STORAGE) {
		lv_label_set_text(status, tr(app.sys.usb ? "USB connected" : "Plug into a computer"));
		lv_label_set_text_fmt(detail, tr("%sEject on the computer before unplugging."), app.sys.mode_always ? tr(ALWAYS "\n") : "");
		return;
	}
	if (kind == K_USBDAC) {
		usbdac_view_refresh();
		return;
	}
	lv_obj_set_hidden(vol, spdif);
	if (!lv_obj_has_state(vol, LV_STATE_PRESSED))
		lv_slider_set_value(vol, app.sys.volume, LV_ANIM_OFF);
	if (kind == K_BTRX) {
		refresh_btrx(spdif);
		return;
	}
	if (kind == K_AIRPLAY) {
		refresh_airplay(spdif);
		return;
	}
	if (kind == K_RTP) {
		refresh_rtp(spdif);
		return;
	}
	if (r)
		rate_text(line, sizeof(line), r);
	else
		snprintf(line, sizeof(line), "%s", tr(app.sys.usb ? "Idle" : "Plug into a computer"));
	lv_label_set_text(status, line);
	lv_label_set_text_fmt(detail, "%s%s", tr(spdif ? "S/PDIF, fixed level" : "Internal DAC"), app.sys.mode_always ? tr("\n" ALWAYS) : "");
}

static void leave(void *ctx)
{
	(void)ctx;
	sysc_send("mode player");
}

static void on_leave(lv_event_t *e)
{
	(void)e;
	if (kind == K_STORAGE && app.sys.usb)
		ui_confirm("Eject the drive on the computer first. Back to player?", "Restart", leave, NULL);
	else if (app.sys.mode_always)
		ui_confirm("Leave for good and restart as a player?", "Restart", leave, NULL);
	else
		ui_confirm("Restart as a player?", "Restart", leave, NULL);
}

static void vol_changed(lv_event_t *e)
{
	sysc_send("vol %d", (int)lv_slider_get_value(lv_event_get_target_obj(e)));
}

static void on_ctl(lv_event_t *e)
{
	sysc_send("action %s", (const char *)lv_event_get_user_data(e));
}

static void on_pair(lv_event_t *e)
{
	(void)e;
	sysc_send("bt visible on");
}

static lv_obj_t *centered_label(lv_obj_t *scr, const lv_font_t *f, int width, int y)
{
	lv_obj_t *l = ui_label(scr, f, "");

	lv_obj_set_size(l, width, lv_font_get_line_height(f));
	lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(l, ui_marquee_mode(false));
	lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
	return l;
}

static void create_btrx(lv_obj_t *scr)
{
	lv_obj_t *b;

	title = centered_label(scr, app.font.title, 240, 84);
	status = centered_label(scr, app.font.s, 270, 118);
	lv_obj_set_style_text_color(status, ui_color_or(0x9a9a9a, ui_color_muted()), 0);
	detail = centered_label(scr, app.font.l, 280, 146);
	artist = centered_label(scr, app.font.s, 250, 178);
	lv_obj_set_style_text_color(artist, ui_color_or(0xb0b0b0, ui_color_muted()), 0);
	controls = lv_obj_create(scr);
	lv_obj_remove_style_all(controls);
	lv_obj_set_size(controls, 200, 60);
	lv_obj_align(controls, LV_ALIGN_TOP_MID, 0, 202);
	lv_obj_set_flex_flow(controls, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(controls, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_scrollable(controls, false);
	if (kind != K_RTP)
		ui_round_button(controls, LV_SYMBOL_PREV, 46, on_ctl, "prev");
	b = ui_round_button(controls, LV_SYMBOL_PLAY, 56, on_ctl, "play_pause");
	play_lbl = lv_obj_get_child(b, 0);
	if (kind != K_RTP)
		ui_round_button(controls, LV_SYMBOL_NEXT, 46, on_ctl, "next");
	if (kind == K_AIRPLAY || kind == K_RTP) {
		wifi = centered_label(scr, app.font.s, 270, 222);
		lv_obj_set_style_text_color(wifi, ui_color_or(0x9a9a9a, ui_color_muted()), 0);
		return;
	}
	pair = ui_text_button(scr, tr("Pair a phone"), on_pair, NULL);
	lv_obj_align(pair, LV_ALIGN_TOP_MID, 0, 206);
}

static void create_btrx_opensky(lv_obj_t *scr)
{
	lv_obj_t *card, *b;

	card = lv_obj_create(scr);
	lv_obj_remove_style_all(card);
	lv_obj_set_size(card, 260, 116);
	lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 84);
	style_glass_obj(card, 22);
	lv_obj_set_scrollable(card, false);
	lv_obj_set_clickable(card, false);

	title = centered_label(card, app.font.title, 236, 10);
	lv_obj_set_style_text_color(title, ui_color_text(), 0);
	status = centered_label(card, app.font.s, 236, 37);
	lv_obj_set_style_text_color(status, app.accent, 0);
	detail = centered_label(card, app.font.l, 236, 58);
	lv_obj_set_style_text_color(detail, ui_color_text(), 0);
	artist = centered_label(card, app.font.s, 228, 86);
	lv_obj_set_style_text_color(artist, ui_color_text(), 0);
	lv_obj_set_style_text_opa(artist, LV_OPA_80, 0);

	controls = lv_obj_create(scr);
	lv_obj_remove_style_all(controls);
	lv_obj_set_size(controls, 196, 54);
	lv_obj_align(controls, LV_ALIGN_TOP_MID, 0, 206);
	lv_obj_set_flex_flow(controls, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(controls, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_scrollable(controls, false);
	if (kind != K_RTP) {
		b = ui_round_button(controls, LV_SYMBOL_PREV, 44, on_ctl, "prev");
		lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &lv_font_montserrat_20, 0);
		style_glass_btn(b);
	}
	b = ui_round_button(controls, LV_SYMBOL_PLAY, 52, on_ctl, "play_pause");
	play_lbl = lv_obj_get_child(b, 0);
	lv_obj_set_style_text_font(play_lbl, &lv_font_montserrat_20, 0);
	if (kind != K_RTP) {
		b = ui_round_button(controls, LV_SYMBOL_NEXT, 44, on_ctl, "next");
		lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &lv_font_montserrat_20, 0);
		style_glass_btn(b);
	}
	if (kind == K_AIRPLAY || kind == K_RTP) {
		wifi_pill = lv_obj_create(scr);
		lv_obj_remove_style_all(wifi_pill);
		lv_obj_set_size(wifi_pill, 278, 30);
		lv_obj_align(wifi_pill, LV_ALIGN_TOP_MID, 0, 218);
		style_glass_obj(wifi_pill, LV_RADIUS_CIRCLE);
		lv_obj_set_scrollable(wifi_pill, false);
		lv_obj_set_clickable(wifi_pill, false);
		wifi = ui_label(wifi_pill, app.font.s, "");
		lv_obj_set_size(wifi, 258, lv_font_get_line_height(app.font.s));
		lv_obj_set_style_text_align(wifi, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_set_style_text_color(wifi, ui_color_text(), 0);
		lv_obj_set_style_text_opa(wifi, LV_OPA_90, 0);
		lv_label_set_long_mode(wifi, ui_marquee_mode(false));
		lv_obj_center(wifi);
		return;
	}
	pair = ui_text_button(scr, tr("Pair a phone"), on_pair, NULL);
	lv_obj_set_height(pair, 40);
	lv_obj_set_style_pad_hor(pair, 20, 0);
	lv_obj_align(pair, LV_ALIGN_TOP_MID, 0, 212);
}

static lv_obj_t *create(void *arg)
{
	lv_obj_t *scr = ui_screen("", NULL), *icon, *t, *b;
	const char *m = disc_boot_mode(), *sym;
	bool rx_layout, sky = ui_theme_is_opensky();

	(void)arg;
	wifi_pill = NULL;
	kind = !strcmp(m, "storage")   ? K_STORAGE
	       : !strcmp(m, "btrx")    ? K_BTRX
	       : !strcmp(m, "airplay") ? K_AIRPLAY
	       : !strcmp(m, "rtp")     ? K_RTP
				       : K_USBDAC;
	if (kind == K_USBDAC) {
		vol = usbdac_view_create(scr, on_leave, vol_changed);
		app_listen(scr, EV_SYS | EV_VOLUME | EV_SETTINGS, refresh, NULL);
		refresh(0, NULL);
		return scr;
	}
	rx_layout = kind != K_STORAGE && kind != K_USBDAC;
	sym = kind == K_STORAGE ? LV_SYMBOL_USB : kind == K_BTRX ? LV_SYMBOL_BLUETOOTH : kind == K_AIRPLAY || kind == K_RTP ? LV_SYMBOL_WIFI : LV_SYMBOL_AUDIO;
	if (sky) {
		lv_obj_t *badge = lv_obj_create(scr);
		int bsz = rx_layout ? 42 : 54;

		make_sky_ring(scr);
		lv_obj_remove_style_all(badge);
		lv_obj_set_size(badge, bsz, bsz);
		lv_obj_align(badge, LV_ALIGN_TOP_MID, 0, rx_layout ? 34 : 44);
		style_glass_obj(badge, LV_RADIUS_CIRCLE);
		lv_obj_set_scrollable(badge, false);
		lv_obj_set_clickable(badge, false);
		icon = ui_label(badge, rx_layout ? &lv_font_montserrat_20 : app.font.icon, sym);
		lv_obj_set_style_text_color(icon, app.accent, 0);
		lv_obj_center(icon);
	} else {
		icon = ui_label(scr, app.font.icon_big, sym);
		lv_obj_set_style_text_color(icon, app.accent, 0);
		lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, rx_layout ? 34 : 50);
	}
	if (rx_layout) {
		if (sky)
			create_btrx_opensky(scr);
		else
			create_btrx(scr);
	} else if (sky) {
		lv_obj_t *card = lv_obj_create(scr), *pill;

		lv_obj_remove_style_all(card);
		lv_obj_set_size(card, 248, 136);
		lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 104);
		style_glass_obj(card, 22);
		lv_obj_set_scrollable(card, false);
		lv_obj_set_clickable(card, false);

		t = ui_label(card, app.font.title, tr(kind == K_STORAGE ? "USB storage" : "USB DAC"));
		lv_obj_set_style_text_color(t, ui_color_text(), 0);
		lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 10);

		pill = lv_obj_create(card);
		lv_obj_remove_style_all(pill);
		lv_obj_set_size(pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
		lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_color(pill, ui_theme_is_dark() ? ui_color_sky_frame() : ui_color_accent_soft(), 0);
		lv_obj_set_style_bg_opa(pill, ui_theme_is_dark() ? 38 : LV_OPA_COVER, 0);
		lv_obj_set_style_pad_hor(pill, 12, 0);
		lv_obj_set_style_pad_ver(pill, 4, 0);
		lv_obj_set_clickable(pill, false);
		lv_obj_align(pill, LV_ALIGN_TOP_MID, 0, 40);
		status = ui_label(pill, app.font.s, "");
		lv_obj_set_style_text_color(status, app.accent, 0);

		detail = ui_label(card, app.font.s, "");
		lv_obj_set_width(detail, 224);
		lv_label_set_long_mode(detail, LV_LABEL_LONG_MODE_WRAP);
		lv_obj_set_style_text_align(detail, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_set_style_text_color(detail, ui_color_text(), 0);
		lv_obj_set_style_text_opa(detail, LV_OPA_80, 0);
		lv_obj_align(detail, LV_ALIGN_TOP_MID, 0, 74);
	} else {
		t = ui_label(scr, app.font.title, tr(kind == K_STORAGE ? "USB storage" : "USB DAC"));
		lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 110);
		status = ui_label(scr, app.font.m, "");
		lv_obj_align(status, LV_ALIGN_TOP_MID, 0, 146);
		detail = ui_label(scr, app.font.s, "");
		lv_obj_set_width(detail, 270);
		lv_label_set_long_mode(detail, LV_LABEL_LONG_MODE_WRAP);
		lv_obj_set_style_text_align(detail, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_set_style_text_color(detail, ui_color_or(0x9a9a9a, ui_color_muted()), 0);
		lv_obj_align(detail, LV_ALIGN_TOP_MID, 0, 178);
	}
	if (kind != K_STORAGE) {
		vol = lv_slider_create(scr);
		if (sky)
			style_sky_slider(vol, rx_layout ? 184 : 192);
		else
			lv_obj_set_width(vol, rx_layout ? 180 : 200);
		lv_slider_set_range(vol, 0, 100);
		lv_obj_align(vol, LV_ALIGN_TOP_MID, 0, sky ? (rx_layout ? 271 : 252) : (rx_layout ? 274 : 232));
		lv_obj_add_event_cb(vol, vol_changed, LV_EVENT_VALUE_CHANGED, NULL);
	}
	b = ui_text_button(scr, tr("Back to player"), on_leave, NULL);
	if (sky) {
		lv_obj_set_height(b, rx_layout ? 40 : 42);
		lv_obj_set_style_pad_hor(b, 20, 0);
		lv_obj_align(b, LV_ALIGN_BOTTOM_MID, 0, rx_layout ? -28 : -36);
	} else {
		lv_obj_align(b, LV_ALIGN_BOTTOM_MID, 0, rx_layout ? -24 : -44);
	}
	app_listen(scr, EV_SYS | EV_VOLUME | EV_SETTINGS, refresh, NULL);
	refresh(0, NULL);
	return scr;
}

static bool back(lv_obj_t *scr)
{
	(void)scr;
	return true;
}

const struct screen_ops scr_mode = { .name = "mode", .create = create, .back = back };
