#include "mpdc.h"
#include "gif_saver.h"
#include "scr_focus.h"
#include "scr_radio.h"
#include "scr_sanctuary.h"
#include "ui.h"
#include "lang.h"
#include "scr_desk.h"
#include "scr_ear_quiz.h"
#include "weather.h"

#include <disc/conn.h>
#include <disc/kv.h>
#include <disc/paths.h>
#include <disc/release.h>
#include <disc/settings.h>
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#ifndef SORANE_WEBDEMO
#include <ifaddrs.h>
#include <netinet/in.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#ifndef SORANE_WEBDEMO
#include <sys/statvfs.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#endif
#include <time.h>
#include <unistd.h>

#define ZONES disc_share_path("zones.tsv")
#define MAX_ROWS 96

struct page_def {
	const char *id, *title, *icon;
};

static const struct page_def pages[] = {
	{ "playback", "Playback", LV_SYMBOL_PLAY },     { "audio", "Audio", LV_SYMBOL_VOLUME_MAX },
	{ "display", "Display", LV_SYMBOL_IMAGE },      { "lock", "Lock screen", LV_SYMBOL_EYE_CLOSE },
	{ "buttons", "Buttons", LV_SYMBOL_KEYBOARD },   { "power", "Power", LV_SYMBOL_POWER },
	{ "battery", "Battery", LV_SYMBOL_BATTERY_3 },  { "library", "Library", LV_SYMBOL_DIRECTORY },
	{ "wifi", "Wi-Fi", LV_SYMBOL_WIFI },            { "bluetooth", "Bluetooth", LV_SYMBOL_BLUETOOTH },
	{ "time", "Time", LV_SYMBOL_BELL },             { "system", "System", LV_SYMBOL_SETTINGS },
	{ "tools", "Tools", LV_SYMBOL_SETTINGS },      { "about", "About", LV_SYMBOL_FILE },
};
#define N_PAGES (int)(sizeof(pages) / sizeof(pages[0]))

static const struct page_def opensky_pages[] = {
	{ "wifi", "Wi-Fi", LV_SYMBOL_WIFI },            { "bluetooth", "Bluetooth", LV_SYMBOL_BLUETOOTH },
	{ "audio", "Audio", LV_SYMBOL_VOLUME_MAX },     { "playback", "Playback", LV_SYMBOL_PLAY },
	{ "library", "Library", LV_SYMBOL_DIRECTORY },  { "display", "Display", LV_SYMBOL_IMAGE },
	{ "power", "Power & Battery", LV_SYMBOL_BATTERY_3 },
	{ "system", "System", LV_SYMBOL_SETTINGS },     { "tools", "Tools", LV_SYMBOL_SETTINGS },
	{ "about", "About", LV_SYMBOL_FILE },
};
#define N_OPENSKY_PAGES (int)(sizeof(opensky_pages) / sizeof(opensky_pages[0]))

static const struct page_def *active_pages(int *n)
{
	if (ui_theme_is_opensky()) {
		*n = N_OPENSKY_PAGES;
		return opensky_pages;
	}
	*n = N_PAGES;
	return pages;
}

static void settings_style_rows(lv_obj_t *list)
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

static void settings_list_scroll(lv_event_t *e)
{
	settings_style_rows(lv_event_get_user_data(e));
}

static void settings_attach_opensky(lv_obj_t *list)
{
	uint32_t n;

	if (!ui_theme_is_opensky() || !list)
		return;
	n = lv_obj_get_child_count(list);
	for (uint32_t i = 0; i < n; i++) {
		lv_obj_t *c = lv_obj_get_child(list, i);
		if (lv_obj_get_scroll_dir(c) == LV_DIR_VER) {
			lv_obj_add_event_cb(c, settings_list_scroll, LV_EVENT_SCROLL, list);
			break;
		}
	}
}

enum kind { R_SET, R_ACTION, R_INFO, R_PAGE, R_KV, R_HEADER };

enum action {
	A_SCAN, A_RESCAN, A_LIB_RESET, A_STORAGE, A_USBDAC, A_REBOOT, A_POWEROFF, A_RESET_UI, A_RESET_SETTINGS, A_ZONE, A_PROFILE,
	A_SLEEP, A_FOCUS, A_WIFI, A_BT, A_EQ, A_GOLDEN_EARS, A_SETTIME, A_BTRX, A_AIRPLAY, A_RTP, A_SOURCE, A_LICENSE, A_BLOBS, A_OSS, A_UPDATE, A_OTA,
	A_CHANGELOG, A_NOTES, A_CLEAR_HISTORY, A_WRAPPED, A_WEATHER_NOTE, A_GIF_PICKER,
	A_BACKUP, A_BACKUP_CREATE, A_BACKUP_EXPORT, A_BACKUP_ITEM, A_DIAG, A_SANCTUARY, A_DESK_CLOCK, A_ROULETTE, A_RADIO, A_WEB_REMOTE
};

struct srow {
	enum kind kind;
	int def;
	int action;
	bool accent;
	char text[160], sub[160];
	const char *arg;
};

struct spage {
	lv_obj_t *scr, *list;
	char id[32];
	struct srow rows[MAX_ROWS];
	int n;
	lv_timer_t *timer;
	char bat[512];
	char bt_addr[24];
	int packages;
	int target;
	char backup_names[12][48];
};

const char *profile_label(const char *profile)
{
	static char buf[32];
	const struct set_def *d = set_lookup("power.battery");

	if (!d || !set_choice_label(d, set_choice_index(d, profile), buf, sizeof(buf)))
		snprintf(buf, sizeof(buf), "%s", profile);
	return buf;
}

static const char *page_title(const char *id)
{
	static char buf[64];

	if (ui_theme_is_opensky() && !strcmp(id, "power"))
		return tr("Power & Battery");
	for (int i = 0; i < N_PAGES; i++)
		if (!strcmp(pages[i].id, id))
			return tr(pages[i].title);
	if (!strcmp(id, "update"))
		return tr("Update");
	if (!strcmp(id, "backup"))
		return tr("Backup");
	if (!strcmp(id, "crossfade"))
		return tr("Crossfade");
	if (!strncmp(id, "power.", 6)) {
		snprintf(buf, sizeof(buf), tr("Profile: %s"), tr(profile_label(id + 6)));
		return buf;
	}
	return id;
}

static int root_count(void *ctx)
{
	int n;

	(void)ctx;
	active_pages(&n);
	return n;
}

static void root_row(void *ctx, int idx, struct vrow *r)
{
	int n;
	const struct page_def *p = active_pages(&n);

	(void)ctx;
	r->icon = p[idx].icon;
	if (ui_theme_is_opensky() || ui_theme_has(UI_THEME_MINIMAL_CHROME) || ui_theme_has(UI_THEME_SMOKED_CARDS)) {
		r->icon_tint = true;
		r->icon_color = app.accent;
	}
	snprintf(r->text, sizeof(r->text), "%s", tr(p[idx].title));
}

static void root_click(void *ctx, int idx)
{
	int n;
	const struct page_def *p = active_pages(&n);

	(void)ctx;
	nav_push(&scr_settings_page, (void *)p[idx].id);
}

static const struct vlist_ops root_ops = { .count = root_count, .row = root_row, .click = root_click };

static lv_obj_t *root_create(void *arg)
{
	lv_obj_t *scr = ui_screen(tr("Settings"), NULL), *list;

	(void)arg;
	list = vlist_create(scr, &root_ops, NULL);
	lv_obj_set_size(list, SCR_W, SCR_H - CONTENT_Y);
	lv_obj_set_pos(list, 0, CONTENT_Y);
	settings_attach_opensky(list);
	vlist_reload(list);
	settings_style_rows(list);
	return scr;
}

const struct screen_ops scr_settings = { .name = "settings", .create = root_create };

static void wlan_mac(char *out, size_t len);

static const char *receiver_name(const char *v)
{
	static char name[32];
	char mac[32];

	if (v[0])
		return v;
	wlan_mac(mac, sizeof(mac));
	if (strlen(mac) == 17)
		snprintf(name, sizeof(name), "Snowsky Disc %.2s%.2s", mac + 12, mac + 15);
	else
		snprintf(name, sizeof(name), "Snowsky Disc");
	return name;
}

static const char *str_value(const struct set_def *d)
{
	const char *v = set_get(d->key);

	return strcmp(d->key, "net.airplay_name") && strcmp(d->key, "net.rtp_name") ? v : receiver_name(v);
}

static void value_text(const struct set_def *d, char *out, size_t len)
{
	const char *v = d->type == SET_STR ? str_value(d) : set_get(d->key);

	switch (d->type) {
	case SET_BOOL:
		snprintf(out, len, "%s", tr(v[0] == '1' ? "On" : "Off"));
		break;
	case SET_INT:
		if (!strcmp(v, "0") && !strcmp(d->key, "play.crossfade"))
			snprintf(out, len, "%s", tr("Off"));
		else if (!strcmp(v, "0") && (strstr(d->label, "after") || strstr(d->label, "when") || strstr(d->label, "0 = off")))
			snprintf(out, len, "%s", tr("Never / off"));
		else
			snprintf(out, len, "%s %s", v, d->unit ? d->unit : "");
		break;
	case SET_ENUM:
		if (!set_choice_label(d, set_choice_index(d, v), out, len))
			snprintf(out, len, !strcmp(d->key, "ui.theme") && !strncmp(v, "sd:", 3) ? "%s (SD)" : "%s", !strcmp(d->key, "ui.theme") && !strncmp(v, "sd:", 3) ? v + 3 : v);
		else if (strcmp(d->key, "ui.language")) {
			char buf[160];
			snprintf(buf, sizeof(buf), "%s", tr(out));
			snprintf(out, len, "%s", buf);
		}
		break;
	case SET_STR:
		snprintf(out, len, "%s", strstr(d->key, "password") && v[0] ? "••••" : v[0] ? v : tr("(empty)"));
		break;
	}
}

static struct srow *add(struct spage *p, enum kind k)
{
	struct srow *r = &p->rows[p->n < MAX_ROWS ? p->n++ : MAX_ROWS - 1];

	memset(r, 0, sizeof(*r));
	r->kind = k;
	r->def = -1;
	return r;
}

static void add_info(struct spage *p, const char *text)
{
	snprintf(add(p, R_INFO)->text, sizeof(p->rows[0].text), "%s", text);
}

static struct srow *add_action(struct spage *p, int action, const char *text, const char *arg)
{
	struct srow *r = add(p, R_ACTION);

	r->action = action;
	r->arg = arg;
	snprintf(r->text, sizeof(r->text), "%s", text);
	return r;
}

static void add_header(struct spage *p, const char *text)
{
	snprintf(add(p, R_HEADER)->text, sizeof(p->rows[0].text), "%s", text);
}

static void add_kv(struct spage *p, const char *label, const char *value)
{
	struct srow *r = add(p, R_KV);

	snprintf(r->text, sizeof(r->text), "%s", label);
	snprintf(r->sub, sizeof(r->sub), "%s", value);
}

static void crossfade_summary(char *out, size_t len)
{
	int s = set_get_int("play.crossfade");

	if (!s)
		snprintf(out, len, "%s", tr("Off"));
	else
		snprintf(out, len, tr("%d s%s"), s, set_get_bool("play.mixramp") ? " · MixRamp" : "");
}

static void add_page(struct spage *p, const char *page)
{
	struct srow *r = add(p, R_PAGE);

	r->arg = page;
	snprintf(r->text, sizeof(r->text), "%s", page_title(page));
	if (!strcmp(page, "crossfade"))
		crossfade_summary(r->sub, sizeof(r->sub));
}

static void add_settings(struct spage *p, const char *page)
{
	for (int i = 0; i < set_ndefs; i++)
		if (!strcmp(set_defs[i].page, page) && set_available(&set_defs[i])) {
			const char *key = set_defs[i].key;

			if ((!ui_theme_has(UI_THEME_WEATHER_SETTINGS) && !strncmp(key, "weather.", 8)) ||
			    (ui_theme_has(UI_THEME_FIXED_ARTWORK) && !strcmp(key, "ui.cover_mode")) ||
			    (!strcmp(key, "ui.meter") && !ui_theme_is_opensky()) ||
			    (!discui_opensky_tokens()->allow_accent_override && !strcmp(key, "ui.accent") &&
			     ui_theme_has(UI_THEME_SOLID_CHROME)))
				continue;
			struct srow *r = add(p, R_SET);
			r->def = i;
			if (!strcmp(key, "play.replaygain"))
				add_page(p, "crossfade");
			if (!strcmp(key, "saver.style") && gif_saver_selected()) {
				r = add_action(p, A_GIF_PICKER, "Choose GIF", NULL);
				const char *name = set_get("saver.gif_file");

				snprintf(r->sub, sizeof(r->sub), "%s", *name ? name : tr("CustomCover on SD card"));
			}
		}
}

static const char *const states[] = { "battery", "On battery", "charging", "Charging", "full", "Charged", "held",
				      "Held at limit", "hot", "Too hot, paused", "idle", "Not charging", NULL };
static const char *const inputs[] = { "none", "No input", "sdp", "USB port", "adapter", "Charger", "otg", "USB host power",
				      NULL };
static const char *const stages[] = { "none", "not charging", "pre", "pre-charge", "fast", "fast charge", "done",
				      "terminated", NULL };

static const char *word(const char *key, const char *const *map)
{
	for (int i = 0; map[i]; i += 2)
		if (!strcmp(map[i], key))
			return tr(map[i + 1]);
	return key;
}

static void battery_rows(struct spage *p)
{
	char line[96], st[32], vbus[16], stage[16], health[32], typec[48];
	const char *b = p->bat;
	int cap = kv_get_int(b, "cap", -1), ma = kv_get_int(b, "ma", 0);


	if (cap < 0) {
		add_info(p, "Battery status unavailable");
		return;
	}
	kv_get(b, "state", st, sizeof(st));
	kv_get(b, "vbus", vbus, sizeof(vbus));
	kv_get(b, "stage", stage, sizeof(stage));
	kv_get(b, "health", health, sizeof(health));
	kv_get(b, "typec", typec, sizeof(typec));
	snprintf(line, sizeof(line), "%d%%   %.2f V   %.1f °C", cap, kv_get_int(b, "mv", 0) / 1000.0, kv_get_int(b, "temp", 0) / 10.0);
	add_info(p, line);
	snprintf(line, sizeof(line), "%s   %+d mA", word(st, states), ma);
	add_info(p, line);
	snprintf(line, sizeof(line), tr("%s · %s · %ld mA max"), word(vbus, inputs), word(stage, stages), kv_get_int(b, "ichg", 0));
	add_info(p, line);
	snprintf(line, sizeof(line), tr("Cycles %ld · health %s"), kv_get_int(b, "cycles", -1), health[0] ? health : "?");
	add_info(p, line);
	if (typec[0]) {
		snprintf(line, sizeof(line), tr("Type-C: %s"), typec);
		add_info(p, line);
	}
}

static void system_rows(struct spage *p)
{
	if (ui_theme_is_opensky()) {
		add_page(p, "buttons");
		add_page(p, "time");
		add_header(p, "Modes");
		if (disc_has("storage"))
			add_action(p, A_STORAGE, "USB storage…", NULL);
		if (disc_has("usbdac"))
			add_action(p, A_USBDAC, "USB DAC…", NULL);
		add_action(p, A_BTRX, "Bluetooth receiver…", NULL);
		add_action(p, A_AIRPLAY, "AirPlay receiver…", NULL);
		add_action(p, A_RTP, "RTP receiver…", NULL);
		add_header(p, "Power & reset");
		add_action(p, A_DIAG, "Diagnostics", NULL);
		add_action(p, A_REBOOT, "Reboot", NULL);
		add_action(p, A_POWEROFF, "Power off", NULL);
		add_action(p, A_RESET_UI, "Forget folder positions…", NULL);
		add_action(p, A_BACKUP, "Backup & restore…", NULL);
		add_action(p, A_RESET_SETTINGS, "Reset all settings…", NULL);
		return;
	}
	if (disc_has("storage"))
		add_action(p, A_STORAGE, "USB storage…", NULL);
	if (disc_has("usbdac"))
		add_action(p, A_USBDAC, "USB DAC…", NULL);
	add_action(p, A_BTRX, "Bluetooth receiver…", NULL);
	add_action(p, A_AIRPLAY, "AirPlay receiver…", NULL);
	add_action(p, A_RTP, "RTP receiver…", NULL);
	add_action(p, A_DIAG, "Diagnostics", NULL);
	add_action(p, A_REBOOT, "Reboot", NULL);
	add_action(p, A_POWEROFF, "Power off", NULL);
	add_action(p, A_RESET_UI, "Forget folder positions…", NULL);
	add_action(p, A_BACKUP, "Backup & restore…", NULL);
	add_action(p, A_RESET_SETTINGS, "Reset all settings…", NULL);
}

static void version_text(char *out, size_t len)
{
	char line[128] = "";
	const char *path = getenv("DISC_RELEASE") ? getenv("DISC_RELEASE") : "/etc/discfw-release";
	struct disc_build b;
	FILE *f;

	if (release_read(path, &b)) {
		release_label(&b, out, len);
		return;
	}
	if ((f = fopen(path, "r"))) {
		if (fgets(line, sizeof(line), f))
			line[strcspn(line, "\n")] = 0;
		fclose(f);
	}
	snprintf(out, len, "%s", line[0] ? line : tr("unknown"));
}

static bool ota_on(void)
{
	return app.sys.ota.state[0] && strcmp(app.sys.ota.state, "off");
}

static bool battery_allows_install(void)
{
	return app.sys.powered || (app.bat.valid && app.bat.cap > 40);
}

static const char *ota_status(void)
{
	static char text[96];
	const char *st = app.sys.ota.state, *e = app.sys.ota.err;

	if (!strcmp(st, "current"))
		return "Up to date";
	if (!strcmp(st, "available"))
		return battery_allows_install() ? "" : "Charge above 40 % or connect USB";
	if (strcmp(st, "error"))
		return "";
	if (!strcmp(e, "nolink"))
		return "No Wi-Fi connection";
	if (!strcmp(e, "clock"))
		return "The clock isn't set yet; try again in a minute";
	if (!strcmp(e, "notyet"))
		return "Not available yet; try again later";
	if (!strcmp(e, "space")) {
		snprintf(text, sizeof(text), tr("Not enough free space: needs %d MB"), app.sys.ota.need);
		return text;
	}
	if (!strcmp(e, "sha"))
		return "Download damaged; try again";
	if (!strcmp(e, "sign"))
		return "Refused: not signed by Sorane";
	if (!strcmp(e, "older"))
		return "Refused: older than this version";
	if (!strcmp(e, "changed"))
		return "The release changed; check again";
	if (!strcmp(e, "image"))
		return "The download isn't a firmware image";
	if (!strcmp(e, "old"))
		return "Install this version with the flasher app";
	if (!strcmp(e, "trial"))
		return "Restart the player first";
	if (!strcmp(e, "busy"))
		return "Another update is running";
	if (!strcmp(e, "write"))
		return "Update failed: couldn't write it; use the flasher app";
	return "Can't reach GitHub";
}

static void size_text(char *out, size_t len, unsigned long long b)
{
	if (b < 1000ULL << 20)
		snprintf(out, len, "%llu MB", b >> 20);
	else if (b < 10ULL << 30)
		snprintf(out, len, "%.1f GB", b / 1073741824.0);
	else
		snprintf(out, len, "%llu GB", b >> 30);
}

#ifndef SORANE_WEBDEMO
static bool space_text(const char *path, char *out, size_t len)
{
	struct statvfs vs;
	char avail[24], total[24];

	if (statvfs(path, &vs) || !vs.f_blocks)
		return false;
	size_text(avail, sizeof(avail), (unsigned long long)vs.f_bavail * vs.f_frsize);
	size_text(total, sizeof(total), (unsigned long long)vs.f_blocks * vs.f_frsize);
	snprintf(out, len, tr("%s free of %s"), avail, total);
	return true;
}

static unsigned long long mem_available(const struct sysinfo *si)
{
	FILE *f = fopen("/proc/meminfo", "r");
	char line[96];
	unsigned long long kb;

	while (f && fgets(line, sizeof(line), f))
		if (sscanf(line, "MemAvailable: %llu kB", &kb) == 1) {
			fclose(f);
			return kb << 10;
		}
	if (f)
		fclose(f);
	return (unsigned long long)(si->freeram + si->bufferram) * si->mem_unit;
}

static bool is_mount(const char *path)
{
	char parent[512];
	struct stat a, b;

	snprintf(parent, sizeof(parent), "%s/..", path);
	return !stat(path, &a) && !stat(parent, &b) && a.st_dev != b.st_dev;
}

static void wlan_ip(char *out, size_t len)
{
	struct ifaddrs *ifs, *i;

	snprintf(out, len, "%s", tr("Not connected"));
	if (getifaddrs(&ifs))
		return;
	for (i = ifs; i; i = i->ifa_next)
		if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && !strcmp(i->ifa_name, "wlan0")) {
			inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, out, len);
			break;
		}
	freeifaddrs(ifs);
}
#endif

static void wlan_mac(char *out, size_t len)
{
	FILE *f = fopen("/sys/class/net/wlan0/address", "r");

	out[0] = 0;
	if (f) {
		if (fgets(out, len, f))
			out[strcspn(out, "\n")] = 0;
		fclose(f);
	}
	for (char *c = out; *c; c++)
		*c = toupper((unsigned char)*c);
	if (!out[0])
		snprintf(out, len, "—");
}

static void fetch_bt_addr(struct spage *p)
{
	char reply[4096], *nl;

	p->bt_addr[0] = 0;
	if (disc_request(DISCSYS_SOCK, "bt list\n", reply, sizeof(reply), 1000) < 0)
		return;
	if ((nl = strchr(reply, '\n')))
		*nl = 0;
	if (!strncmp(reply, "= adapter", 9) && kv_get_int(reply, "present", 0))
		kv_get(reply, "address", p->bt_addr, sizeof(p->bt_addr));
}

static void about_rows(struct spage *p)
{
	char line[160];
	struct srow *r;
#ifndef SORANE_WEBDEMO
	struct sysinfo si = { 0 };
	struct utsname u;
	unsigned long long unit;
	long d, h, m;

	sysinfo(&si);
	unit = si.mem_unit;
	d = si.uptime / 86400;
	h = si.uptime / 3600 % 24;
	m = si.uptime / 60 % 60;
#endif

	add_header(p, "Sorane");
	version_text(line, sizeof(line));
	r = add_action(p, ota_on() ? A_UPDATE : A_CHANGELOG, "Version", NULL);
	if (ota_on() && !strcmp(app.sys.ota.state, "available")) {
		snprintf(r->sub, sizeof(r->sub), tr("Update available: %s"), app.sys.ota.label);
		r->accent = true;
	} else {
		snprintf(r->sub, sizeof(r->sub), "%s", line);
	}
	add_kv(p, "Base firmware", "discfw 1.0.2+ (ce6f658)");
	r = add_action(p, A_SOURCE, "Source code", NULL);
	snprintf(r->sub, sizeof(r->sub), "%s", DISCFW_REPO);
	r = add_action(p, A_LICENSE, "License", NULL);
	snprintf(r->sub, sizeof(r->sub), "%s", tr("GNU GPL v3 or later"));

	add_header(p, "Device");
#ifdef SORANE_WEBDEMO
	add_kv(p, "Model", tr("Browser demo"));
#else
	add_kv(p, "Model", "FiiO Snowsky Disc");
	snprintf(line, sizeof(line), tr("Ingenic X2000 · %llu MB RAM"), si.totalram * unit >> 20);
	add_kv(p, "Processor", line);
	if (uname(&u) == 0) {
		snprintf(line, sizeof(line), "Linux %s %s", u.release, u.version);
		add_kv(p, "Kernel", line);
	}

	add_header(p, "Network");
	if (gethostname(line, sizeof(line)))
		snprintf(line, sizeof(line), "—");
	add_kv(p, "Hostname", line);
	wlan_ip(line, sizeof(line));
	add_kv(p, "IP address", line);
	wlan_mac(line, sizeof(line));
	add_kv(p, "Wi-Fi MAC", line);
	add_kv(p, "Bluetooth address", p->bt_addr[0] ? p->bt_addr : tr("Bluetooth off"));

	add_header(p, "Status");
	if (d)
		snprintf(line, sizeof(line), "%ld d %ld h %02ld min", d, h, m);
	else if (h)
		snprintf(line, sizeof(line), "%ld h %02ld min", h, m);
	else
		snprintf(line, sizeof(line), "%ld min", m);
	add_kv(p, "Uptime", line);
	snprintf(line, sizeof(line), "%llu MB available of %llu MB", mem_available(&si) >> 20, si.totalram * unit >> 20);
	add_kv(p, "Memory", line);
	if (space_text(disc_data_path("."), line, sizeof(line)))
		add_kv(p, "Internal storage", line);
	if (!is_mount(disc_music_root()) || !space_text(disc_music_root(), line, sizeof(line)))
		snprintf(line, sizeof(line), "%s", tr("No card"));
	add_kv(p, "SD card", line);
#endif

	add_header(p, "Legal");
#ifndef SORANE_WEBDEMO
	r = add_action(p, A_BLOBS, "Stock firmware parts", NULL);
	snprintf(r->sub, sizeof(r->sub), "FiiO · Ingenic · Broadcom");
#endif
	r = add_action(p, A_OSS, "Open-source software", NULL);
	if (p->packages > 0)
		snprintf(r->sub, sizeof(r->sub), "%d packages", p->packages);
#ifndef SORANE_WEBDEMO
	add_info(p, "Not affiliated with FiiO");
#endif
}

static void update_rows(struct spage *p)
{
	const char *st = app.sys.ota.state, *status = ota_status();
	char line[160];
	struct srow *r;

	version_text(line, sizeof(line));
	add_kv(p, "Installed", line);
	add_action(p, A_CHANGELOG, "Changelog", NULL);
	add_settings(p, "update");
	if (!strcmp(st, "checking")) {
		add_info(p, "Checking…");
	} else if (!strcmp(st, "available")) {
		snprintf(line, sizeof(line), tr("Install %s"), app.sys.ota.label);
		r = add_action(p, A_OTA, line, NULL);
		size_text(r->sub, sizeof(r->sub), (unsigned long long)app.sys.ota.size);
	} else if (!strcmp(st, "downloading")) {
		snprintf(line, sizeof(line), tr("Downloading… %d %%"), app.sys.ota.pct);
		add_action(p, A_OTA, line, NULL);
	} else if (!strcmp(st, "verifying")) {
		add_info(p, "Checking the download…");
	} else if (!strcmp(st, "ready") || !strcmp(st, "installing")) {
		add_info(p, "Restarting to install…");
	} else {
		add_action(p, A_OTA, "Check for updates", NULL);
	}
	if (app.sys.ota.notes && strcmp(st, "ready"))
		add_action(p, A_NOTES, "What's new", NULL);
	if (status[0])
		add_info(p, status);
}

static void library_rows(struct spage *p)
{
	unsigned songs, albums, artists;
	unsigned long upd, play;
	char line[128];

	if (mpdc_stats(&songs, &albums, &artists, &upd, &play)) {
		snprintf(line, sizeof(line), tr("%u songs · %u albums · %u artists"), songs, albums, artists);
		add_info(p, line);
		if (app.mpd.updating)
			scan_status(line, sizeof(line));
		else
			snprintf(line, sizeof(line), "%s", tr(upd ? "Library up to date" : "Never scanned"));
		add_info(p, line);
	} else {
		add_info(p, "Music service not running");
	}
	add_action(p, A_SCAN, "Scan for changes", NULL);
	add_action(p, A_RESCAN, "Rescan all files", NULL);
	add_action(p, A_LIB_RESET, "Reset library database…", NULL);
	add_action(p, A_CLEAR_HISTORY, "Clear play history…", NULL);
	{
		struct srow *r = add_action(p, A_WRAPPED, "Sorane Wrapped", NULL);
		snprintf(r->sub, sizeof(r->sub), "%s", tr("Offline listening recap"));
	}
	add_action(p, A_ROULETTE, "Album roulette", NULL);
}

static void backup_rows(struct spage *p)
{
	char reply[4096] = "", sz[32];
	int count = 0;
	unsigned long long total_bytes = 0;
	struct srow *r;

	r = add_action(p, A_BACKUP_CREATE, "Create backup", NULL);
	add_action(p, A_BACKUP_EXPORT, "Export .m3u8", NULL);

	if (disc_request(DISCSYS_SOCK, "backup list\n", reply, sizeof(reply), 2000) < 0) {
		snprintf(r->sub, sizeof(r->sub), "%s", tr("System service not running"));
		return;
	}

	char *save = NULL;
	for (char *line = strtok_r(reply, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
		if (!strncmp(line, "err", 3)) {
			char msg[128] = "";
			kv_get(line, "msg", msg, sizeof(msg));
			if (msg[0])
				add_info(p, msg);
			break;
		}
		if (line[0] != '=' || count >= 12)
			continue;
		char name[48] = "";
		int valid = (int)kv_get_int(line, "valid", 0);
		int files = (int)kv_get_int(line, "files", 0);
		long bytes = kv_get_int(line, "bytes", 0);
		kv_get(line, "name", name, sizeof(name));
		if (!name[0])
			continue;
		if (count == 0)
			add_header(p, "Available backups");
		snprintf(p->backup_names[count], sizeof(p->backup_names[0]), "%s", name);
		struct srow *item = add_action(p, A_BACKUP_ITEM, name, p->backup_names[count]);
		if (valid) {
			size_text(sz, sizeof(sz), (unsigned long long)(bytes > 0 ? bytes : 0));
			snprintf(item->sub, sizeof(item->sub), tr("%d files · %s"), files, sz);
			total_bytes += (unsigned long long)(bytes > 0 ? bytes : 0);
		} else {
			snprintf(item->sub, sizeof(item->sub), "%s", tr("Invalid manifest"));
		}
		count++;
	}
	if (count > 0) {
		size_text(sz, sizeof(sz), total_bytes);
		snprintf(r->sub, sizeof(r->sub),
			 count >= 10 ? tr("%d of 10 kept (%s · oldest pruned)") : tr("%d of 10 kept (%s)"),
			 count, sz);
	} else {
		snprintf(r->sub, sizeof(r->sub), "%s", tr("SD card · max 10"));
	}

}

static bool web_remote_read(char *url, size_t ulen, char *pin, size_t plen)
{
	char line[256];
	FILE *f = fopen(disc_run_path("discweb.info"), "r");

	url[0] = pin[0] = 0;
	if (!f)
		return false;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (!strncmp(line, "url=", 4))
			snprintf(url, ulen, "%s", line + 4);
		else if (!strncmp(line, "pin=", 4))
			snprintf(pin, plen, "%s", line + 4);
	}
	fclose(f);
	return url[0] && pin[0];
}

static void web_remote_modal(void)
{
	char url[128], pin[16], pin_text[40];
	lv_obj_t *root, *card, *qr, *url_lbl, *pin_lbl;

	if (!web_remote_read(url, sizeof(url), pin, sizeof(pin))) {
		ui_info(tr("Web remote pairing"), tr("Connect to Wi-Fi and wait a moment for the web remote to start."));
		return;
	}
	root = ui_modal(NULL, NULL);
	card = lv_obj_create(root);
	lv_obj_remove_style_all(card);
	lv_obj_set_size(card, 152, 152);
	lv_obj_align(card, LV_ALIGN_CENTER, 0, -40);
	lv_obj_set_style_radius(card, 16, 0);
	lv_obj_set_style_bg_color(card, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
	lv_obj_set_scrollable(card, false);
	lv_obj_set_clickable(card, false);

	qr = lv_qrcode_create(card);
	lv_qrcode_set_size(qr, 132);
	lv_qrcode_set_dark_color(qr, lv_color_black());
	lv_qrcode_set_light_color(qr, lv_color_white());
	lv_qrcode_set_quiet_zone(qr, true);
	lv_qrcode_update(qr, url, strlen(url));
	lv_obj_center(qr);

	url_lbl = ui_label(root, app.font.s, url);
	lv_obj_set_width(url_lbl, 240);
	lv_label_set_long_mode(url_lbl, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_align(url_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(url_lbl, ui_color_text(), 0);
	lv_obj_align(url_lbl, LV_ALIGN_CENTER, 0, 56);

	snprintf(pin_text, sizeof(pin_text), "%s: %s", tr("PIN"), pin);
	pin_lbl = ui_label(root, app.font.l, pin_text);
	lv_obj_set_style_text_color(pin_lbl, ui_color_accent(), 0);
	lv_obj_align(pin_lbl, LV_ALIGN_CENTER, 0, 92);
}

static void build(struct spage *p)
{
	static const char *const profiles[] = { "saver", "balanced", "performance", "custom" };
	static const char *const profile_titles[] = { "Edit profile: Saver", "Edit profile: Balanced", "Edit profile: Performance",
						      "Edit profile: Custom" };

	p->n = 0;
	if (!strcmp(p->id, "update")) {
		update_rows(p);
		return;
	}
	if (!strcmp(p->id, "backup")) {
		backup_rows(p);
		return;
	}
	if (!strcmp(p->id, "battery"))
		battery_rows(p);
	else if (!strcmp(p->id, "system"))
		system_rows(p);
	else if (!strcmp(p->id, "about"))
		about_rows(p);
	else if (!strcmp(p->id, "library"))
		library_rows(p);
	if (!strcmp(p->id, "wifi"))
		add_action(p, A_WIFI, "Networks", NULL);
	if (!strcmp(p->id, "bluetooth"))
		add_action(p, A_BT, "Devices", NULL);
	if (!strcmp(p->id, "time"))
		add_action(p, A_SETTIME, "Set date and time…", NULL);
	if (!strcmp(p->id, "playback")) {
		add_action(p, A_SLEEP, app.sys.sleep_left ? "Sleep timer (running)" : "Sleep timer", NULL);
		add_action(p, A_FOCUS, "Focus timer", NULL);
		focus_status_summary(p->rows[p->n - 1].sub, sizeof(p->rows[0].sub));
		add_action(p, A_RADIO, "Pocket Radio", NULL);
	}
	if (!strcmp(p->id, "tools"))
		add_action(p, A_SANCTUARY, "Sleep Sanctuary", NULL);
	if (!strcmp(p->id, "audio")) {
		add_action(p, A_EQ, "Equalizer", NULL);
		eq_active_summary(p->rows[p->n - 1].sub, sizeof(p->rows[0].sub));
		add_action(p, A_GOLDEN_EARS, "Golden Ears", NULL);
	}
	if (ui_theme_is_opensky() && !strcmp(p->id, "display"))
		add_page(p, "lock");
	if (ui_theme_is_opensky() && !strcmp(p->id, "power")) {
		add_header(p, "Battery");
		battery_rows(p);
		add_settings(p, "battery");
		add_header(p, "Power");
	}
	add_settings(p, p->id);
	if (!strcmp(p->id, "wifi") && set_get_bool("net.web_remote")) {
		char url[128], pin[16];
		struct srow *r = add_action(p, A_WEB_REMOTE, "Web remote pairing", NULL);
		if (web_remote_read(url, sizeof(url), pin, sizeof(pin)))
			snprintf(r->sub, sizeof(r->sub), "%s", url);
		else
			snprintf(r->sub, sizeof(r->sub), "%s", tr("Waiting for Wi-Fi…"));
	}
	if (!strcmp(p->id, "display")) {
		struct srow *r = add_action(p, A_DESK_CLOCK, "Open desk clock", NULL);
		snprintf(r->sub, sizeof(r->sub), "%s", tr("Standby clock & weather"));
	}
	if (!strcmp(p->id, "display") && ui_theme_has(UI_THEME_WEATHER_SETTINGS)) {
		struct srow *r = add_action(p, A_WEATHER_NOTE, "Weather privacy", NULL);
		snprintf(r->sub, sizeof(r->sub), "%s", tr("Service sees request IP"));
	}
	if (!strcmp(p->id, "power")) {
		char line[64];
		snprintf(line, sizeof(line), tr("Active now: %s (%s)"), app.sys.profile[0] ? tr(profile_label(app.sys.profile)) : "?",
			 tr(app.sys.powered ? "charger" : "battery"));
		add_info(p, line);
		for (int i = 0; i < 4; i++)
			add_action(p, A_PROFILE, profile_titles[i], profiles[i]);
	}
}

static int count(void *ctx)
{
	return ((struct spage *)ctx)->n;
}

static void row(void *ctx, int idx, struct vrow *r)
{
	struct spage *p = ctx;
	struct srow *s = &p->rows[idx];

	switch (s->kind) {
	case R_SET:
		snprintf(r->text, sizeof(r->text), "%s", tr(set_defs[s->def].label));
		if (!strcmp(set_defs[s->def].key, "time.zone"))
			snprintf(r->sub, sizeof(r->sub), "%s", set_get("time.zone"));
		else if (ui_theme_is_opensky() && !strcmp(set_defs[s->def].key, "weather.city")) {
			char city[WEATHER_CITY_MAX + 1];
			bool is_auto = false;

			if (weather_resolve_city(set_get("weather.city"), set_get("time.zone"), city, sizeof(city), &is_auto))
				snprintf(r->sub, sizeof(r->sub), is_auto ? tr("Auto · %s") : "%s", city);
			else
				snprintf(r->sub, sizeof(r->sub), "%s", tr("Auto · —"));
		} else
			value_text(&set_defs[s->def], r->sub, sizeof(r->sub));
		if (!strcmp(set_defs[s->def].key, "ui.accent")) {
			r->swatch = true;
			r->swatch_color = ui_color_accent();
		}
		r->disabled = !set_needs_met(&set_defs[s->def]);
		break;
	case R_INFO:
		snprintf(r->text, sizeof(r->text), "%s", tr(s->text));
		r->dim = true;
		break;
	case R_KV:
		snprintf(r->text, sizeof(r->text), "%s", tr(s->text));
		snprintf(r->sub, sizeof(r->sub), "%s", s->sub);
		break;
	case R_HEADER:
		snprintf(r->text, sizeof(r->text), "%s", tr(s->text));
		r->header = true;
		break;
	case R_ACTION:
	case R_PAGE:
		snprintf(r->text, sizeof(r->text), "%s", tr(s->text));
		snprintf(r->sub, sizeof(r->sub), "%s", s->sub);
		r->icon = LV_SYMBOL_RIGHT;
		if (ui_theme_is_opensky() || ui_theme_has(UI_THEME_MINIMAL_CHROME) || ui_theme_has(UI_THEME_SMOKED_CARDS)) {
			r->icon_tint = true;
			r->icon_color = app.accent;
		}
		r->active = s->accent;
		break;
	}
}

static void enum_picked(int idx, void *ctx)
{
	const struct set_def *d = ctx;
	char v[64];

	if (set_choice(d, idx, v, sizeof(v)))
		sysc_set(d->key, v);
}

static void int_set(int v, void *ctx)
{
	sysc_set_int(((const struct set_def *)ctx)->key, v);
}

static void str_set(const char *text, void *ctx)
{
	sysc_set(((const struct set_def *)ctx)->key, text);
}

static char **zones;
static int n_zones;

static void load_zones(void)
{
	char line[256];
	FILE *f;

	if (zones)
		return;
	f = fopen(ZONES, "r");
	while (f && fgets(line, sizeof(line), f)) {
		char *tab = strchr(line, '\t');
		if (!tab)
			continue;
		*tab = 0;
		zones = realloc(zones, (n_zones + 1) * sizeof(char *));
		zones[n_zones++] = strdup(line);
	}
	if (f)
		fclose(f);
	if (!zones) {
		zones = malloc(sizeof(char *));
		zones[n_zones++] = strdup("UTC");
	}
}

static void zone_picked(int idx, void *ctx)
{
	(void)ctx;
	sysc_set("time.zone", zones[idx]);
}

static const struct screen_ops scr_weather_picker, scr_weather_cities;

static void apply_weather_city(const char *city)
{
	if (!strcmp(set_get("weather.city"), city))
		weather_refresh();
	else
		sysc_set("weather.city", city);
}

static int cmp_str_ptr(const void *a, const void *b)
{
	return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static bool zone_region_name(const char *tz, char *reg, size_t cap)
{
	const char *slash = strchr(tz, '/');
	char city[WEATHER_CITY_MAX + 1];
	size_t len;

	if (!slash || slash == tz)
		return false;
	len = (size_t)(slash - tz);
	if (len >= cap || (len == 3 && !strncasecmp(tz, "Etc", 3)))
		return false;
	if (!weather_city_from_tz(tz, city, sizeof(city)))
		return false;
	memcpy(reg, tz, len);
	reg[len] = 0;
	return true;
}

static void free_str_list(char **items, int n)
{
	for (int i = 0; i < n; i++)
		free(items[i]);
	free(items);
}

static int dedup_sorted(char **items, int n)
{
	int w = 0;

	for (int i = 0; i < n; i++) {
		if (w > 0 && !strcmp(items[w - 1], items[i])) {
			free(items[i]);
			continue;
		}
		items[w++] = items[i];
	}
	return w;
}

struct wx_regions {
	lv_obj_t *scr, *list;
	char **regions;
	int n_regions;
	char cur_city[WEATHER_CITY_MAX + 1];
	char active_region[32];
	bool is_custom;
};

struct wx_cities {
	lv_obj_t *scr, *list;
	char region[32];
	char **cities;
	int n_cities;
	char cur_city[WEATHER_CITY_MAX + 1];
};

static void pop_weather_picker_cb(void *arg)
{
	(void)arg;
	if (nav_top() == &scr_weather_cities)
		nav_back();
	if (nav_top() == &scr_weather_picker)
		nav_back();
}

static void wx_regions_sync(struct wx_regions *w)
{
	char city[WEATHER_CITY_MAX + 1];

	w->cur_city[0] = 0;
	w->active_region[0] = 0;
	w->is_custom = false;
	if (!weather_resolve_city(set_get("weather.city"), NULL, w->cur_city, sizeof(w->cur_city), NULL)) {
		w->cur_city[0] = 0;
		return;
	}
	for (int i = 0; i < n_zones; i++) {
		char reg[32];
		if (!zone_region_name(zones[i], reg, sizeof(reg)))
			continue;
		if (weather_city_from_tz(zones[i], city, sizeof(city)) && !strcmp(city, w->cur_city)) {
			snprintf(w->active_region, sizeof(w->active_region), "%s", reg);
			return;
		}
	}
	w->is_custom = true;
}

static int wx_regions_count(void *ctx)
{
	return 2 + ((struct wx_regions *)ctx)->n_regions;
}

static void wx_regions_row(void *ctx, int idx, struct vrow *r)
{
	struct wx_regions *w = ctx;

	if (idx == 0) {
		char auto_city[WEATHER_CITY_MAX + 1];
		snprintf(r->text, sizeof(r->text), "%s", tr("Auto (from timezone)"));
		if (weather_city_from_tz(set_get("time.zone"), auto_city, sizeof(auto_city)))
			snprintf(r->sub, sizeof(r->sub), "%s", auto_city);
		else
			snprintf(r->sub, sizeof(r->sub), "%s", tr("No city for timezone"));
		r->active = !w->cur_city[0];
		return;
	}
	if (idx == 1) {
		snprintf(r->text, sizeof(r->text), "%s", tr("Custom city…"));
		snprintf(r->sub, sizeof(r->sub), "%s", w->is_custom ? w->cur_city : tr("Type any city name"));
		r->active = w->is_custom;
		r->icon = LV_SYMBOL_RIGHT;
		r->icon_tint = true;
		r->icon_color = app.accent;
		return;
	}
	const char *reg = w->regions[idx - 2];
	snprintf(r->text, sizeof(r->text), "%s", tr(reg));
	r->active = w->active_region[0] && !strcmp(reg, w->active_region);
	if (r->active)
		snprintf(r->sub, sizeof(r->sub), "%s", w->cur_city);
	r->icon = LV_SYMBOL_RIGHT;
	r->icon_tint = true;
	r->icon_color = app.accent;
}

static void custom_city_set(const char *text, void *ctx)
{
	char trimmed[WEATHER_CITY_MAX + 1];

	(void)ctx;
	if (!weather_resolve_city(text, NULL, trimmed, sizeof(trimmed), NULL))
		trimmed[0] = 0;
	apply_weather_city(trimmed);
	if (nav_top() == &scr_weather_picker)
		nav_back();
}

static void wx_regions_click(void *ctx, int idx)
{
	struct wx_regions *w = ctx;

	if (idx == 0) {
		apply_weather_city("");
		lv_async_call(pop_weather_picker_cb, NULL);
	} else if (idx == 1) {
		ui_text_input(tr("Weather city"), set_get("weather.city"), false, custom_city_set, NULL);
	} else {
		nav_push(&scr_weather_cities, w->regions[idx - 2]);
	}
}

static const struct vlist_ops wx_regions_ops = {
	.count = wx_regions_count,
	.row = wx_regions_row,
	.click = wx_regions_click,
};

static void wx_regions_refresh(uint32_t evs, void *ctx)
{
	struct wx_regions *w = ctx;

	(void)evs;
	wx_regions_sync(w);
	vlist_reload(w->list);
	settings_style_rows(w->list);
}

static void wx_regions_delete(lv_event_t *e)
{
	struct wx_regions *w = lv_event_get_user_data(e);

	free_str_list(w->regions, w->n_regions);
	free(w);
}

static lv_obj_t *wx_regions_create(void *arg)
{
	struct wx_regions *w = calloc(1, sizeof(*w));

	(void)arg;
	load_zones();
	for (int i = 0; i < n_zones; i++) {
		char reg[32];
		if (!zone_region_name(zones[i], reg, sizeof(reg)))
			continue;
		w->regions = realloc(w->regions, (size_t)(w->n_regions + 1) * sizeof(char *));
		w->regions[w->n_regions++] = strdup(reg);
	}
	if (w->n_regions > 1) {
		qsort(w->regions, (size_t)w->n_regions, sizeof(char *), cmp_str_ptr);
		w->n_regions = dedup_sorted(w->regions, w->n_regions);
	}
	wx_regions_sync(w);
	w->scr = ui_screen(tr("Weather city"), NULL);
	lv_obj_set_user_data(w->scr, w);
	w->list = vlist_create(w->scr, &wx_regions_ops, w);
	lv_obj_set_size(w->list, SCR_W, SCR_H - CONTENT_Y);
	lv_obj_set_pos(w->list, 0, CONTENT_Y);
	settings_attach_opensky(w->list);
	vlist_reload(w->list);
	settings_style_rows(w->list);
	app_listen(w->scr, EV_SETTINGS, wx_regions_refresh, w);
	lv_obj_add_event_cb(w->scr, wx_regions_delete, LV_EVENT_DELETE, w);
	return w->scr;
}

static void wx_regions_shown(lv_obj_t *scr)
{
	wx_regions_refresh(0, lv_obj_get_user_data(scr));
}

static const struct screen_ops scr_weather_picker = {
	.name = "weather_picker",
	.create = wx_regions_create,
	.shown = wx_regions_shown,
};

static int wx_cities_count(void *ctx)
{
	return ((struct wx_cities *)ctx)->n_cities;
}

static void wx_cities_row(void *ctx, int idx, struct vrow *r)
{
	struct wx_cities *c = ctx;

	snprintf(r->text, sizeof(r->text), "%s", c->cities[idx]);
	r->active = c->cur_city[0] && !strcmp(c->cities[idx], c->cur_city);
	if (r->active) {
		r->icon = LV_SYMBOL_OK;
		r->icon_tint = true;
		r->icon_color = app.accent;
	}
}

static void wx_cities_click(void *ctx, int idx)
{
	struct wx_cities *c = ctx;

	apply_weather_city(c->cities[idx]);
	lv_async_call(pop_weather_picker_cb, NULL);
}

static uint32_t wx_cities_letter(void *ctx, int idx)
{
	struct wx_cities *c = ctx;
	unsigned char ch = (unsigned char)c->cities[idx][0];

	return ch ? (uint32_t)toupper(ch) : 0;
}

static const struct vlist_ops wx_cities_ops = {
	.count = wx_cities_count,
	.row = wx_cities_row,
	.click = wx_cities_click,
	.letter = wx_cities_letter,
};

static void wx_cities_refresh(uint32_t evs, void *ctx)
{
	struct wx_cities *c = ctx;

	(void)evs;
	if (!weather_resolve_city(set_get("weather.city"), NULL, c->cur_city, sizeof(c->cur_city), NULL))
		c->cur_city[0] = 0;
	vlist_reload(c->list);
	settings_style_rows(c->list);
}

static void wx_cities_delete(lv_event_t *e)
{
	struct wx_cities *c = lv_event_get_user_data(e);

	free_str_list(c->cities, c->n_cities);
	free(c);
}

static lv_obj_t *wx_cities_create(void *arg)
{
	struct wx_cities *c = calloc(1, sizeof(*c));
	const char *region = arg;
	size_t rlen = strlen(region);
	int active_idx = -1;

	snprintf(c->region, sizeof(c->region), "%s", region);
	load_zones();
	for (int i = 0; i < n_zones; i++) {
		char city[WEATHER_CITY_MAX + 1];
		if (!strncmp(zones[i], region, rlen) && zones[i][rlen] == '/' &&
		    weather_city_from_tz(zones[i], city, sizeof(city))) {
			c->cities = realloc(c->cities, (size_t)(c->n_cities + 1) * sizeof(char *));
			c->cities[c->n_cities++] = strdup(city);
		}
	}
	if (c->n_cities > 1) {
		qsort(c->cities, (size_t)c->n_cities, sizeof(char *), cmp_str_ptr);
		c->n_cities = dedup_sorted(c->cities, c->n_cities);
	}
	if (!weather_resolve_city(set_get("weather.city"), NULL, c->cur_city, sizeof(c->cur_city), NULL))
		c->cur_city[0] = 0;
	for (int i = 0; i < c->n_cities; i++) {
		if (c->cur_city[0] && !strcmp(c->cities[i], c->cur_city)) {
			active_idx = i;
			break;
		}
	}
	c->scr = ui_screen(tr(region), NULL);
	lv_obj_set_user_data(c->scr, c);
	c->list = vlist_create(c->scr, &wx_cities_ops, c);
	lv_obj_set_size(c->list, SCR_W, SCR_H - CONTENT_Y);
	lv_obj_set_pos(c->list, 0, CONTENT_Y);
	settings_attach_opensky(c->list);
	vlist_reload(c->list);
	if (active_idx > 3)
		vlist_scroll_to(c->list, active_idx, true);
	settings_style_rows(c->list);
	app_listen(c->scr, EV_SETTINGS, wx_cities_refresh, c);
	lv_obj_add_event_cb(c->scr, wx_cities_delete, LV_EVENT_DELETE, c);
	return c->scr;
}

static const char *wx_cities_describe(lv_obj_t *scr, int *level)
{
	(void)level;
	return ((struct wx_cities *)lv_obj_get_user_data(scr))->region;
}

static const struct screen_ops scr_weather_cities = {
	.name = "weather_cities",
	.create = wx_cities_create,
	.describe = wx_cities_describe,
};

#define MAX_SD_THEMES 64
#define BUILTIN_THEMES UI_THEME_BUILTIN_COUNT
static char theme_ids[MAX_SD_THEMES + BUILTIN_THEMES][36];
static char theme_labels[MAX_SD_THEMES + BUILTIN_THEMES][96];
static const char *theme_items[MAX_SD_THEMES + BUILTIN_THEMES];

static void theme_picked(int idx, void *ctx)
{
	(void)ctx;
	if (idx >= 0 && idx < MAX_SD_THEMES + BUILTIN_THEMES && theme_ids[idx][0])
		sysc_set("ui.theme", theme_ids[idx]);
}

static void pick_theme(const struct set_def *d)
{
	char dir[1024], path[1100], norm[64], err[128];
	struct sor_theme_tokens tokens;
	struct dirent *entry;
	DIR *dp;
	int n = BUILTIN_THEMES, cur = -1;

	memset(theme_ids, 0, sizeof(theme_ids));
	for (int i = 0; i < n; i++) {
		snprintf(theme_ids[i], sizeof(theme_ids[i]), "%s", ui_theme_builtins[i].id);
		snprintf(theme_labels[i], sizeof(theme_labels[i]), "%s", tr(ui_theme_builtins[i].name));
	}
	if (snprintf(dir, sizeof(dir), "%s/.discfw/themes", disc_music_root()) < (int)sizeof(dir) && (dp = opendir(dir))) {
		while (n < MAX_SD_THEMES + BUILTIN_THEMES && (entry = readdir(dp))) {
			size_t len = strlen(entry->d_name);
			if (len <= 6 || len > 38 || strcmp(entry->d_name + len - 6, ".theme"))
				continue;
			snprintf(theme_ids[n], sizeof(theme_ids[n]), "sd:%.*s", (int)(len - 6), entry->d_name);
			if (set_normalize(d, theme_ids[n], norm, sizeof(norm)) ||
			    snprintf(path, sizeof(path), "%s/%s", dir, entry->d_name) >= (int)sizeof(path) ||
			    !sor_theme_file_load(path, &tokens, err, sizeof(err))) {
				theme_ids[n][0] = 0;
				continue;
			}
			snprintf(theme_labels[n], sizeof(theme_labels[n]), "%s (SD)", theme_ids[n] + 3);
			n++;
		}
		closedir(dp);
	}
	for (int i = 0; i < n; i++) {
		theme_items[i] = theme_labels[i];
		if (!strcmp(theme_ids[i], set_get(d->key)))
			cur = i;
	}
	ui_pick(tr("Theme"), theme_items, n, cur, theme_picked, NULL);
}

static void edit_setting(const struct set_def *d)
{
	char **labels;
	lv_color_t *swatches = NULL;
	int n, cur;

	if (!strcmp(d->key, "ui.theme")) {
		pick_theme(d);
		return;
	}
	if (!strcmp(d->key, "time.zone")) {
		load_zones();
		cur = 0;
		for (int i = 0; i < n_zones; i++)
			if (!strcmp(zones[i], set_get("time.zone")))
				cur = i;
		ui_pick(tr("Timezone"), (const char *const *)zones, n_zones, cur, zone_picked, NULL);
		return;
	}
	if (ui_theme_is_opensky() && !strcmp(d->key, "weather.city")) {
		nav_push(&scr_weather_picker, NULL);
		return;
	}
	switch (d->type) {
	case SET_BOOL:
		sysc_set(d->key, set_get_bool(d->key) ? "0" : "1");
		break;
	case SET_INT:
		ui_number_input(tr(d->label), set_get_int(d->key), d->min, d->max, d->step, d->unit, int_set, (void *)d);
		break;
	case SET_ENUM:
		n = set_choice_count(d);
		labels = calloc(n, sizeof(char *));
		for (int i = 0; i < n; i++) {
			labels[i] = malloc(96);
			set_choice_label(d, i, labels[i], 96);
			if (strcmp(d->key, "ui.language")) {
				char *translated = strdup(tr(labels[i]));
				free(labels[i]);
				labels[i] = translated;
			}
		}
		if (!strcmp(d->key, "ui.accent")) {
			swatches = calloc(n, sizeof(*swatches));
			for (int i = 0; i < n; i++)
				swatches[i] = accent_color(i);
		}
		ui_pick_swatches(tr(d->label), (const char *const *)labels, swatches, n, set_get_enum(d->key), enum_picked, (void *)d);
		for (int i = 0; i < n; i++)
			free(labels[i]);
		free(labels);
		free(swatches);
		break;
	case SET_STR:
		ui_text_input(tr(d->label), str_value(d), strstr(d->key, "password"), str_set, (void *)d);
		break;
	}
}

static void lib_reset(void *ctx)
{
	(void)ctx;
	sysc_send("library reset");
}

static void clear_history(void *ctx)
{
	(void)ctx;
	favs_history_clear();
	ui_toast("Play history cleared");
}

static void reset_ui(void *ctx)
{
	(void)ctx;
	state_reset();
	ui_toast("Folder positions forgotten");
}

static void reset_settings(void *ctx)
{
	(void)ctx;
	for (int i = 0; i < set_ndefs; i++)
		if (!set_is_default(set_defs[i].key))
			sysc_set(set_defs[i].key, set_defs[i].def);
}

static void do_power(void *ctx)
{
	sysc_send("%s", (const char *)ctx);
}

static void mode_picked(int idx, void *ctx)
{
	sysc_send("mode %s %s", (const char *)ctx, idx ? "always" : "once");
}

static void time_picked(time_t t, void *ctx)
{
	(void)ctx;
	sysc_send("time set %ld", (long)t);
}

static void set_time(void)
{
	time_t t = time(NULL);
	long build;
	struct tm tm;
	FILE *f;

	localtime_r(&t, &tm);
	if (tm.tm_year < 125 && (f = fopen("/etc/discfw-build", "r"))) {
		if (fscanf(f, "%ld", &build) == 1)
			t = build;
		fclose(f);
	}
	ui_datetime_input(tr("Date and time"), t, time_picked, NULL);
}

static bool ota_asked;

static void ota_install(void *ctx)
{
	(void)ctx;
	sysc_send("ota install");
}

static void ota_cancel(void *ctx)
{
	(void)ctx;
	sysc_send("ota cancel");
}

static void ota_picked(int idx, void *ctx)
{
	if (idx == 1)
		ota_install(ctx);
	else if (idx == 2)
		nav_push(&scr_changelog, "update");
}

static void ota_confirm(void)
{
	char text[160];

	if (!battery_allows_install()) {
		ui_toast("Charge above 40 % or connect USB");
		return;
	}
	snprintf(text, sizeof(text), tr("Install %s? The player restarts."), app.sys.ota.label);
	ui_confirm_more(text, "Install", app.sys.ota.notes ? "What's new" : NULL, ota_picked, NULL);
}

static void ota_tap(void)
{
	const char *st = app.sys.ota.state;

	if (!strcmp(st, "available")) {
		ota_confirm();
	} else if (!strcmp(st, "downloading")) {
		ui_confirm("Stop the download?", "Stop", ota_cancel, NULL);
	} else {
		ota_asked = true;
		sysc_send("ota check");
	}
}

static void ota_follow(struct spage *p)
{
	const char *st = app.sys.ota.state;

	if (!ota_asked || strcmp(p->id, "update") || !strcmp(st, "checking") || !strcmp(st, "idle"))
		return;
	ota_asked = false;
	if (!strcmp(st, "available") && lv_screen_active() == p->scr && !ui_modal_active())
		ota_confirm();
}

static const int sleep_mins[] = { 0, 15, 30, 45, 60, 90, 120 };

static const char gpl_notice[] =
	"Sorane is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as "
	"published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version.\n\n"
	"It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of "
	"MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.\n\n"
	"Full text: gnu.org/licenses/gpl-3.0\nSource: " DISCFW_REPO "\n\n"
	"Stock parts and bundled open-source software keep their own licenses (About → Legal).";

static void sleep_picked(int idx, void *ctx)
{
	(void)ctx;
	sysc_send("sleep %d", sleep_mins[idx]);
}

static void refresh(struct spage *p);

static void backup_reply_toast(const char *reply, const char *ok_msg)
{
	char msg[160] = "";
	const char *err_line = strstr(reply, "err ");

	if (err_line) {
		kv_get(err_line, "msg", msg, sizeof(msg));
		ui_toast(msg[0] ? msg : "Backup operation failed");
	} else if (strstr(reply, "ok")) {
		ui_toast(ok_msg);
	} else {
		ui_toast("System service not running");
	}
}

static void do_backup_restore(void *ctx)
{
	const char *name = ctx;
	char cmd[128], reply[1024] = "";

	ui_busy("Restoring backup…");
	snprintf(cmd, sizeof(cmd), "backup restore %s\n", name);
	if (disc_request(DISCSYS_SOCK, cmd, reply, sizeof(reply), 10000) < 0) {
		ui_toast("System service not running");
		return;
	}
	if (strstr(reply, "ok")) {
		ui_toast("Backup restored, restarting…");
		ui_restart();
		return;
	}
	backup_reply_toast(reply, "");
}

static void backup_item_picked(int idx, void *ctx)
{
	const char *name = ctx;
	char cmd[128], reply[1024] = "", msg[192];

	if (idx == 1) {
		snprintf(msg, sizeof(msg), tr("Restore settings, favorites, and playlists from \"%s\"?"), name);
		ui_confirm(msg, "Restore", do_backup_restore, (void *)name);
	} else if (idx == 2) {
		ui_busy("Verifying backup…");
		snprintf(cmd, sizeof(cmd), "backup verify %s\n", name);
		if (disc_request(DISCSYS_SOCK, cmd, reply, sizeof(reply), 5000) < 0)
			ui_toast("System service not running");
		else
			backup_reply_toast(reply, "Backup verified (SHA-256 OK)");
	}
}

static void click(void *ctx, int idx)
{
	static const char *const sleep_labels[] = { "Off", "15 min", "30 min", "45 min", "1 hour", "1.5 hours", "2 hours" };
	struct spage *p = ctx;
	struct srow *s = &p->rows[idx];
	char page[48];
	const char *translated[7];

	if (s->kind == R_SET) {
		if (set_needs_met(&set_defs[s->def]))
			edit_setting(&set_defs[s->def]);
		return;
	}
	if (s->kind == R_PAGE) {
		nav_push(&scr_settings_page, (void *)s->arg);
		return;
	}
	if (s->kind != R_ACTION)
		return;
	switch (s->action) {
	case A_SCAN:
		scan_open(false);
		break;
	case A_RESCAN:
		scan_open(true);
		break;
	case A_CLEAR_HISTORY:
		ui_confirm("Clear recently played and most played?", "Clear", clear_history, NULL);
		break;
	case A_WRAPPED:
		nav_push(&scr_wrapped, NULL);
		break;
	case A_ROULETTE:
		nav_push(&scr_roulette, NULL);
		break;
	case A_LIB_RESET:
		ui_confirm("Delete the library database and scan again?", "Reset", lib_reset, NULL);
		break;
	case A_STORAGE:
		ui_choice("Restart as USB storage? The player can't play until you leave.", "Once", "Always", mode_picked, "storage");
		break;
	case A_USBDAC:
		ui_choice("Restart as USB DAC? The USB shell is off in this mode.", "Once", "Always", mode_picked, "usbdac");
		break;
	case A_BTRX:
		ui_choice("Restart as a Bluetooth receiver? A phone plays through this player.", "Once", "Always", mode_picked, "btrx");
		break;
	case A_AIRPLAY:
		ui_choice("Restart as an AirPlay receiver? A Mac or iPhone on this Wi-Fi plays through this player.", "Once", "Always", mode_picked,
			  "airplay");
		break;
	case A_RTP:
		ui_choice("Restart as an RTP receiver? A Linux PC with PipeWire on this Wi-Fi plays through this player.", "Once", "Always",
			  mode_picked, "rtp");
		break;
	case A_REBOOT:
		ui_confirm("Reboot now?", "Reboot", do_power, "reboot");
		break;
	case A_POWEROFF:
		ui_confirm("Power off now?", "Power off", do_power, "poweroff");
		break;
	case A_RESET_UI:
		ui_confirm("Forget remembered folder positions and playlist order?", "Forget", reset_ui, NULL);
		break;
	case A_RESET_SETTINGS:
		ui_confirm("Reset every setting to its default?", "Reset", reset_settings, NULL);
		break;
	case A_PROFILE:
		snprintf(page, sizeof(page), "power.%s", s->arg);
		nav_push(&scr_settings_page, page);
		break;
	case A_SLEEP:
		for (int i = 0; i < 7; i++) translated[i] = tr(sleep_labels[i]);
		ui_pick(tr("Sleep timer"), translated, 7, -1, sleep_picked, NULL);
		break;
	case A_FOCUS:
		nav_push(&scr_focus, NULL);
		break;
	case A_SANCTUARY:
		nav_push(&scr_sanctuary, NULL);
		break;
	case A_WIFI:
		nav_push(&scr_wifi, NULL);
		break;
	case A_RADIO:
		nav_push(&scr_radio, NULL);
		break;
	case A_BT:
		nav_push(&scr_bt, NULL);
		break;
	case A_EQ:
		nav_push(&scr_eq, NULL);
		break;
	case A_GOLDEN_EARS:
		nav_push(&scr_ear_quiz, NULL);
		break;
	case A_SETTIME:
		set_time();
		break;
	case A_SOURCE:
		about_qr();
		break;
	case A_LICENSE:
		ui_info(tr("License"), tr(gpl_notice));
		break;
	case A_BLOBS:
		nav_push(&scr_credits, "blobs");
		break;
	case A_OSS:
		nav_push(&scr_credits, "packages");
		break;
	case A_UPDATE:
		nav_push(&scr_settings_page, "update");
		break;
	case A_OTA:
		ota_tap();
		break;
	case A_CHANGELOG:
		nav_push(&scr_changelog, NULL);
		break;
	case A_NOTES:
		nav_push(&scr_changelog, "update");
		break;
	case A_DESK_CLOCK:
		desk_clock_open(false);
		break;
	case A_WEATHER_NOTE:
		ui_info(tr("Weather privacy"),
			tr("Weather on sky fetches forecasts for your typed city over Wi-Fi. "
			   "The weather service still sees the request's IP address, as any internet request does."));
		break;
	case A_GIF_PICKER:
		nav_push(&scr_gif_picker, NULL);
		break;
	case A_BACKUP:
		nav_push(&scr_settings_page, "backup");
		break;
	case A_BACKUP_CREATE: {
		char reply[1024] = "";
		favs_save();
		ui_busy("Creating backup…");
		if (disc_request(DISCSYS_SOCK, "backup create\n", reply, sizeof(reply), 10000) < 0)
			ui_toast("System service not running");
		else
			backup_reply_toast(reply, "Backup saved to SD card");
		refresh(p);
		break;
	}
	case A_BACKUP_EXPORT:
		plexport_all();
		break;
	case A_BACKUP_ITEM: {
		char msg[160];
		snprintf(msg, sizeof(msg), tr("Backup %s"), s->arg);
		ui_confirm_more(msg, "Restore…", "Verify", backup_item_picked, (void *)s->arg);
		break;
	}
	case A_DIAG:
		nav_push(&scr_diag, NULL);
		break;
	case A_WEB_REMOTE:
		web_remote_modal();
		break;
	}
}

static const struct vlist_ops page_ops = { .count = count, .row = row, .click = click };

static void fetch_battery(struct spage *p)
{
	if (discd_request("battery\n", p->bat, sizeof(p->bat), 1000) < 0)
		p->bat[0] = 0;
}

static void refresh(struct spage *p)
{
	if (!strcmp(p->id, "battery") || (ui_theme_is_opensky() && !strcmp(p->id, "power")))
		fetch_battery(p);
	build(p);
	vlist_reload(p->list);
	settings_style_rows(p->list);
}

static void timer_cb(lv_timer_t *t)
{
	struct spage *p = lv_timer_get_user_data(t);

	if (app.sys.screen_on && lv_screen_active() == p->scr && (strcmp(p->id, "library") || app.mpd.updating))
		refresh(p);
}

static void on_event(uint32_t evs, void *ctx)
{
	(void)evs;
	refresh(ctx);
	ota_follow(ctx);
}

static void on_delete(lv_event_t *e)
{
	struct spage *p = lv_event_get_user_data(e);

	if (p->timer)
		lv_timer_delete(p->timer);
	free(p);
}

static lv_obj_t *page_create(void *arg)
{
	struct spage *p = calloc(1, sizeof(*p));

	snprintf(p->id, sizeof(p->id), "%s", (const char *)arg);
	p->scr = ui_screen(tr(page_title(p->id)), NULL);
	lv_obj_set_user_data(p->scr, p);
	p->list = vlist_create(p->scr, &page_ops, p);
	lv_obj_set_size(p->list, SCR_W, SCR_H - CONTENT_Y);
	lv_obj_set_pos(p->list, 0, CONTENT_Y);
	settings_attach_opensky(p->list);
	if (!strcmp(p->id, "about")) {
		fetch_bt_addr(p);
		p->packages = about_entries("packages");
	}
	if (!strcmp(p->id, "battery") || !strcmp(p->id, "about") || !strcmp(p->id, "wifi") || (ui_theme_is_opensky() && !strcmp(p->id, "power")))
		p->timer = lv_timer_create(timer_cb, 3000, p);
	else if (!strcmp(p->id, "library"))
		p->timer = lv_timer_create(timer_cb, 2000, p);
	refresh(p);
	app_listen(p->scr,
		   EV_SETTINGS | EV_SYS | (!strcmp(p->id, "library") ? EV_UPDATE | EV_DB : 0) | (!strcmp(p->id, "audio") ? EV_EQ : 0) |
			   (!strcmp(p->id, "update") ? EV_BAT : 0),
		   on_event, p);
	lv_obj_add_event_cb(p->scr, on_delete, LV_EVENT_DELETE, p);
	return p->scr;
}

void settings_open_page(const char *page)
{
	nav_push(&scr_settings_page, (void *)page);
}

const char *settings_page_id(void)
{
	struct spage *p;

	if (nav_top() != &scr_settings_page || !(p = lv_obj_get_user_data(lv_screen_active())))
		return NULL;
	return p->id;
}

static const char *page_describe(lv_obj_t *scr, int *level)
{
	(void)level;
	return ((struct spage *)lv_obj_get_user_data(scr))->id;
}

const struct screen_ops scr_settings_page = { .name = "settings_page", .create = page_create, .describe = page_describe };
