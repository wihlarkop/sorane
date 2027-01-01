/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Diagnostics dashboard screen (Settings -> System -> Diagnostics) and
 * secret-free bug report exporter UI.
 */
#include "scr_diag.h"
#include "cardio.h"
#include "lang.h"

#include <disc/conn.h>
#include <disc/kv.h>
#include <disc/paths.h>
#include <disc/release.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>

#define DIAG_MAX_ROWS 24

enum diag_row_kind {
	DR_HEADER,
	DR_KV,
	DR_WARNINGS,
	DR_EXPORT,
};

struct diag_row {
	enum diag_row_kind kind;
	char text[160];
	char sub[160];
	bool accent;
	bool dim;
};

struct diag_scr {
	lv_obj_t *scr;
	lv_obj_t *list;
	lv_timer_t *timer;
	struct diag_row rows[DIAG_MAX_ROWS];
	int n;
	char export_sub[160];
	char warn_buf[2048];
	int warn_count;
};

static void style_rows(lv_obj_t *list)
{
	int n, first;
	bool dark;

	if (!ui_theme_is_opensky() || !list)
		return;
	n = vlist_count(list);
	first = vlist_first(list);
	dark = ui_theme_is_dark();
	for (int i = first; i < n && i < first + 12; i++) {
		lv_obj_t *obj = vlist_row_obj(list, i);
		struct vrow r;

		if (!obj)
			continue;
		vlist_get_row(list, i, &r);
		if (r.header) {
			continue;
		} else if (r.active) {
			lv_obj_set_style_bg_color(obj, dark ? ui_color_sky_frame() : ui_color_accent_soft(), 0);
			lv_obj_set_style_bg_opa(obj, dark ? 52 : LV_OPA_80, 0);
			lv_obj_set_style_border_width(obj, 1, 0);
			lv_obj_set_style_border_color(obj, app.accent, 0);
			lv_obj_set_style_border_opa(obj, dark ? LV_OPA_80 : LV_OPA_60, 0);
		} else if (dark && (r.icon || r.text[0] || r.sub[0] || r.right[0] || r.swatch)) {
			lv_obj_set_style_bg_color(obj, ui_color_sky_frame(), 0);
			lv_obj_set_style_bg_opa(obj, 34, 0);
			lv_obj_set_style_border_width(obj, 1, 0);
			lv_obj_set_style_border_color(obj, ui_color_sky_frame(), 0);
			lv_obj_set_style_border_opa(obj, LV_OPA_20, 0);
		}
	}
}

static void on_list_scroll(lv_event_t *e)
{
	style_rows(lv_event_get_user_data(e));
}

static void attach_opensky(lv_obj_t *list)
{
	uint32_t n;

	if (!ui_theme_is_opensky() || !list)
		return;
	n = lv_obj_get_child_count(list);
	for (uint32_t i = 0; i < n; i++) {
		lv_obj_t *c = lv_obj_get_child(list, i);
		if (lv_obj_get_scroll_dir(c) == LV_DIR_VER) {
			lv_obj_add_event_cb(c, on_list_scroll, LV_EVENT_SCROLL, list);
			break;
		}
	}
}

static void add_header(struct diag_scr *d, const char *title)
{
	if (d->n >= DIAG_MAX_ROWS)
		return;
	struct diag_row *r = &d->rows[d->n++];
	memset(r, 0, sizeof(*r));
	r->kind = DR_HEADER;
	snprintf(r->text, sizeof(r->text), "%s", tr(title));
}

static void add_kv(struct diag_scr *d, const char *label, const char *sub)
{
	if (d->n >= DIAG_MAX_ROWS)
		return;
	struct diag_row *r = &d->rows[d->n++];
	memset(r, 0, sizeof(*r));
	r->kind = DR_KV;
	snprintf(r->text, sizeof(r->text), "%s", tr(label));
	snprintf(r->sub, sizeof(r->sub), "%s", sub ? sub : "");
}

static void fmt_kb(char *out, size_t len, unsigned long long kb)
{
	if (kb < 1024ULL)
		snprintf(out, len, "%llu KB", kb);
	else if (kb < 1000ULL << 10)
		snprintf(out, len, "%llu MB", kb >> 10);
	else
		snprintf(out, len, "%.1f GB", (double)kb / (1024.0 * 1024.0));
}

static void fmt_uptime(char *out, size_t len, long sec)
{
	long days = sec / 86400;
	long hrs = (sec / 3600) % 24;
	long mins = (sec / 60) % 60;

	if (days > 0)
		snprintf(out, len, "%ld d %ld h %02ld min", days, hrs, mins);
	else if (hrs > 0)
		snprintf(out, len, "%ld h %02ld min", hrs, mins);
	else
		snprintf(out, len, "%ld min", mins);
}

static void build_from_discsys(struct diag_scr *d, char *reply)
{
	char fw_ver[64] = "?", fw_kern[48] = "?";
	long uptime_s = 0;
	long mem_total = 0, mem_avail = 0, mem_usable = 0, high_atomic = 0;
	long rss_mpd = -1, rss_discd = -1, rss_sys = -1, rss_ui = -1;
	long data_free = 0, data_total = 0, sd_free = 0, sd_total = 0;
	int data_ok = 0, sd_mounted = 0, sd_ok = 0;
	int bat_valid = 0, bat_cap = 0, bat_mv = 0, bat_ma = 0, bat_temp = 0;
	char bat_state[16] = "", bat_vbus[16] = "";
	int mpd_up = 0, discd_up = 0, wifi_up = 0, bt_on = 0, bt_conn = 0;
	char line_buf[160], sub_buf[160];
	char *save = NULL;

	d->warn_count = 0;
	d->warn_buf[0] = '\0';

	for (char *ln = strtok_r(reply, "\n", &save); ln; ln = strtok_r(NULL, "\n", &save)) {
		if (!strncmp(ln, "= fw ", 5)) {
			kv_get(ln + 2, "version", fw_ver, sizeof(fw_ver));
			kv_get(ln + 2, "kernel", fw_kern, sizeof(fw_kern));
			uptime_s = kv_get_int(ln + 2, "uptime_s", 0);
		} else if (!strncmp(ln, "= mem ", 6)) {
			mem_total = kv_get_int(ln + 2, "total_kb", 0);
			mem_avail = kv_get_int(ln + 2, "avail_kb", 0);
			mem_usable = kv_get_int(ln + 2, "usable_kb", 0);
			high_atomic = kv_get_int(ln + 2, "high_atomic_kb", 0);
		} else if (!strncmp(ln, "= rss ", 6)) {
			rss_mpd = kv_get_int(ln + 2, "mpd_kb", -1);
			rss_discd = kv_get_int(ln + 2, "discd_kb", -1);
			rss_sys = kv_get_int(ln + 2, "discsys_kb", -1);
			rss_ui = kv_get_int(ln + 2, "discui_kb", -1);
		} else if (!strncmp(ln, "= storage ", 10)) {
			data_ok = (int)kv_get_int(ln + 2, "data_ok", 0);
			data_free = kv_get_int(ln + 2, "data_free_kb", 0);
			data_total = kv_get_int(ln + 2, "data_total_kb", 0);
			sd_mounted = (int)kv_get_int(ln + 2, "sd_mounted", 0);
			sd_ok = (int)kv_get_int(ln + 2, "sd_ok", 0);
			sd_free = kv_get_int(ln + 2, "sd_free_kb", 0);
			sd_total = kv_get_int(ln + 2, "sd_total_kb", 0);
		} else if (!strncmp(ln, "= bat ", 6)) {
			bat_valid = (int)kv_get_int(ln + 2, "valid", 0);
			bat_cap = (int)kv_get_int(ln + 2, "cap", 0);
			bat_mv = (int)kv_get_int(ln + 2, "mv", 0);
			bat_ma = (int)kv_get_int(ln + 2, "ma", 0);
			bat_temp = (int)kv_get_int(ln + 2, "temp", 0);
			kv_get(ln + 2, "state", bat_state, sizeof(bat_state));
			kv_get(ln + 2, "vbus", bat_vbus, sizeof(bat_vbus));
		} else if (!strncmp(ln, "= svc ", 6)) {
			mpd_up = (int)kv_get_int(ln + 2, "mpd", 0);
			discd_up = (int)kv_get_int(ln + 2, "discd", 0);
			wifi_up = (int)kv_get_int(ln + 2, "wifi", 0);
			bt_on = (int)kv_get_int(ln + 2, "bt_enabled", 0);
			bt_conn = (int)kv_get_int(ln + 2, "bt_connected", 0);
		} else if (!strncmp(ln, "= warn_line ", 12)) {
			char wtext[192] = "";
			if (kv_get(ln + 2, "text", wtext, sizeof(wtext)) && wtext[0]) {
				size_t cur = strlen(d->warn_buf);
				if (cur + strlen(wtext) + 4 < sizeof(d->warn_buf)) {
					snprintf(d->warn_buf + cur, sizeof(d->warn_buf) - cur,
						 "%s• %s", cur ? "\n" : "", wtext);
				}
				d->warn_count++;
			}
		}
	}

	add_header(d, "Battery & Thermal");
	if (bat_valid) {
		snprintf(sub_buf, sizeof(sub_buf), "%d%% · %.2f V · %+d mA",
			 bat_cap, bat_mv / 1000.0, bat_ma);
		add_kv(d, "Charge", sub_buf);
		snprintf(sub_buf, sizeof(sub_buf), "%.1f °C · %s (%s)",
			 bat_temp / 10.0,
			 bat_state[0] ? bat_state : "?",
			 bat_vbus[0] ? bat_vbus : "none");
		add_kv(d, "Thermal", sub_buf);
	} else {
		add_kv(d, "Battery", tr("Unavailable"));
	}

	add_header(d, "Memory");
	{
		char a_str[24], t_str[24], u_str[24];
		fmt_kb(a_str, sizeof(a_str), (unsigned long long)mem_avail);
		fmt_kb(t_str, sizeof(t_str), (unsigned long long)mem_total);
		fmt_kb(u_str, sizeof(u_str), (unsigned long long)mem_usable);
		if (high_atomic > 0) {
			char ha_str[24];
			fmt_kb(ha_str, sizeof(ha_str), (unsigned long long)high_atomic);
			snprintf(sub_buf, sizeof(sub_buf), tr("%s avail / %s (usable %s, HA %s)"),
				 a_str, t_str, u_str, ha_str);
		} else {
			snprintf(sub_buf, sizeof(sub_buf), tr("%s free of %s"), a_str, t_str);
		}
		add_kv(d, "RAM", sub_buf);
	}
	snprintf(sub_buf, sizeof(sub_buf), "mpd %ld · ui %ld · sys %ld · discd %ld KB",
		 rss_mpd, rss_ui, rss_sys, rss_discd);
	add_kv(d, "Process RSS", sub_buf);

	add_header(d, "Storage");
	if (data_ok) {
		char f_str[24], t_str[24];
		fmt_kb(f_str, sizeof(f_str), (unsigned long long)data_free);
		fmt_kb(t_str, sizeof(t_str), (unsigned long long)data_total);
		snprintf(sub_buf, sizeof(sub_buf), tr("%s free of %s"), f_str, t_str);
	} else {
		snprintf(sub_buf, sizeof(sub_buf), "%s", tr("Unavailable"));
	}
	add_kv(d, "Internal (/usr/data)", sub_buf);

	if (!sd_mounted) {
		snprintf(sub_buf, sizeof(sub_buf), "%s", tr("No card"));
	} else if (sd_ok) {
		char f_str[24], t_str[24];
		fmt_kb(f_str, sizeof(f_str), (unsigned long long)sd_free);
		fmt_kb(t_str, sizeof(t_str), (unsigned long long)sd_total);
		snprintf(sub_buf, sizeof(sub_buf), tr("%s free of %s"), f_str, t_str);
	} else {
		snprintf(sub_buf, sizeof(sub_buf), "%s", tr("Unavailable"));
	}
	add_kv(d, "SD card", sub_buf);

	add_header(d, "Services & Uptime");
	fmt_uptime(line_buf, sizeof(line_buf), uptime_s);
	snprintf(sub_buf, sizeof(sub_buf), "%s · %s", line_buf, fw_kern);
	add_kv(d, "Uptime", sub_buf);

	snprintf(sub_buf, sizeof(sub_buf), "%s · %s", fw_ver, app.sys.connected ? "discsys up" : "discsys down");
	add_kv(d, "Firmware", sub_buf);

	snprintf(sub_buf, sizeof(sub_buf), "MPD %s · Wi-Fi %s · BT %s",
		 mpd_up ? tr("up") : tr("down"),
		 wifi_up ? tr("up") : tr("down"),
		 bt_conn ? tr("connected") : (bt_on ? tr("on") : tr("off")));
	add_kv(d, "Services", sub_buf);
	(void)discd_up;

	if (d->n < DIAG_MAX_ROWS) {
		struct diag_row *r = &d->rows[d->n++];
		memset(r, 0, sizeof(*r));
		r->kind = DR_WARNINGS;
		snprintf(r->text, sizeof(r->text), "%s", tr("Recent warnings"));
		snprintf(r->sub, sizeof(r->sub), tr("%d recent"), d->warn_count);
		r->dim = d->warn_count == 0;
	}
}

static void build_fallback(struct diag_scr *d)
{
	struct sysinfo si = { 0 };
	struct utsname u;
	struct statvfs vs;
	char sub_buf[160], up_buf[64];

	sysinfo(&si);
	d->warn_count = 0;
	d->warn_buf[0] = '\0';

	add_header(d, "Battery & Thermal");
	if (app.bat.valid) {
		snprintf(sub_buf, sizeof(sub_buf), "%d%% · %.2f V · %+d mA",
			 app.bat.cap, app.bat.mv / 1000.0, app.bat.ma);
		add_kv(d, "Charge", sub_buf);
		snprintf(sub_buf, sizeof(sub_buf), "%.1f °C · %s",
			 app.bat.temp / 10.0, app.bat.state[0] ? app.bat.state : "?");
		add_kv(d, "Thermal", sub_buf);
	} else {
		add_kv(d, "Battery", tr("Unavailable"));
	}

	add_header(d, "Memory");
	{
		unsigned long long total_kb = ((unsigned long long)si.totalram * si.mem_unit) >> 10;
		unsigned long long free_kb = ((unsigned long long)(si.freeram + si.bufferram) * si.mem_unit) >> 10;
		char f_str[24], t_str[24];
		fmt_kb(f_str, sizeof(f_str), free_kb);
		fmt_kb(t_str, sizeof(t_str), total_kb);
		snprintf(sub_buf, sizeof(sub_buf), tr("%s free of %s"), f_str, t_str);
		add_kv(d, "RAM", sub_buf);
	}

	add_header(d, "Storage");
	if (statvfs(disc_data_path("."), &vs) == 0 && vs.f_blocks > 0) {
		char f_str[24], t_str[24];
		fmt_kb(f_str, sizeof(f_str), ((unsigned long long)vs.f_bavail * vs.f_frsize) >> 10);
		fmt_kb(t_str, sizeof(t_str), ((unsigned long long)vs.f_blocks * vs.f_frsize) >> 10);
		snprintf(sub_buf, sizeof(sub_buf), tr("%s free of %s"), f_str, t_str);
	} else {
		snprintf(sub_buf, sizeof(sub_buf), "%s", tr("Unavailable"));
	}
	add_kv(d, "Internal (/usr/data)", sub_buf);

	if (!card_present()) {
		snprintf(sub_buf, sizeof(sub_buf), "%s", tr("No card"));
	} else if (statvfs(disc_music_root(), &vs) == 0 && vs.f_blocks > 0) {
		char f_str[24], t_str[24];
		fmt_kb(f_str, sizeof(f_str), ((unsigned long long)vs.f_bavail * vs.f_frsize) >> 10);
		fmt_kb(t_str, sizeof(t_str), ((unsigned long long)vs.f_blocks * vs.f_frsize) >> 10);
		snprintf(sub_buf, sizeof(sub_buf), tr("%s free of %s"), f_str, t_str);
	} else {
		snprintf(sub_buf, sizeof(sub_buf), "%s", tr("Unavailable"));
	}
	add_kv(d, "SD card", sub_buf);

	add_header(d, "Services & Uptime");
	fmt_uptime(up_buf, sizeof(up_buf), si.uptime);
	snprintf(sub_buf, sizeof(sub_buf), "%s · %s", up_buf, uname(&u) == 0 ? u.release : "?");
	add_kv(d, "Uptime", sub_buf);
	snprintf(sub_buf, sizeof(sub_buf), "discsys %s · MPD %s · Wi-Fi %s",
		 tr("down"),
		 app.mpd.connected ? tr("up") : tr("down"),
		 app.sys.wifi_connected ? tr("up") : tr("down"));
	add_kv(d, "Services", sub_buf);
}

static void build(struct diag_scr *d)
{
	char reply[8192];

	d->n = 0;
	if (disc_request(DISCSYS_SOCK, "diag\n", reply, sizeof(reply), 1000) == 0 && reply[0])
		build_from_discsys(d, reply);
	else
		build_fallback(d);

	add_header(d, "Bug Report");
	if (d->n < DIAG_MAX_ROWS) {
		struct diag_row *r = &d->rows[d->n++];
		memset(r, 0, sizeof(*r));
		r->kind = DR_EXPORT;
		snprintf(r->text, sizeof(r->text), "%s", tr("Export bug report"));
		snprintf(r->sub, sizeof(r->sub), "%s",
			 d->export_sub[0] ? d->export_sub : tr("Secret-free snapshot to SD"));
		r->accent = true;
	}
}

static void refresh(struct diag_scr *d)
{
	build(d);
	vlist_reload(d->list);
	style_rows(d->list);
}

static void sync_timer(struct diag_scr *d)
{
	bool visible = app.sys.screen_on && lv_screen_active() == d->scr;

	if (!d->timer)
		return;
	if (visible)
		lv_timer_resume(d->timer);
	else
		lv_timer_pause(d->timer);
}

static void do_export(struct diag_scr *d)
{
	char reply[1024], name[80] = "", err_msg[128] = "", outcome[16] = "";
	char *save = NULL;

	if (disc_request(DISCSYS_SOCK, "diag export\n", reply, sizeof(reply), 3000) < 0) {
		snprintf(d->export_sub, sizeof(d->export_sub), "%s", tr("System service not running"));
		ui_toast(d->export_sub);
		refresh(d);
		return;
	}

	for (char *ln = strtok_r(reply, "\n", &save); ln; ln = strtok_r(NULL, "\n", &save)) {
		if (!strncmp(ln, "= export ", 9))
			kv_get(ln + 2, "name", name, sizeof(name));
		else if (!strncmp(ln, "ok", 2))
			kv_get(ln, "outcome", outcome, sizeof(outcome));
		else if (!strncmp(ln, "err", 3)) {
			kv_get(ln, "msg", err_msg, sizeof(err_msg));
			kv_get(ln, "outcome", outcome, sizeof(outcome));
		}
	}

	if (name[0] && (!strcmp(outcome, "DONE") || !strcmp(outcome, "PARTIAL") || !outcome[0])) {
		snprintf(d->export_sub, sizeof(d->export_sub), tr("Saved: %s"), name);
	} else {
		snprintf(d->export_sub, sizeof(d->export_sub), "%s",
			 err_msg[0] ? err_msg : tr("Export failed"));
	}
	ui_toast(d->export_sub);
	refresh(d);
}

static int count(void *ctx)
{
	return ((struct diag_scr *)ctx)->n;
}

static void row(void *ctx, int idx, struct vrow *r)
{
	struct diag_row *s = &((struct diag_scr *)ctx)->rows[idx];

	if (s->kind == DR_HEADER) {
		r->header = true;
		snprintf(r->text, sizeof(r->text), "%s", s->text);
		return;
	}
	snprintf(r->text, sizeof(r->text), "%s", s->text);
	snprintf(r->sub, sizeof(r->sub), "%s", s->sub);
	r->dim = s->dim;
	r->accent_tint = s->accent;
	if (s->kind == DR_EXPORT || (s->kind == DR_WARNINGS && ((struct diag_scr *)ctx)->warn_count > 0))
		r->icon = LV_SYMBOL_RIGHT;
}

static void click(void *ctx, int idx)
{
	struct diag_scr *d = ctx;
	struct diag_row *s = &d->rows[idx];

	if (s->kind == DR_EXPORT)
		do_export(d);
	else if (s->kind == DR_WARNINGS)
		ui_info(tr("Recent warnings"),
			d->warn_count > 0 ? d->warn_buf : tr("No recent warnings"));
}

static const struct vlist_ops ops = { .count = count, .row = row, .click = click };

static void timer_cb(lv_timer_t *t)
{
	struct diag_scr *d = lv_timer_get_user_data(t);

	if (!app.sys.screen_on || lv_screen_active() != d->scr) {
		lv_timer_pause(t);
		return;
	}
	refresh(d);
}

static void on_event(uint32_t evs, void *ctx)
{
	struct diag_scr *d = ctx;

	if (evs & EV_SYS)
		sync_timer(d);
	if (app.sys.screen_on && lv_screen_active() == d->scr)
		refresh(d);
}

static void on_scr_life(lv_event_t *e)
{
	struct diag_scr *d = lv_event_get_user_data(e);

	if (lv_event_get_code(e) == LV_EVENT_SCREEN_UNLOADED) {
		if (d->timer)
			lv_timer_pause(d->timer);
	} else {
		sync_timer(d);
		if (app.sys.screen_on)
			refresh(d);
	}
}

static void on_delete(lv_event_t *e)
{
	struct diag_scr *d = lv_event_get_user_data(e);

	if (d->timer)
		lv_timer_delete(d->timer);
	free(d);
}

static lv_obj_t *create(void *arg)
{
	struct diag_scr *d = calloc(1, sizeof(*d));

	(void)arg;
	d->scr = ui_screen(tr("Diagnostics"), NULL);
	lv_obj_set_user_data(d->scr, d);
	d->list = vlist_create(d->scr, &ops, d);
	lv_obj_set_size(d->list, SCR_W, SCR_H - CONTENT_Y);
	lv_obj_set_pos(d->list, 0, CONTENT_Y);
	attach_opensky(d->list);
	d->timer = lv_timer_create(timer_cb, 2000, d);
	refresh(d);
	sync_timer(d);
	app_listen(d->scr, EV_SYS | EV_BAT | EV_MOUNT, on_event, d);
	lv_obj_add_event_cb(d->scr, on_scr_life, LV_EVENT_SCREEN_LOADED, d);
	lv_obj_add_event_cb(d->scr, on_scr_life, LV_EVENT_SCREEN_UNLOADED, d);
	lv_obj_add_event_cb(d->scr, on_delete, LV_EVENT_DELETE, d);
	return d->scr;
}

const struct screen_ops scr_diag = { .name = "diagnostics", .create = create };
