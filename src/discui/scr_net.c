#include "ui.h"
#include "lang.h"

#include <disc/conn.h>
#include <disc/kv.h>
#include <disc/settings.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REPLY 24576
#define MAX_ITEMS 64

static char *request(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static char *request(const char *fmt, ...)
{
	char cmd[512], *reply = malloc(REPLY);
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(cmd, sizeof(cmd) - 1, fmt, ap);
	va_end(ap);
	strcat(cmd, "\n");
	if (!reply || disc_request(DISCSYS_SOCK, cmd, reply, REPLY, 5000) < 0) {
		free(reply);
		return NULL;
	}
	return reply;
}

static bool reply_ok(const char *r, char *err, size_t len)
{
	const char *last = r, *p;

	for (p = r; (p = strchr(p, '\n')) && p[1]; p++)
		last = p + 1;
	if (!strncmp(last, "ok", 2))
		return true;
	kv_get(last, "msg", err, len);
	return false;
}

static void send_simple(const char *cmd)
{
	char *r = request("%s", cmd), err[160] = "";

	if (!r) {
		ui_toast("System service not running");
		return;
	}
	if (!reply_ok(r, err, sizeof(err)))
		ui_toast(err);
	free(r);
}

static void enc(char *out, size_t len, const char *key, const char *val)
{
	struct kvbuf b;

	kv_init(&b);
	kv_str(&b, key, val);
	snprintf(out, len, "%s", b.s ? b.s : "");
	kv_free(&b);
}

struct net_kv {
	const char *key;
	const char *val;
};

static void net_open_info_card(const char *title, const char *hero, const char *badge, bool badge_on,
			       const struct net_kv *rows, size_t n_rows)
{
	lv_obj_t *m, *box = NULL, *hdr, *h_lbl, *pill, *p_lbl;
	bool dark = ui_theme_is_dark();
	uint32_t n;

	ui_info(title, "");
	m = ui_modal_top(NULL, NULL);
	if (!m)
		return;
	n = lv_obj_get_child_count(m);
	for (uint32_t i = 0; i < n; i++) {
		lv_obj_t *c = lv_obj_get_child(m, i);
		if (lv_obj_get_scroll_dir(c) == LV_DIR_VER) {
			box = c;
			break;
		}
	}
	if (!box)
		return;

	lv_obj_clean(box);
	lv_obj_set_size(box, 260, 244);
	lv_obj_align(box, LV_ALIGN_TOP_MID, 0, CONTENT_Y);
	lv_obj_set_style_bg_color(box, dark ? ui_color_sky_frame() : ui_color_surface(), 0);
	lv_obj_set_style_bg_opa(box, dark ? 36 : LV_OPA_70, 0);
	lv_obj_set_style_radius(box, 22, 0);
	lv_obj_set_style_border_width(box, 1, 0);
	lv_obj_set_style_border_color(box, dark ? ui_color_sky_frame() : ui_color_border(), 0);
	lv_obj_set_style_border_opa(box, dark ? LV_OPA_20 : LV_OPA_50, 0);
	lv_obj_set_style_shadow_width(box, 0, 0);
	lv_obj_set_style_pad_hor(box, 16, 0);
	lv_obj_set_style_pad_top(box, 14, 0);
	lv_obj_set_style_pad_bottom(box, 14, 0);
	lv_obj_set_style_pad_row(box, 0, 0);
	lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_scroll_dir(box, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);

	hdr = lv_obj_create(box);
	lv_obj_remove_style_all(hdr);
	lv_obj_set_size(hdr, LV_PCT(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_bottom(hdr, 10, 0);
	lv_obj_set_style_pad_row(hdr, 6, 0);
	lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);
	lv_obj_set_style_border_width(hdr, 1, 0);
	lv_obj_set_style_border_color(hdr, dark ? ui_color_sky_frame() : ui_color_border(), 0);
	lv_obj_set_style_border_opa(hdr, dark ? 44 : LV_OPA_40, 0);
	lv_obj_set_scrollable(hdr, false);
	lv_obj_set_clickable(hdr, false);

	h_lbl = ui_label(hdr, app.font.m, hero && hero[0] ? hero : "—");
	lv_obj_set_width(h_lbl, 224);
	lv_label_set_long_mode(h_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_align(h_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(h_lbl, ui_color_text(), 0);

	if (badge && badge[0]) {
		pill = lv_obj_create(hdr);
		lv_obj_remove_style_all(pill);
		lv_obj_set_size(pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
		lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_color(pill,
					  badge_on ? (dark ? ui_color_sky_frame() : ui_color_accent_soft())
						   : (dark ? ui_color_sky_frame() : ui_color_raised()),
					  0);
		lv_obj_set_style_bg_opa(pill, badge_on ? (dark ? 52 : LV_OPA_COVER) : (dark ? 28 : LV_OPA_80), 0);
		lv_obj_set_style_border_width(pill, 1, 0);
		lv_obj_set_style_border_color(pill, badge_on ? app.accent : (dark ? ui_color_sky_frame() : ui_color_border()), 0);
		lv_obj_set_style_border_opa(pill, badge_on ? (dark ? LV_OPA_70 : LV_OPA_60) : (dark ? 36 : LV_OPA_40), 0);
		lv_obj_set_style_pad_hor(pill, 10, 0);
		lv_obj_set_style_pad_ver(pill, 2, 0);
		lv_obj_set_scrollable(pill, false);
		lv_obj_set_clickable(pill, false);

		p_lbl = ui_label(pill, app.font.s, badge);
		lv_obj_set_style_text_color(p_lbl, badge_on ? app.accent : ui_color_text(), 0);
		if (!badge_on)
			lv_obj_set_style_text_opa(p_lbl, dark ? 190 : 170, 0);
	}

	for (size_t i = 0; i < n_rows; i++) {
		lv_obj_t *row = lv_obj_create(box), *kl, *vl;

		lv_obj_remove_style_all(row);
		lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
		lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
		lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
		lv_obj_set_style_pad_ver(row, 8, 0);
		lv_obj_set_style_pad_column(row, 10, 0);
		if (i + 1 < n_rows) {
			lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
			lv_obj_set_style_border_width(row, 1, 0);
			lv_obj_set_style_border_color(row, dark ? ui_color_sky_frame() : ui_color_border(), 0);
			lv_obj_set_style_border_opa(row, dark ? 28 : LV_OPA_30, 0);
		}
		lv_obj_set_scrollable(row, false);
		lv_obj_set_clickable(row, false);

		kl = ui_label(row, app.font.s, rows[i].key);
		lv_obj_set_style_text_color(kl, ui_color_text(), 0);
		lv_obj_set_style_text_opa(kl, dark ? 168 : 155, 0);
		lv_obj_set_flex_grow(kl, 0);

		vl = ui_label(row, app.font.s, rows[i].val && rows[i].val[0] ? rows[i].val : "—");
		lv_obj_set_flex_grow(vl, 1);
		lv_label_set_long_mode(vl, LV_LABEL_LONG_MODE_WRAP);
		lv_obj_set_style_text_align(vl, LV_TEXT_ALIGN_RIGHT, 0);
		lv_obj_set_style_text_color(vl, ui_color_text(), 0);
	}
}

static void net_list_style_rows(lv_obj_t *list, bool header_on)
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
			lv_obj_set_style_bg_color(obj, dark ? ui_color_sky_frame() : (header_on ? ui_color_accent_soft() : ui_color_surface()), 0);
			lv_obj_set_style_bg_opa(obj, dark ? (header_on ? 44 : 28) : LV_OPA_80, 0);
			lv_obj_set_style_radius(obj, 18, 0);
			lv_obj_set_style_border_width(obj, 1, 0);
			lv_obj_set_style_border_color(obj, header_on ? app.accent : (dark ? ui_color_sky_frame() : ui_color_border()), 0);
			lv_obj_set_style_border_opa(obj, header_on ? (dark ? LV_OPA_70 : LV_OPA_60) : (dark ? LV_OPA_30 : LV_OPA_50), 0);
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

static void net_list_attach_opensky(lv_obj_t *list, lv_event_cb_t cb, void *ctx)
{
	uint32_t n;

	if (!ui_theme_is_opensky() || !list)
		return;
	n = lv_obj_get_child_count(list);
	for (uint32_t i = 0; i < n; i++) {
		lv_obj_t *c = lv_obj_get_child(list, i);
		if (lv_obj_get_scroll_dir(c) == LV_DIR_VER) {
			lv_obj_add_event_cb(c, cb, LV_EVENT_SCROLL, ctx);
			break;
		}
	}
}

struct net {
	char ssid[128];
	int signal;
	bool secure, known, current, failed;
};

struct wifi {
	lv_obj_t *scr, *list;
	lv_timer_t *timer;
	struct net v[MAX_ITEMS];
	int n;
	char status[1024], pending[128];
	bool running, hidden;
	int target;
};

static void wifi_load(struct wifi *w)
{
	char *r = request("wifi status"), *line, *save = NULL;

	w->running = false;
	w->status[0] = 0;
	if (r) {
		line = strtok_r(r, "\n", &save);
		if (line && line[0] == '=') {
			snprintf(w->status, sizeof(w->status), "%s", line);
			w->running = kv_get_int(line, "running", 0);
		}
		free(r);
	}
	w->n = 0;
	if (!w->running)
		return;
	r = request("wifi list");
	save = NULL;
	for (line = r ? strtok_r(r, "\n", &save) : NULL; line && w->n < MAX_ITEMS; line = strtok_r(NULL, "\n", &save)) {
		if (line[0] != '=')
			continue;
		struct net *x = &w->v[w->n++];
		kv_get(line, "ssid", x->ssid, sizeof(x->ssid));
		x->signal = kv_get_int(line, "signal", -200);
		x->secure = kv_get_int(line, "secure", 0);
		x->known = kv_get_int(line, "known", 0);
		x->current = kv_get_int(line, "current", 0);
		x->failed = kv_get_int(line, "failed", 0);
	}
	free(r);
}

static int wifi_count(void *ctx)
{
	struct wifi *w = ctx;
	return 1 + w->n;
}

static void wifi_row(void *ctx, int idx, struct vrow *r)
{
	struct wifi *w = ctx;
	char ssid[128], state[32], ip[32];

	if (idx == 0) {
		bool on = set_get_bool("wifi.enabled") && w->running;
		r->header = true;
		if (!on) {
			snprintf(r->text, sizeof(r->text), "%s", tr("Wi-Fi is off"));
			snprintf(r->sub, sizeof(r->sub), "%s", tr("Tap to turn on"));
			return;
		}
		kv_get(w->status, "ssid", ssid, sizeof(ssid));
		kv_get(w->status, "wpa_state", state, sizeof(state));
		kv_get(w->status, "ip", ip, sizeof(ip));
		if (!strcmp(state, "COMPLETED")) {
			snprintf(r->text, sizeof(r->text), "%s", ssid);
			snprintf(r->sub, sizeof(r->sub), tr("%s · tap for details"), ip[0] ? ip : tr("getting address…"));
		} else {
			bool busy = strstr(state, "ASSOC") || strstr(state, "HANDSHAKE") || !strcmp(state, "AUTHENTICATING");
			snprintf(r->text, sizeof(r->text), "%s", tr(busy ? "Connecting…" : "Not connected"));
			snprintf(r->sub, sizeof(r->sub), "%s", tr("Tap a network to connect"));
		}
		return;
	}
	struct net *x = &w->v[idx - 1];
	r->icon = LV_SYMBOL_WIFI;
	snprintf(r->text, sizeof(r->text), "%s", x->ssid);
	r->active = x->current;
	if (ui_theme_is_opensky()) {
		r->icon_tint = true;
		r->icon_color = r->active ? app.accent : ui_color_text();
	}
	if (x->failed)
		snprintf(r->sub, sizeof(r->sub), "%s", tr("Couldn't connect · wrong password?"));
	else if (x->signal > -200)
		snprintf(r->sub, sizeof(r->sub), tr("%s · %d dBm"), tr(x->current ? "Connected" : x->known ? "Saved" : x->secure ? "Secured" : "Open"),
			 x->signal);
	else
		snprintf(r->sub, sizeof(r->sub), "%s", tr("Saved · not in range"));
}

static void wifi_details(struct wifi *w)
{
	static const char *const keys[] = { "ssid", "wpa_state", "bssid", "freq", "rssi", "speed", "key_mgmt", "ip", "gw", "dns",
					    "address", "host" };
	static const char *const labels[] = { "SSID", "State", "BSSID", "Frequency (MHz)", "Signal (dBm)", "Link (Mbit/s)", "Security",
					      "IP", "Gateway", "DNS", "MAC", "Hostname" };
	char buf[1600] = "", v[160];

	if (ui_theme_is_opensky()) {
		char vals[12][160], ssid[128] = "", state[32] = "";
		struct net_kv rows[12];
		bool connected;

		for (size_t i = 0; i < 12; i++) {
			kv_get(w->status, keys[i], vals[i], sizeof(vals[i]));
			rows[i] = (struct net_kv){ tr(labels[i]), vals[i][0] ? vals[i] : "—" };
		}
		kv_get(w->status, "ssid", ssid, sizeof(ssid));
		kv_get(w->status, "wpa_state", state, sizeof(state));
		connected = !strcmp(state, "COMPLETED");
		net_open_info_card(tr("Wi-Fi status"),
				   ssid[0] ? ssid : tr("Not connected"),
				   connected ? tr("Connected") : state[0] ? state : tr("Wi-Fi is off"),
				   connected, rows, 12);
		return;
	}
	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
		kv_get(w->status, keys[i], v, sizeof(v));
		snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf), "%s: %s\n", tr(labels[i]), v[0] ? v : "—");
	}
	ui_info(tr("Wi-Fi status"), buf);
}

static void wifi_style_rows(struct wifi *w)
{
	net_list_style_rows(w->list, set_get_bool("wifi.enabled") && w->running);
}

static void wifi_list_scroll(lv_event_t *e)
{
	wifi_style_rows(lv_event_get_user_data(e));
}

static void wifi_refresh(struct wifi *w)
{
	wifi_load(w);
	vlist_reload(w->list);
	wifi_style_rows(w);
}

static void wifi_connect(struct wifi *w, const char *ssid, const char *pass, bool hidden)
{
	char a[300], b[300], *r, err[160] = "";

	enc(a, sizeof(a), "ssid", ssid);
	enc(b, sizeof(b), "pass", pass ? pass : "");
	r = request("wifi connect %s %s hidden=%d", a, b, hidden);
	if (!r) {
		ui_toast("System service not running");
		return;
	}
	if (reply_ok(r, err, sizeof(err)))
		ui_toast("Connecting…");
	else
		ui_toast(err);
	free(r);
	wifi_refresh(w);
}

static void password_entered(const char *text, void *ctx)
{
	struct wifi *w = ctx;

	wifi_connect(w, w->pending, text, w->hidden);
}

static void ask_password(struct wifi *w, const char *ssid, bool hidden)
{
	char title[200];

	snprintf(w->pending, sizeof(w->pending), "%s", ssid);
	w->hidden = hidden;
	snprintf(title, sizeof(title), tr(hidden ? "Password (empty if open)" : "Password: %s"), ssid);
	ui_text_input(title, "", false, password_entered, w);
}

static void hidden_entered(const char *text, void *ctx)
{
	if (*text)
		ask_password(ctx, text, true);
}

static void wifi_click(void *ctx, int idx)
{
	struct wifi *w = ctx;

	if (idx == 0) {
		if (!set_get_bool("wifi.enabled") || !w->running)
			sysc_set("wifi.enabled", "1");
		else
			wifi_details(w);
		return;
	}
	struct net *x = &w->v[idx - 1];
	if (x->current) {
		wifi_details(w);
		return;
	}
	w->target = idx - 1;
	if ((x->known && !x->failed) || !x->secure)
		wifi_connect(w, x->ssid, NULL, false);
	else
		ask_password(w, x->ssid, false);
}

static void wifi_forget(void *ctx)
{
	struct wifi *w = ctx;
	char a[300], cmd[320];

	if (w->target < 0 || w->target >= w->n)
		return;
	enc(a, sizeof(a), "ssid", w->v[w->target].ssid);
	snprintf(cmd, sizeof(cmd), "wifi forget %s", a);
	send_simple(cmd);
	wifi_refresh(w);
}

enum { W_CONNECT, W_PASSWORD, W_FORGET, W_DETAILS };

static int wifi_actions(const struct net *x, int *act, const char **items)
{
	int n = 0;

	act[n] = x->current ? W_DETAILS : W_CONNECT;
	items[n++] = tr(x->current ? "Status details" : "Connect");
	if (x->secure || x->known) {
		act[n] = W_PASSWORD;
		items[n++] = tr(x->known ? "Change password…" : "Connect with password…");
	}
	if (x->known) {
		act[n] = W_FORGET;
		items[n++] = tr("Forget");
	}
	return n;
}

static void wifi_item_picked(int choice, void *ctx)
{
	struct wifi *w = ctx;
	const char *items[4];
	int act[4];

	if (w->target < 0 || w->target >= w->n || choice < 0 || choice >= wifi_actions(&w->v[w->target], act, items))
		return;
	switch (act[choice]) {
	case W_CONNECT:
		wifi_connect(w, w->v[w->target].ssid, NULL, false);
		break;
	case W_PASSWORD:
		ask_password(w, w->v[w->target].ssid, false);
		break;
	case W_FORGET:
		ui_confirm("Forget this network?", "Forget", wifi_forget, w);
		break;
	case W_DETAILS:
		wifi_details(w);
		break;
	}
}

static void wifi_hold(void *ctx, int idx)
{
	struct wifi *w = ctx;
	const char *items[4];
	int act[4];

	if (idx == 0)
		return;
	w->target = idx - 1;
	ui_menu(w->v[idx - 1].ssid, items, wifi_actions(&w->v[idx - 1], act, items), wifi_item_picked, w);
}

static const struct vlist_ops wifi_ops = { .count = wifi_count, .row = wifi_row, .click = wifi_click, .hold = wifi_hold };

static void wifi_title_picked(int idx, void *ctx)
{
	struct wifi *w = ctx;

	if (idx == 0) {
		send_simple("wifi scan");
		ui_toast("Scanning…");
	} else if (idx == 1) {
		sysc_set("wifi.enabled", set_get_bool("wifi.enabled") ? "0" : "1");
	} else if (idx == 2) {
		ui_text_input(tr("Network name"), "", false, hidden_entered, w);
	} else if (idx == 3) {
		wifi_details(w);
	}
}

static void wifi_title(lv_event_t *e)
{
	const char *items[] = { "Scan now", set_get_bool("wifi.enabled") ? "Turn Wi-Fi off" : "Turn Wi-Fi on", "Add hidden network…",
				"Status details" };
	for (int i = 0; i < 4; i++) items[i] = tr(items[i]);
	ui_menu(tr("Wi-Fi"), items, 4, wifi_title_picked, lv_event_get_user_data(e));
}

static void wifi_tick(lv_timer_t *t)
{
	struct wifi *w = lv_timer_get_user_data(t);

	if (app.sys.screen_on && lv_screen_active() == w->scr && !ui_modal_active())
		wifi_refresh(w);
}

static void wifi_settings(uint32_t evs, void *ctx)
{
	(void)evs;
	wifi_refresh(ctx);
}

static void wifi_delete(lv_event_t *e)
{
	struct wifi *w = lv_event_get_user_data(e);

	lv_timer_delete(w->timer);
	free(w);
}

static lv_obj_t *wifi_create(void *arg)
{
	struct wifi *w = calloc(1, sizeof(*w));
	lv_obj_t *title;
	char *r;

	(void)arg;
	w->target = -1;
	w->scr = ui_screen(tr("Wi-Fi"), &title);
	lv_obj_set_clickable(title, true);
	lv_obj_set_ext_click_area(title, 12);
	lv_obj_add_event_cb(title, wifi_title, LV_EVENT_CLICKED, w);
	w->list = vlist_create(w->scr, &wifi_ops, w);
	lv_obj_set_size(w->list, SCR_W, SCR_H - CONTENT_Y);
	lv_obj_set_pos(w->list, 0, CONTENT_Y);
	net_list_attach_opensky(w->list, wifi_list_scroll, w);
	if ((r = request("wifi scan")))
		free(r);
	wifi_load(w);
	vlist_reload(w->list);
	wifi_style_rows(w);
	w->timer = lv_timer_create(wifi_tick, 3000, w);
	app_listen(w->scr, EV_SETTINGS, wifi_settings, w);
	lv_obj_add_event_cb(w->scr, wifi_delete, LV_EVENT_DELETE, w);
	return w->scr;
}

const struct screen_ops scr_wifi = { .name = "wifi", .create = wifi_create };

struct dev {
	char mac[24], name[128], codec[16], codec_pref[16], codecs[64], absvol[16];
	bool paired, connected, audio;
	int rssi, battery;
};

enum bt_act { BT_CONNECT, BT_CODEC, BT_FORGET, BT_DETAILS };

static const char *const codecs[] = { "LDAC", "aptX-HD", "aptX", "AAC", "Opus", "SBC" };
#define NCODECS (sizeof(codecs) / sizeof(codecs[0]))

struct bt {
	lv_obj_t *scr, *list;
	lv_timer_t *timer;
	struct dev v[MAX_ITEMS];
	int n;
	bool present, powered, discovering;
	char address[24];
	int target;
	enum bt_act acts[4];
	const char *codec_opts[1 + NCODECS];
};

static const char *codec_label(const char *c)
{
	return !strcmp(c, "aptX-HD") ? "aptX HD" : !strcmp(c, "auto") ? tr("Best available") : c;
}

static void bt_load(struct bt *b)
{
	char *r = request("bt list"), *line, *save = NULL, kind[16];

	b->n = 0;
	b->present = false;
	for (line = r ? strtok_r(r, "\n", &save) : NULL; line; line = strtok_r(NULL, "\n", &save)) {
		if (line[0] != '=')
			continue;
		kv_word(line, 1, kind, sizeof(kind));
		if (!strcmp(kind, "adapter")) {
			b->present = kv_get_int(line, "present", 0);
			b->powered = kv_get_int(line, "powered", 0);
			b->discovering = kv_get_int(line, "discovering", 0);
			kv_get(line, "address", b->address, sizeof(b->address));
		} else if (!strcmp(kind, "device") && b->n < MAX_ITEMS) {
			struct dev *d = &b->v[b->n++];
			kv_get(line, "mac", d->mac, sizeof(d->mac));
			kv_get(line, "name", d->name, sizeof(d->name));
			d->paired = kv_get_int(line, "paired", 0);
			d->connected = kv_get_int(line, "connected", 0);
			d->audio = kv_get_int(line, "audio", 0);
			d->rssi = kv_get_int(line, "rssi", 0);
			d->battery = kv_get_int(line, "battery", -1);
			kv_get(line, "codec", d->codec, sizeof(d->codec));
			if (!kv_get(line, "codec_pref", d->codec_pref, sizeof(d->codec_pref)))
				snprintf(d->codec_pref, sizeof(d->codec_pref), "auto");
			kv_get(line, "codecs", d->codecs, sizeof(d->codecs));
			if (!kv_get(line, "absvol", d->absvol, sizeof(d->absvol)))
				snprintf(d->absvol, sizeof(d->absvol), "—");
		}
	}
	free(r);
}

static int bt_rank(const struct dev *d)
{
	return d->connected ? 0 : d->paired ? 1 : 2;
}

static int cmp_dev(const void *x, const void *y)
{
	const struct dev *a = x, *b = y;

	if (bt_rank(a) != bt_rank(b))
		return bt_rank(a) - bt_rank(b);
	return strcmp(a->name, b->name);
}

static void bt_style_rows(struct bt *b)
{
	net_list_style_rows(b->list, set_get_bool("bt.enabled") && b->present);
}

static void bt_list_scroll(lv_event_t *e)
{
	bt_style_rows(lv_event_get_user_data(e));
}

static void bt_refresh(struct bt *b)
{
	bt_load(b);
	qsort(b->v, b->n, sizeof(b->v[0]), cmp_dev);
	vlist_reload(b->list);
	bt_style_rows(b);
}

static int bt_count(void *ctx)
{
	return 1 + ((struct bt *)ctx)->n;
}

static void bt_row(void *ctx, int idx, struct vrow *r)
{
	struct bt *b = ctx;

	if (idx == 0) {
		bool on = set_get_bool("bt.enabled") && b->present;
		r->header = true;
		if (!on) {
			snprintf(r->text, sizeof(r->text), "%s", tr("Bluetooth is off"));
			snprintf(r->sub, sizeof(r->sub), "%s", tr("Tap to turn on"));
		} else {
			snprintf(r->text, sizeof(r->text), "%s", tr(b->discovering ? "Searching…" : "Bluetooth on"));
			snprintf(r->sub, sizeof(r->sub), "%s", tr("Tap to search for devices"));
		}
		return;
	}
	struct dev *d = &b->v[idx - 1];
	r->icon = LV_SYMBOL_BLUETOOTH;
	r->active = d->connected;
	if (ui_theme_is_opensky()) {
		r->icon_tint = true;
		r->icon_color = r->active ? app.accent : ui_color_text();
	}
	snprintf(r->text, sizeof(r->text), "%s", d->name);
	if (d->connected) {
		char bat[24] = "";
		if (d->battery >= 0)
			snprintf(bat, sizeof(bat), " · battery %d%%", d->battery);
		snprintf(r->sub, sizeof(r->sub), tr("Connected%s%s%s"), d->codec[0] ? " · " : "", codec_label(d->codec), bat);
	} else if (d->paired)
		snprintf(r->sub, sizeof(r->sub), "%s", tr("Paired · tap to connect"));
	else
		snprintf(r->sub, sizeof(r->sub), "%s", tr("Tap to pair"));
	if (!d->connected && d->rssi)
		snprintf(r->right, sizeof(r->right), "%d", d->rssi);
}

static void bt_do(struct bt *b, const char *verb)
{
	char cmd[96];

	if (b->target < 0 || b->target >= b->n)
		return;
	snprintf(cmd, sizeof(cmd), "bt %s %s", verb, b->v[b->target].mac);
	send_simple(cmd);
	bt_refresh(b);
}

static void bt_forget(void *ctx)
{
	bt_do(ctx, "forget");
}

static void bt_details(struct bt *b)
{
	struct dev *d = &b->v[b->target];
	char buf[700], bat[32], rssi[16] = "—";
	snprintf(bat, sizeof(bat), "%s", tr("unknown"));

	if (d->battery >= 0)
		snprintf(bat, sizeof(bat), "%d %%", d->battery);
	if (d->rssi)
		snprintf(rssi, sizeof(rssi), "%d dBm", d->rssi);
	if (ui_theme_is_opensky()) {
		struct net_kv rows[9] = {
			{ tr("Address"), d->mac },
			{ tr("Paired"), tr(d->paired ? "yes" : "no") },
			{ tr("Connected"), tr(d->connected ? "yes" : "no") },
			{ tr("Audio output"), tr(d->audio ? "yes" : "no") },
			{ tr("Codec"), d->codec[0] ? codec_label(d->codec) : "—" },
			{ tr("Codec setting"), codec_label(d->codec_pref) },
			{ tr("Absolute volume"), d->absvol },
			{ tr("Battery"), bat },
			{ tr("Signal"), rssi },
		};
		net_open_info_card(tr("Device"), d->name,
				   d->connected ? tr("Connected") : d->paired ? tr("Paired") : tr("Not paired"),
				   d->connected, rows, 9);
		return;
	}
	snprintf(buf, sizeof(buf),
		 tr("Name: %s\nAddress: %s\nPaired: %s\nConnected: %s\nAudio output: %s\nCodec: %s\nCodec setting: %s\nAbsolute volume: %s\nBattery: %s\nSignal: %s"),
		 d->name, d->mac, tr(d->paired ? "yes" : "no"), tr(d->connected ? "yes" : "no"), tr(d->audio ? "yes" : "no"),
		 d->codec[0] ? codec_label(d->codec) : "—", codec_label(d->codec_pref), d->absvol, bat, rssi);
	ui_info(tr("Device"), buf);
}

static bool codec_offered(const struct dev *d, const char *name)
{
	char list[sizeof(d->codecs) + 2], item[24];

	if (!d->connected || !d->codecs[0])
		return true;
	snprintf(list, sizeof(list), ",%s,", d->codecs);
	snprintf(item, sizeof(item), ",%s,", name);
	return strstr(list, item) != NULL;
}

static void bt_codec_picked(int choice, void *ctx)
{
	struct bt *b = ctx;
	struct dev *d;
	char cmd[96];

	if (b->target < 0 || b->target >= b->n)
		return;
	d = &b->v[b->target];
	snprintf(cmd, sizeof(cmd), "bt codec %s %s", d->mac, b->codec_opts[choice]);
	send_simple(cmd);
	if (!d->connected)
		ui_toast("Used at the next connection");
	bt_refresh(b);
}

static void bt_codec_menu(struct bt *b)
{
	struct dev *d = &b->v[b->target];
	const char *labels[1 + NCODECS];
	int n = 0, sel = 0;

	b->codec_opts[n++] = "auto";
	for (size_t i = 0; i < NCODECS; i++)
		if (codec_offered(d, codecs[i]))
			b->codec_opts[n++] = codecs[i];
	for (int i = 0; i < n; i++) {
		labels[i] = codec_label(b->codec_opts[i]);
		if (!strcmp(b->codec_opts[i], d->codec_pref))
			sel = i;
	}
	ui_pick(tr("Codec"), labels, n, sel, bt_codec_picked, b);
}

static void bt_item_picked(int choice, void *ctx)
{
	struct bt *b = ctx;
	struct dev *d;

	if (b->target < 0 || b->target >= b->n)
		return;
	d = &b->v[b->target];
	switch (b->acts[choice]) {
	case BT_CONNECT:
		bt_do(b, d->connected ? "disconnect" : d->paired ? "connect" : "pair");
		break;
	case BT_CODEC:
		bt_codec_menu(b);
		break;
	case BT_FORGET:
		ui_confirm("Forget this device?", "Forget", bt_forget, b);
		break;
	case BT_DETAILS:
		bt_details(b);
		break;
	}
}

static void bt_hold(void *ctx, int idx)
{
	struct bt *b = ctx;
	struct dev *d;
	const char *items[4];
	char codec[48];
	int n = 0;

	if (idx == 0)
		return;
	b->target = idx - 1;
	d = &b->v[b->target];
	b->acts[n] = BT_CONNECT;
	items[n++] = tr(d->connected ? "Disconnect" : d->paired ? "Connect" : "Pair and connect");
	if (d->paired && d->audio) {
		snprintf(codec, sizeof(codec), tr("Codec: %s"), codec_label(d->codec_pref));
		b->acts[n] = BT_CODEC;
		items[n++] = codec;
	}
	if (d->paired) {
		b->acts[n] = BT_FORGET;
		items[n++] = tr("Forget");
	}
	b->acts[n] = BT_DETAILS;
	items[n++] = tr("Details");
	ui_menu(d->name, items, n, bt_item_picked, b);
}

static void bt_click(void *ctx, int idx)
{
	struct bt *b = ctx;
	struct dev *d;

	if (idx == 0) {
		if (!set_get_bool("bt.enabled") || !b->present)
			sysc_set("bt.enabled", "1");
		else {
			send_simple("bt scan 20");
			ui_toast("Searching for 20 s…");
		}
		return;
	}
	b->target = idx - 1;
	d = &b->v[b->target];
	if (d->connected) {
		bt_hold(b, idx);
		return;
	}
	if (!d->paired)
		ui_toast("Pairing…");
	bt_do(b, d->paired ? "connect" : "pair");
}

static const struct vlist_ops bt_ops = { .count = bt_count, .row = bt_row, .click = bt_click, .hold = bt_hold };

static void bt_title_picked(int idx, void *ctx)
{
	(void)ctx;
	if (idx == 0) {
		send_simple("bt scan 20");
		ui_toast("Searching for 20 s…");
	} else {
		sysc_set("bt.enabled", set_get_bool("bt.enabled") ? "0" : "1");
	}
}

static void bt_title(lv_event_t *e)
{
	const char *items[] = { "Search for devices", set_get_bool("bt.enabled") ? "Turn Bluetooth off" : "Turn Bluetooth on" };
	for (int i = 0; i < 2; i++) items[i] = tr(items[i]);
	ui_menu(tr("Bluetooth"), items, 2, bt_title_picked, lv_event_get_user_data(e));
}

static void bt_tick(lv_timer_t *t)
{
	struct bt *b = lv_timer_get_user_data(t);

	if (app.sys.screen_on && lv_screen_active() == b->scr && !ui_modal_active())
		bt_refresh(b);
}

static void bt_settings(uint32_t evs, void *ctx)
{
	(void)evs;
	bt_refresh(ctx);
}

static void bt_delete(lv_event_t *e)
{
	struct bt *b = lv_event_get_user_data(e);

	lv_timer_delete(b->timer);
	free(b);
}

static lv_obj_t *bt_create(void *arg)
{
	struct bt *b = calloc(1, sizeof(*b));
	lv_obj_t *title;

	(void)arg;
	b->target = -1;
	b->scr = ui_screen(tr("Bluetooth"), &title);
	lv_obj_set_clickable(title, true);
	lv_obj_set_ext_click_area(title, 12);
	lv_obj_add_event_cb(title, bt_title, LV_EVENT_CLICKED, b);
	b->list = vlist_create(b->scr, &bt_ops, b);
	lv_obj_set_size(b->list, SCR_W, SCR_H - CONTENT_Y);
	lv_obj_set_pos(b->list, 0, CONTENT_Y);
	net_list_attach_opensky(b->list, bt_list_scroll, b);
	bt_refresh(b);
	b->timer = lv_timer_create(bt_tick, 2000, b);
	app_listen(b->scr, EV_SETTINGS, bt_settings, b);
	lv_obj_add_event_cb(b->scr, bt_delete, LV_EVENT_DELETE, b);
	return b->scr;
}

const struct screen_ops scr_bt = { .name = "bluetooth", .create = bt_create };
