/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "beamproc.h"
#include "mpdc.h"
#include "scr_sanctuary.h"
#include "scr_smart_pl.h"
#include "ui.h"
#include "weather.h"
#include "webdemo.h"

#include <disc/conn.h>
#include <disc/eq.h>
#include <disc/kv.h>
#include <disc/settings.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysinfo.h>
#include <unistd.h>

static uint32_t pending;
static bool restart;
static int64_t sleep_until;

static void unavailable(void)
{
	ui_toast("Unavailable in the browser demo");
}

void sysc_init(void)
{
	app.sys.connected = true;
	app.sys.screen_on = true;
	app.sys.volume = 42;
	app.sys.jack = 35;
	app.sys.bt_bat = -1;
	strcpy(app.sys.ota.state, "off");
	app.bat = (struct batstate){ .valid = true, .cap = 82, .mv = 3940, .temp = 245 };
	strcpy(app.bat.state, "battery");
}

static void screen(bool on, bool locked)
{
	app.sys.screen_on = on;
	app.sys.locked = locked;
	if (!on)
		opensky_saver_close();
	disp_set_active(on);
	lock_update();
	pending |= EV_SYS | EV_STATUS | EV_SECOND;
}

void webdemo_power(void)
{
	screen(!app.sys.screen_on, app.sys.screen_on ? set_get_bool("lock.enabled") : app.sys.locked);
}

void sysc_set(const char *key, const char *value)
{
	if (!strcmp(key, "play.order")) {
		mpdc_set_order(value);
		return;
	}
	if (!strcmp(key, "ota.enabled") || !strcmp(key, "lyrics.online")) {
		unavailable();
		return;
	}
	if (!strcmp(key, "ui.theme") && !strcmp(value, set_get(key)))
		return;
	if (set_put(key, value))
		return;
	webdemo_save_settings();
	if (!strcmp(key, "ui.rotation"))
		disp_set_rotation(set_get_int(key));
	else if (!strcmp(key, "ui.theme") || !strcmp(key, "ui.accent") ||
		 !strcmp(key, "ui.language") || !strcmp(key, "ui.font"))
		restart = true;
	else if (!strcmp(key, "weather.enabled"))
		pending |= EV_WEATHER;
	else if (!strcmp(key, "saver.idle"))
		opensky_saver_touch();
	pending |= EV_SETTINGS;
}

void sysc_set_int(const char *key, int value)
{
	char text[24];
	snprintf(text, sizeof(text), "%d", value);
	sysc_set(key, text);
}

static void eq_replace_refs(const char *old_id, const char *new_id)
{
	static const char *const keys[] = { "eq.jack35", "eq.jack44", "eq.spdif", "eq.bt", "eq.usb" };
	bool changed = false;

	for (size_t i = 0; i < sizeof(keys) / sizeof(*keys); i++) {
		const char *cur = set_get(keys[i]);
		if (cur && !strcmp(cur, old_id) && !set_put(keys[i], new_id))
			changed = true;
	}
	if (changed) {
		webdemo_save_settings();
		pending |= EV_SETTINGS;
	}
}

static bool dispatch_eq(const char *line)
{
	char name[EQ_NAME_MAX], to[EQ_NAME_MAX], text[4096], old_id[EQ_NAME_MAX + 4], new_id[EQ_NAME_MAX + 4];
	char old_path[512], new_path[512];

	if (!strncmp(line, "eq put ", 7)) {
		if (!kv_get(line + 7, "name", name, sizeof(name)) || !kv_get(line + 7, "text", text, sizeof(text)) ||
		    !eq_name_valid(name))
			return false;
		snprintf(old_id, sizeof(old_id), "my:%s", name);
		if (!eq_id_path(old_id, old_path, sizeof(old_path)) || eq_write_atomic(old_path, text) < 0)
			return false;
		webdemo_save();
		pending |= EV_EQ;
		return true;
	}
	if (!strncmp(line, "eq rename ", 10)) {
		if (!kv_get(line + 10, "name", name, sizeof(name)) || !kv_get(line + 10, "to", to, sizeof(to)))
			return false;
		snprintf(old_id, sizeof(old_id), "my:%s", name);
		snprintf(new_id, sizeof(new_id), "my:%s", to);
		if (!eq_id_path(old_id, old_path, sizeof(old_path)) || !eq_id_path(new_id, new_path, sizeof(new_path)) ||
		    rename(old_path, new_path) != 0)
			return false;
		eq_replace_refs(old_id, new_id);
		webdemo_save();
		pending |= EV_EQ;
		return true;
	}
	if (!strncmp(line, "eq delete ", 10)) {
		if (!kv_get(line + 10, "name", name, sizeof(name)) || eq_store_delete(name) < 0)
			return false;
		snprintf(old_id, sizeof(old_id), "my:%s", name);
		eq_replace_refs(old_id, "");
		webdemo_save();
		pending |= EV_EQ;
		return true;
	}
	return false;
}

static bool dispatch(const char *line)
{
	int value;
	if (sscanf(line, "vol %d", &value) == 1) {
		app.sys.volume = value < 0 ? 0 : value > 100 ? 100 : value;
		pending |= EV_VOLUME;
	} else if (!strcmp(line, "screen unlock")) {
		screen(true, false);
	} else if (!strcmp(line, "screen lock")) {
		screen(true, true);
	} else if (sscanf(line, "sleep %d", &value) == 1 && value >= 0 && value <= 1440) {
		app.sys.sleep_left = app.sys.sleep_total = value * 60;
		sleep_until = value ? mono_ms() + (int64_t)value * 60000 : 0;
		pending |= EV_SYS;
	} else if (!strcmp(line, "charge full") || !strcmp(line, "charge limit")) {
		app.bat.skip = !strcmp(line, "charge limit");
		pending |= EV_BAT;
	} else if (!strncmp(line, "eq ", 3)) {
		if (!dispatch_eq(line)) {
			unavailable();
			return false;
		}
	} else if (!strcmp(line, "library scan") || !strcmp(line, "library rescan")) {
		pending |= EV_UPDATE | EV_DB;
	} else if (!strcmp(line, "library reset")) {
		pending |= EV_DB;
		ui_toast("Library refreshed");
	} else if (!strncmp(line, "time set ", 9)) {
		ui_toast("Clock is synced with browser");
	} else if (!strncmp(line, "screen ", 7) || !strcmp(line, "drawn")) {
		/* Screen activity and keep-awake are already handled by the browser loop. */
	} else {
		unavailable();
		return false;
	}
	return true;
}

bool sysc_send(const char *fmt, ...)
{
	char line[512];
	va_list args;
	va_start(args, fmt);
	vsnprintf(line, sizeof(line), fmt, args);
	va_end(args);
	return dispatch(line);
}

void sysc_send_line(const char *line) { dispatch(line); }
void sysc_alive(void) {}

void webdemo_sys_tick(void)
{
	if (restart)
		ui_restart();
	if (sleep_until) {
		int64_t remaining = sleep_until - mono_ms();
		int seconds = remaining > 0 ? (int)((remaining + 999) / 1000) : 0;
		if (seconds != app.sys.sleep_left) {
			app.sys.sleep_left = seconds;
			pending |= EV_SYS;
		}
		if (!seconds) {
			sleep_until = 0;
			app.sys.sleep_total = 0;
			if (app.mpd.state == PS_PLAY)
				mpdc_toggle();
			screen(false, set_get_bool("lock.enabled"));
		}
	}
	uint32_t events = pending;
	pending = 0;
	if (events)
		app_notify(events);
}

static int reply(char *out, size_t len, const char *text)
{
	int n = snprintf(out, len, "%s", text);
	if (n < 0 || (size_t)n >= len) {
		errno = ENOSPC;
		return -1;
	}
	return n;
}

int disc_request(const char *sock, const char *cmd, char *out, size_t len, int timeout_ms)
{
	(void)sock;
	(void)timeout_ms;
	if (!strcmp(cmd, "bt list\n"))
		return reply(out, len, "= adapter present=0\nok\n");
	if (!strcmp(cmd, "eq status\n"))
		return reply(out, len, "=eq btset=0\nok\n");
	if (!strcmp(cmd, "wifi status\n"))
		return reply(out, len, "=wifi connected=0\nok\n");
	return reply(out, len, "err msg=\"Unavailable in the browser demo\"\n");
}

int discd_request(const char *cmd, char *out, size_t len, int timeout_ms)
{
	(void)cmd;
	(void)timeout_ms;
	return reply(out, len, "cap=82 mv=3940 ma=-180 temp=245 state=battery vbus=none stage=none cycles=12 health=Good ichg=0\n");
}

bool disc_card_writable(void) { return false; }
void disc_card_restore(bool remounted) { (void)remounted; }

void plimport_init(void) {}
int plimport_busy(void) { return 0; }
void plimport_ask(const char *path) { (void)path; unavailable(); }
void plimport_file(const char *path, bool open) { (void)path; (void)open; unavailable(); }

struct beamproc *beamproc_start(char *const argv[], bool commands, const struct beamproc_ops *ops, void *ctx)
{
	(void)argv; (void)commands; (void)ops; (void)ctx;
	return NULL;
}
void beamproc_send(struct beamproc *p, const char *cmd) { (void)p; (void)cmd; }
void beamproc_stop(struct beamproc *p) { (void)p; }

static lv_obj_t *sanctuary_create(void *arg)
{
	(void)arg;
	lv_obj_t *scr = ui_screen("Ambient Sanctuary", NULL);
	lv_obj_t *msg = lv_label_create(scr);
	lv_label_set_text(msg, "Unavailable in the browser demo");
	lv_obj_center(msg);
	return scr;
}

const struct screen_ops scr_sanctuary = { .name = "sanctuary", .create = sanctuary_create };
void sanctuary_pause(void) {}

static lv_obj_t *smart_pl_create(void *arg)
{
	(void)arg;
	lv_obj_t *scr = ui_screen("Smart Playlists", NULL);
	lv_obj_t *msg = lv_label_create(scr);
	lv_label_set_text(msg, "Unavailable in the browser demo");
	lv_obj_center(msg);
	return scr;
}

const struct screen_ops scr_smart_pl = { .name = "smart_pl", .create = smart_pl_create };

int sysinfo(struct sysinfo *info)
{
	if (!info)
		return -1;
	memset(info, 0, sizeof(*info));
	info->uptime = 3600;
	info->totalram = 117UL * 1024 * 1024;
	info->freeram = 72UL * 1024 * 1024;
	info->mem_unit = 1;
	return 0;
}
