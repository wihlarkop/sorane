#include "app.h"
#include "lang.h"
#include "scr_ear_quiz.h"
#include "fsdir.h"
#include "mpdc.h"
#include "sleep_fade.h"
#include "scr_sanctuary.h"
#include "ui.h"
#include "scr_desk.h"
#include "weather.h"

#include <disc/conn.h>
#include <disc/kv.h>
#include <disc/settings.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static struct lconn conn = { .fd = -1 };
static lv_timer_t *retry;
static struct sleep_fade_state sleep_fade;

static void update_events(void)
{
	if (conn.fd >= 0)
		loop_events(conn.fd, POLLIN | (lc_pending(&conn) ? POLLOUT : 0));
}

/* Lines the UI sends on its own; everything else is something the user asked for. */
static bool automatic(const char *fmt)
{
	return !strncmp(fmt, "screen ", 7) || !strncmp(fmt, "pong", 4) || !strcmp(fmt, "drawn") || !strncmp(fmt, "hello", 5);
}

/* Long work on the UI thread: tell the watchdog the UI is still making progress. */
void sysc_alive(void)
{
	if (conn.fd < 0)
		return;
	lc_puts(&conn, "pong 0\n");
	lc_flush(&conn);
	update_events();
}

bool sysc_send(const char *fmt, ...)
{
	char buf[1024];
	va_list ap;

	if (conn.fd < 0) {
		if (!automatic(fmt))
			ui_toast("System service not running");
		return false;
	}
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
	va_end(ap);
	strcat(buf, "\n");
	lc_puts(&conn, buf);
	update_events();
	return true;
}

void sysc_send_line(const char *line)
{
	if (conn.fd < 0) {
		ui_toast("System service not running");
		return;
	}
	lc_puts(&conn, line);
	lc_puts(&conn, "\n");
	update_events();
}

void sysc_set(const char *key, const char *val)
{
	sysc_send("set %s %s", key, val);
}

void sysc_set_int(const char *key, int val)
{
	char num[16];
	snprintf(num, sizeof(num), "%d", val);
	sysc_set(key, num);
}

static void parse_screen(const char *line, const char *key)
{
	char st[8];
	bool was_on = app.sys.screen_on;

	kv_get(line, key, st, sizeof(st));
	app.sys.screen_on = strcmp(st, "off") != 0;
	app.sys.dimmed = !strcmp(st, "dim");
	app.sys.locked = kv_get_int(line, "locked", 0);
	if (!app.sys.screen_on || app.sys.locked)
		sanctuary_pause();
	disp_set_active(app.sys.screen_on);
	if (!app.sys.screen_on) {
		opensky_saver_close();
		desk_clock_close();
	} else if (app.sys.locked) {
		desk_clock_close();
	}
	lock_update();
	if (app.sys.screen_on && !was_on) {
		opensky_saver_touch();
		app_notify(EV_SYS | EV_STATUS | EV_SECOND);
		lv_refr_now(NULL);
	}
	if (app.sys.screen_on)
		sysc_send("drawn");
	else
		state_save();
	if (!app.sys.screen_on && discui_opensky_restart_needed())
		ui_restart();
}

static bool volume_fixed(void)
{
	const char *m = disc_boot_mode();

	return set_get_bool("audio.spdif") && (!strcmp(m, "usbdac") || !strcmp(m, "airplay") || !strcmp(m, "rtp"));
}

static void sleep_fade_run(void)
{
	int target_vol = -1;
	enum sleep_fade_action act;

	if (!app.sys.connected || conn.fd < 0 || app.sys.shutting_down)
		return;
	if (sleep_fade.sync_left_s > 0)
		app.sys.sleep_left = sleep_fade_effective_left(&sleep_fade, mono_ms());
	act = sleep_fade_step(&sleep_fade, ui_theme_is_opensky() && !app.safe_mode,
			      app.mpd.state == PS_PLAY, volume_fixed(), app.sys.volume,
			      (int)app.sys.out, !strcmp(set_get("play.sleep_action"), "poweroff"),
			      mono_ms(), &target_vol);
	if (act == SLEEP_FADE_SET_VOL) {
		state_set_int("sleep.restore_vol", sleep_fade.orig_vol);
		sysc_send("vol %d", target_vol);
	} else if (act == SLEEP_FADE_RESTORE_VOL) {
		sysc_send("vol %d", target_vol);
		state_set("sleep.restore_vol", NULL);
	} else if (act == SLEEP_FADE_PRE_POWEROFF) {
		if (app.mpd.state == PS_PLAY)
			mpdc_toggle();
		sysc_send("vol %d", target_vol);
		lc_flush(&conn);
		state_set("sleep.restore_vol", NULL);
	}
}

void sysc_sleep_fade_sync_playback(void)
{
	sleep_fade_run();
}

static void theme_tick(lv_timer_t *timer)
{
	(void)timer;
	sleep_fade_run();
	if (!app.sys.screen_on && discui_opensky_restart_needed())
		ui_restart();
}

static void parse_bat(const char *line)
{
	app.bat.valid = true;
	app.bat.cap = kv_get_int(line, "cap", -1);
	app.bat.mv = kv_get_int(line, "mv", 0);
	app.bat.ma = kv_get_int(line, "ma", 0);
	app.bat.temp = kv_get_int(line, "temp", 0);
	app.bat.skip = kv_get_int(line, "skip", 0);
	kv_get(line, "state", app.bat.state, sizeof(app.bat.state));
	kv_get(line, "vbus", app.bat.vbus, sizeof(app.bat.vbus));
	kv_get(line, "stage", app.bat.stage, sizeof(app.bat.stage));
	app.bat.valid = app.bat.cap >= 0;
	app_notify(EV_BAT);
}

static void parse_bt(const char *line, const char *name_key, const char *bat_key, const char *codec_key)
{
	kv_get(line, name_key, app.sys.bt_name, sizeof(app.sys.bt_name));
	kv_get(line, codec_key, app.sys.bt_codec, sizeof(app.sys.bt_codec));
	app.sys.bt_bat = kv_get_int(line, bat_key, -1);
}

static void rx_str(const char *line, const char *prefix, const char *name, char *out, size_t len)
{
	char key[24];

	snprintf(key, sizeof(key), "%s%s", prefix, name);
	if (!kv_get(line, key, out, len))
		out[0] = 0;
}

static void parse_rx(const char *line, const char *prefix)
{
	char key[24];

	rx_str(line, prefix, "status", app.sys.rx.status, sizeof(app.sys.rx.status));
	rx_str(line, prefix, "title", app.sys.rx.title, sizeof(app.sys.rx.title));
	rx_str(line, prefix, "artist", app.sys.rx.artist, sizeof(app.sys.rx.artist));
	rx_str(line, prefix, "album", app.sys.rx.album, sizeof(app.sys.rx.album));
	rx_str(line, prefix, "name", app.sys.rx.name, sizeof(app.sys.rx.name));
	snprintf(key, sizeof(key), "%srate", prefix);
	app.sys.rx.rate = kv_get_int(line, key, 0);
	snprintf(key, sizeof(key), "%svisible", prefix);
	app.sys.rx.visible = kv_get_int(line, key, 0);
}

static void parse_ap(const char *line)
{
	kv_get(line, "apstate", app.sys.ap.state, sizeof(app.sys.ap.state));
	kv_get(line, "apclient", app.sys.ap.client, sizeof(app.sys.ap.client));
	kv_get(line, "aptitle", app.sys.ap.title, sizeof(app.sys.ap.title));
	kv_get(line, "apartist", app.sys.ap.artist, sizeof(app.sys.ap.artist));
	kv_get(line, "apalbum", app.sys.ap.album, sizeof(app.sys.ap.album));
	kv_get(line, "apname", app.sys.ap.name, sizeof(app.sys.ap.name));
	kv_get(line, "apssid", app.sys.ap.ssid, sizeof(app.sys.ap.ssid));
	kv_get(line, "apip", app.sys.ap.ip, sizeof(app.sys.ap.ip));
	app.sys.ap.remote = kv_get_int(line, "apremote", 0);
}

static void parse_rtp(const char *line)
{
	kv_get(line, "rtpstate", app.sys.rtp.state, sizeof(app.sys.rtp.state));
	kv_get(line, "rtpname", app.sys.rtp.name, sizeof(app.sys.rtp.name));
	kv_get(line, "rtppeer", app.sys.rtp.peer, sizeof(app.sys.rtp.peer));
	kv_get(line, "rtpssid", app.sys.rtp.ssid, sizeof(app.sys.rtp.ssid));
	kv_get(line, "rtpip", app.sys.rtp.ip, sizeof(app.sys.rtp.ip));
	kv_get(line, "rtpout", app.sys.rtp.out, sizeof(app.sys.rtp.out));
	app.sys.rtp.rate = kv_get_int(line, "rtprate", 0);
	app.sys.rtp.bits = kv_get_int(line, "rtpbits", 0);
}

static void parse_ota(const char *line)
{
	kv_get(line, "ota", app.sys.ota.state, sizeof(app.sys.ota.state));
	kv_get(line, "otalabel", app.sys.ota.label, sizeof(app.sys.ota.label));
	kv_get(line, "otaerr", app.sys.ota.err, sizeof(app.sys.ota.err));
	app.sys.ota.size = kv_get_int(line, "otasize", 0);
	app.sys.ota.notes = kv_get_int(line, "otanotes", 0);
	app.sys.ota.pct = kv_get_int(line, "otapct", 0);
	app.sys.ota.need = kv_get_int(line, "otaneed", 0);
	kv_get(line, "otaphase", app.sys.ota.phase, sizeof(app.sys.ota.phase));
	kv_get(line, "otamap", app.sys.ota.map, sizeof(app.sys.ota.map));
	app.sys.ota.blocks = kv_get_int(line, "otablocks", 0);
	app.sys.ota.done = kv_get_int(line, "otadone", 0);
	app.sys.ota.dur = kv_get_int(line, "otadur", 0);
	app.sys.ota.left = kv_get_int(line, "otaleft", 0);
	ota_overlay_update();
}

static void parse_power(const char *line, bool initial)
{
	app.sys.powered = kv_get_int(line, "powered", 0);
	kv_get(line, "profile", app.sys.profile, sizeof(app.sys.profile));
	app.sys.lowbat = kv_get_int(line, "lowbat", 0);
	app.bat.skip = kv_get_int(line, "batskip", app.bat.skip);
	if (kv_get_int(line, "cap", -1) >= 0 && !app.bat.valid) {
		app.bat.valid = true;
		app.bat.cap = kv_get_int(line, "cap", -1);
		kv_get(line, "batstate", app.bat.state, sizeof(app.bat.state));
	}
	lowbat_update();
	app_notify(EV_SYS | EV_BAT);
	desk_clock_on_power(initial);
}

static void update_sleep_left(int left)
{
	int restore_vol = -1;

	if (sleep_fade_sync_timer(&sleep_fade, left, mono_ms(), &restore_vol) == SLEEP_FADE_RESTORE_VOL &&
	    app.sys.connected && conn.fd >= 0) {
		sysc_send("vol %d", restore_vol);
		state_set("sleep.restore_vol", NULL);
	}
	app.sys.sleep_left = left;
	if (left <= 0)
		app.sys.sleep_total = 0;
	else if (left > app.sys.sleep_total)
		app.sys.sleep_total = left;
}

static void on_line(struct lconn *c, char *line, void *arg)
{
	char tag[16], v[512];

	(void)c;
	(void)arg;
	kv_word(line, 0, tag, sizeof(tag));
	if ((!strcmp(tag, "!state") || !strcmp(tag, "!vol")) && kv_get(line, "out", v, sizeof(v)))
		app.sys.out = !strcmp(v, "usb") ? OUT_USB : !strcmp(v, "bt") ? OUT_BT : OUT_DAC;
	if (!strcmp(tag, "!ping")) {
		sysc_send("pong %ld", kv_get_int(line, "n", 0));
	} else if (!strcmp(tag, "!state")) {
		bool was_wifi = app.sys.wifi_connected;
		app.sys.wifi_connected = kv_get_int(line, "wifi_connected", 0);
		if (was_wifi != app.sys.wifi_connected) {
			lyrics_wifi_changed(app.sys.wifi_connected);
			weather_wifi_changed(app.sys.wifi_connected);
		}
		parse_screen(line, "screen");
		app.sys.volume = kv_get_int(line, "vol", 0);
		app.sys.jack = kv_get_int(line, "jack", 35);
		kv_get(line, "usbname", app.sys.usb_name, sizeof(app.sys.usb_name));
		kv_get(line, "btdev", app.sys.bt_dev, sizeof(app.sys.bt_dev));
		parse_bt(line, "btname", "btbat", "btcodec");
		app.sys.usb = kv_get_int(line, "usb", 0);
		app.sys.mode_always = kv_get_int(line, "always", 0);
		app.sys.uac_rate = kv_get_int(line, "uacrate", 0);
		parse_rx(line, "rx");
		parse_ap(line);
		parse_rtp(line);
		update_sleep_left(kv_get_int(line, "sleep", 0));
		parse_ota(line);
		parse_power(line, true);
		if (app.sys.sleep_left == 0 && ui_theme_is_opensky() && !volume_fixed()) {
			int saved = state_get_int("sleep.restore_vol", -1);
			if (saved >= 0) {
				if (saved > 0 && app.sys.volume < saved)
					sysc_send("vol %d", saved);
				state_set("sleep.restore_vol", NULL);
				state_save();
			}
		}

	} else if (!strcmp(tag, "!wifi")) {
		bool was_wifi = app.sys.wifi_connected;
		app.sys.wifi_connected = kv_get_int(line, "connected", 0);
		if (was_wifi != app.sys.wifi_connected) {
			lyrics_wifi_changed(app.sys.wifi_connected);
			weather_wifi_changed(app.sys.wifi_connected);
		}
		app_notify(EV_SYS);
	} else if (!strcmp(tag, "!ota")) {
		parse_ota(line);
		app_notify(EV_SYS);
	} else if (!strcmp(tag, "!screen")) {
		parse_screen(line, "state");
	} else if (!strcmp(tag, "!vol")) {
		app.sys.volume = kv_get_int(line, "pct", 0);
		kv_get(line, "src", v, sizeof(v));
		if (sleep_fade_on_external_vol(&sleep_fade, app.sys.volume,
					       !strcmp(v, "headset") || !strcmp(v, "phone")))
			state_set("sleep.restore_vol", NULL);
		app_notify(EV_VOLUME);
		if (!strcmp(v, "headset") || !strcmp(v, "phone"))
			ui_volume_overlay();
	} else if (!strcmp(tag, "!bat")) {
		parse_bat(line);
	} else if (!strcmp(tag, "!bt")) {
		kv_get(line, "dev", app.sys.bt_dev, sizeof(app.sys.bt_dev));
		parse_bt(line, "name", "battery", "codec");
		app_notify(EV_SYS);
	} else if (!strcmp(tag, "!jack")) {
		app.sys.jack = kv_get_int(line, "jack", 35);
		app_notify(EV_SYS | EV_EQ);
	} else if (!strcmp(tag, "!usbdac")) {
		kv_get(line, "usbname", app.sys.usb_name, sizeof(app.sys.usb_name));
		app_notify(EV_SYS);
	} else if (!strcmp(tag, "!btrx")) {
		parse_rx(line, "");
		app_notify(EV_SYS);
	} else if (!strcmp(tag, "!airplay")) {
		parse_ap(line);
		app_notify(EV_SYS);
	} else if (!strcmp(tag, "!rtp")) {
		parse_rtp(line);
		app_notify(EV_SYS);
	} else if (!strcmp(tag, "!mode")) {
		app.sys.usb = kv_get_int(line, "usb", 0);
		app.sys.mode_always = kv_get_int(line, "always", 0);
		app_notify(EV_SYS);
	} else if (!strcmp(tag, "!uac")) {
		app.sys.uac_rate = kv_get_int(line, "rate", 0);
		app_notify(EV_SYS);
	} else if (!strcmp(tag, "!power")) {
		parse_power(line, false);
	} else if (!strcmp(tag, "!sleep")) {
		update_sleep_left(kv_get_int(line, "left", 0));
		app_notify(EV_SYS);
	} else if (!strcmp(tag, "!toast")) {
		char kind[24];
		if (kv_get(line, "kind", kind, sizeof(kind)) && !strcmp(kind, "output")) {
			char out[16], eq[64], msg[192];
			const char *label;
			int pct = kv_get_int(line, "pct", 0);

			kv_get(line, "out", out, sizeof(out));
			kv_get(line, "eq", eq, sizeof(eq));
			if (!strcmp(out, "jack44"))
				label = tr("4.4 mm");
			else if (!strcmp(out, "jack35"))
				label = tr("3.5 mm");
			else if (!strcmp(out, "spdif"))
				label = tr("S/PDIF");
			else if (!strcmp(out, "bt"))
				label = app.sys.bt_name[0] ? app.sys.bt_name : tr("Bluetooth");
			else if (!strcmp(out, "usb"))
				label = app.sys.usb_name[0] ? app.sys.usb_name : tr("USB DAC");
			else
				label = out;
			snprintf(msg, sizeof(msg), tr("%s · %d%% · EQ %s"), label, pct, eq[0] ? eq : tr("Off"));
			ui_toast(msg);
		} else {
			kv_get(line, "text", v, sizeof(v));
			ui_toast(v);
		}
	} else if (!strcmp(tag, "!set")) {
		char key[64];
		kv_get(line, "key", key, sizeof(key));
		kv_get(line, "val", v, sizeof(v));
		set_put(key, v);
		if (!strcmp(key, "ui.language")) {
			lang_load(v);
			ui_restart();
		} else if (!strcmp(key, "ui.font") || !strcmp(key, "ui.accent") || !strcmp(key, "ui.theme"))
			ui_restart();
		else if (!strcmp(key, "ui.rotation")) {
			if (desk_clock_active())
				disp_set_rotation((set_get_int(key) + desk_clock_rotation()) % 360);
			else
				disp_set_rotation(set_get_int(key));
		}
		else if (!strcmp(key, "lyrics.charset") || !strcmp(key, "lyrics.online"))
			lyrics_invalidate();
		else if (!strcmp(key, "weather.enabled") || !strcmp(key, "weather.city") || !strcmp(key, "time.zone"))
			weather_settings_changed();
		else if (!strncmp(key, "saver.", 6))
			opensky_saver_close();
		app_notify(EV_SETTINGS);
	} else if (!strcmp(tag, "!eq")) {
		app_notify(EV_EQ);
	} else if (!strcmp(tag, "!quiz")) {
		ear_quiz_reply(line);
	} else if (!strcmp(tag, "!mount")) {
		fsdir_invalidate();
		lyrics_invalidate();
		app_notify(EV_MOUNT);
	} else if (!strcmp(tag, "!shutdown")) {
		int restore_vol = -1;
		app.sys.shutting_down = true;
		if (sleep_fade_on_shutdown(&sleep_fade, &restore_vol) == SLEEP_FADE_RESTORE_VOL &&
		    conn.fd >= 0 && !volume_fixed()) {
			sysc_send("vol %d", restore_vol);
			lc_flush(&conn);
			state_set("sleep.restore_vol", NULL);
		}
		sanctuary_pause();
		opensky_saver_close();
		desk_clock_close();
		state_save();
		favs_save();
		ui_shutdown_overlay(kv_get_int(line, "reboot", 0));
	} else if (!strcmp(tag, "!key")) {
		opensky_saver_touch();
		if (opensky_saver_active()) {
			opensky_saver_close();
			return;
		}
		kv_get(line, "action", v, sizeof(v));
		if (!strncmp(v, "vol_", 4)) {
			if (sleep_fade_on_external_vol(&sleep_fade, app.sys.volume, true))
				state_set("sleep.restore_vol", NULL);
			if (!volume_fixed())
				ui_volume_overlay();
		}
	} else if (!strcmp(tag, "err")) {
		kv_get(line, "msg", v, sizeof(v));
		if (!scan_handle_error(v))
			ui_toast(v);
	}
}

static void disconnect(void);

static void on_fd(int fd, short revents, void *ctx)
{
	(void)fd;
	(void)ctx;
	if (revents & POLLOUT)
		lc_flush(&conn);
	if (revents & (POLLIN | POLLHUP | POLLERR))
		lc_read(&conn, on_line, NULL);
	if (conn.dead || conn.eof)
		disconnect();
	else
		update_events();
}

static void try_connect(lv_timer_t *t)
{
	int fd = unix_connect(DISCSYS_SOCK, 1000);

	(void)t;
	if (fd < 0)
		return;
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
	lc_init(&conn, fd, 256 * 1024);
	loop_watch(fd, POLLIN, on_fd, NULL);
	app.sys.connected = true;
	lv_timer_pause(retry);
	sysc_send("hello ui");
}

static void disconnect(void)
{
	bool was_wifi = app.sys.wifi_connected;
	loop_unwatch(conn.fd);
	lc_close(&conn);
	conn.fd = -1;
	app.sys.connected = false;
	sanctuary_pause();
	app.sys.wifi_connected = false;
	sleep_fade_init(&sleep_fade);
	if (was_wifi) {
		lyrics_wifi_changed(false);
		weather_wifi_changed(false);
	}
	app.sys.bt_dev[0] = 0;
	app.sys.bt_bat = -1;
	app_notify(EV_SYS);
	if (!app.sys.screen_on) {
		app.sys.screen_on = true;
		disp_set_active(true);
	}
	lv_timer_resume(retry);
}

void sysc_init(void)
{
	sleep_fade_init(&sleep_fade);
	app.sys.screen_on = true;
	app.sys.bt_bat = -1;
	retry = lv_timer_create(try_connect, 2000, NULL);
	lv_timer_create(theme_tick, 1000, NULL);
	try_connect(NULL);
}
