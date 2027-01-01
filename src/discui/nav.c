#include "ui.h"
#include "scr_sanctuary.h"
#include "scr_desk.h"

#include <disc/paths.h>
#include <disc/settings.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define MAX_DEPTH 16
#define STATUS_Y 12
#define STATUS_MAX_W 146

static struct entry {
	const struct screen_ops *ops;
	lv_obj_t *scr;
} stack[MAX_DEPTH];
static int depth;
static lv_obj_t *status;
static void status_update(uint32_t evs, void *ctx);

static const struct screen_ops *const all[] = { &scr_home, &scr_folders, &scr_np, &scr_queue, &scr_playlists, &scr_smart_pl, &scr_library, &scr_roulette, &scr_settings, &scr_wifi, &scr_bt, &scr_beam, &scr_eq, &scr_focus, &scr_wrapped, &scr_desk , &scr_booklet };

static void remember(void)
{
	if (depth && stack[depth - 1].ops != &scr_desk)
		state_set("screen", stack[depth - 1].ops->name);
}

static void show(struct entry *e)
{
	if (status)
		lv_obj_align(status, LV_ALIGN_TOP_MID, 0,
			     ui_theme_is_opensky() && e->ops == &scr_home ? 32 :
			     ui_theme_has(UI_THEME_MINIMAL_CHROME) && (e->ops == &scr_home || e->ops == &scr_np) ? 28 :
			     e->ops == &scr_np ? (ui_theme_is_opensky() ? 24 : 18) : STATUS_Y);
	lv_screen_load(e->scr);
	if (ui_theme_is_opensky())
		status_update(0, NULL);
	if (e->ops->shown)
		e->ops->shown(e->scr);
	remember();
}

void nav_push(const struct screen_ops *ops, void *arg)
{
	lv_obj_t *scr;

	if (depth == MAX_DEPTH)
		return;
	scr = ops->create(arg);
	if (!scr)
		return;
	stack[depth++] = (struct entry){ ops, scr };
	show(&stack[depth - 1]);
}

static void pop(void)
{
	lv_obj_t *old = stack[--depth].scr;

	show(&stack[depth - 1]);
	lv_obj_delete(old);
}

bool nav_back(void)
{
	if (opensky_saver_active()) {
		opensky_saver_close();
		return true;
	}
	if (opensky_splash_active()) {
		opensky_splash_skip();
		return true;
	}
	if (opensky_firstrun_active()) {
		opensky_firstrun_dismiss();
		return true;
	}
	if (ui_modal_close())
		return true;
	if (shade_is_open()) {
		shade_close();
		return true;
	}
	if (!depth)
		return false;
	struct entry *top = &stack[depth - 1];
	if (top->ops->back && top->ops->back(top->scr))
		return true;
	if (depth <= 1)
		return false;
	pop();
	return true;
}

void nav_home(void)
{
	ui_modal_close_all();
	shade_close();
	while (depth > 1)
		pop();
}

void nav_open(const struct screen_ops *ops, void *arg)
{
	ui_modal_close_all();
	shade_close();
	if (depth && stack[depth - 1].ops == ops && !arg)
		return;
	while (depth > 1)
		pop();
	if (ops != &scr_home)
		nav_push(ops, arg);
}

void nav_back_or_push(const struct screen_ops *ops)
{
	if (depth >= 2 && stack[depth - 2].ops == ops)
		pop();
	else
		nav_push(ops, NULL);
}

const struct screen_ops *nav_top(void)
{
	return depth ? stack[depth - 1].ops : NULL;
}

const char *nav_describe(char *buf, size_t len)
{
	size_t o = 0;

	buf[0] = 0;
	for (int i = 0; i < depth && o < len; i++)
		o += snprintf(buf + o, len - o, "%s%s", i ? ">" : "", stack[i].ops->name);
	return buf;
}

const char *nav_view(int *level)
{
	struct entry *top = depth ? &stack[depth - 1] : NULL;

	*level = 0;
	return top && top->ops->describe ? top->ops->describe(top->scr, level) : "";
}

bool nav_goto_name(const char *name)
{
	if (!strcmp(name, scr_sanctuary.name)) {
		nav_open(&scr_sanctuary, NULL);
		return true;
	}
	for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++)
		if (!strcmp(all[i]->name, name)) {
			nav_open(all[i], NULL);
			return true;
		}
	return false;
}

static bool time_synced(void)
{
	return access(disc_run_path("time.synced"), F_OK) == 0;
}

static const char *battery_symbol(int cap)
{
	return cap >= 90 ? LV_SYMBOL_BATTERY_FULL : cap >= 65 ? LV_SYMBOL_BATTERY_3 : cap >= 40 ? LV_SYMBOL_BATTERY_2 : cap >= 15 ? LV_SYMBOL_BATTERY_1 : LV_SYMBOL_BATTERY_EMPTY;
}

static void status_text(const char *clock, bool mark, bool glyph, bool powered)
{
	char bat[48] = "", bt[24] = "";
	const char *pre = !strcmp(app.bat.state, "charging") ? LV_SYMBOL_CHARGE : powered ? LV_SYMBOL_USB : "";

	if (app.bat.valid && glyph)
		snprintf(bat, sizeof(bat), "%s%s%s %d%%", pre, pre[0] ? " " : "", battery_symbol(app.bat.cap), app.bat.cap);
	else if (app.bat.valid)
		snprintf(bat, sizeof(bat), "%s%d%%", pre, app.bat.cap);
	if (app.sys.bt_bat >= 0)
		snprintf(bt, sizeof(bt), " " LV_SYMBOL_BLUETOOTH "%d%%", app.sys.bt_bat);
	else if (app.sys.out == OUT_BT)
		snprintf(bt, sizeof(bt), "  " LV_SYMBOL_BLUETOOTH);
	if (app.sys.out == OUT_USB)
		snprintf(bt + strlen(bt), sizeof(bt) - strlen(bt), "  " LV_SYMBOL_USB);
	lv_label_set_text_fmt(status, "%s%s%s%s%s", clock, mark ? "?" : "", !clock[0] ? "" : app.sys.bt_bat >= 0 ? " " : "   ", bat, bt);
	lv_obj_update_layout(status);
}

static void status_update(uint32_t evs, void *ctx)
{
	char clock[16] = "";
	time_t now = time(NULL);
	struct tm tm;
	bool powered = app.bat.valid && strcmp(app.bat.state, "battery"), mark;

	(void)evs;
	(void)ctx;
	if (!app.sys.screen_on)
		return;
	if (ui_theme_is_opensky()) {
		char bat[48] = "";
		const char *pre = !strcmp(app.bat.state, "charging") ? LV_SYMBOL_CHARGE : powered ? LV_SYMBOL_USB : "";

		if (nav_top() == &scr_np) {
			localtime_r(&now, &tm);
			if (tm.tm_year >= 124)
				strftime(clock, sizeof(clock), set_get_bool("time.24h") ? "%H:%M" : "%I:%M", &tm);
			if (app.bat.valid)
				lv_label_set_text_fmt(status, "%s%s%d%%", clock, clock[0] ? "  " : "", app.bat.cap);
			else
				lv_label_set_text(status, clock);
			goto color;
		}
		if (app.bat.valid)
			snprintf(bat, sizeof(bat), "%s%s%s %d%%", pre, pre[0] ? " " : "", battery_symbol(app.bat.cap), app.bat.cap);
		lv_label_set_text_fmt(status, "%s%s%s%s%s", app.sys.wifi_connected ? LV_SYMBOL_WIFI : "",
			app.sys.wifi_connected && (app.sys.bt_dev[0] || app.sys.out == OUT_BT) ? "  " : "",
			app.sys.bt_dev[0] || app.sys.out == OUT_BT ? LV_SYMBOL_BLUETOOTH : "",
			bat[0] && (app.sys.wifi_connected || app.sys.bt_dev[0] || app.sys.out == OUT_BT) ? "  " : "", bat);
		goto color;
	}
	if (ui_theme_has(UI_THEME_MINIMAL_CHROME) && nav_top() == &scr_home) {
		char bat[32] = "";
		const char *pre = !strcmp(app.bat.state, "charging") ? LV_SYMBOL_CHARGE : powered ? LV_SYMBOL_USB : "";
		bool has_radio = app.sys.wifi_connected || app.sys.bt_dev[0] || app.sys.out == OUT_BT;

		if (app.bat.valid)
			snprintf(bat, sizeof(bat), "%s%d%%", pre, app.bat.cap);
		lv_label_set_text_fmt(status, "%s%s%s%s%s",
				      app.sys.wifi_connected ? LV_SYMBOL_WIFI : "",
				      app.sys.wifi_connected && (app.sys.bt_dev[0] || app.sys.out == OUT_BT) ? " " : "",
				      app.sys.bt_dev[0] || app.sys.out == OUT_BT ? LV_SYMBOL_BLUETOOTH : "",
				      bat[0] && has_radio ? "  " : "", bat);
		goto color;
	}
	localtime_r(&now, &tm);
	if (tm.tm_year >= 125 && (time_synced() || strcmp(set_get("lock.unsynced"), "hide")))
		strftime(clock, sizeof(clock), set_get_bool("time.24h") ? "%H:%M" : "%I:%M", &tm);
	mark = clock[0] && !time_synced();
	status_text(clock, mark, true, powered);
	if (lv_obj_get_width(status) > STATUS_MAX_W && powered)
		status_text(clock, mark, false, powered);
	if (lv_obj_get_width(status) > STATUS_MAX_W)
		status_text(clock, false, !powered, powered);
color:
	lv_obj_set_style_text_color(status,
				    !powered && app.bat.valid && app.bat.cap <= 10 ? ui_color_danger()
				    : ui_theme_is_opensky() && nav_top() == &scr_np ? ui_color_sky_text()
				    : ui_theme_has_grad() ? ui_color_header_text()
				    : ui_color_or(0xc0c0c0, ui_color_muted()),
				    0);
}

void status_set_visible(bool on)
{
	if (status)
		lv_obj_set_hidden(status, !on || desk_clock_active());
}

static const struct screen_ops *by_name(const char *name)
{
	for (size_t i = 0; name && i < sizeof(all) / sizeof(all[0]); i++)
		if (!strcmp(all[i]->name, name))
			return all[i];
	return NULL;
}

void nav_start(void)
{
	const char *start = set_get("ui.start_screen");
	const struct screen_ops *target = NULL;
	char reopen[32];

	status = ui_label(lv_layer_top(), &lv_font_montserrat_14, "");
	lv_obj_align(status, LV_ALIGN_TOP_MID, 0, STATUS_Y);
	lv_obj_set_clickable(status, false);
	app_listen(status, EV_BAT | EV_SECOND | EV_SYS | EV_SETTINGS | EV_VOLUME, status_update, NULL);
	lock_init();
	if (strcmp(disc_boot_mode(), "player")) {
		nav_push(&scr_mode, NULL);
		status_update(0, NULL);
		return;
	}
	shade_init();
	if (app.safe_mode)
		target = &scr_folders;
	else if (!strcmp(start, "last"))
		target = by_name(state_get("screen"));
	else
		target = by_name(start);
	snprintf(reopen, sizeof(reopen), "%s", !app.safe_mode && state_get("reopen") ? state_get("reopen") : "");
	state_set("reopen", NULL);
	nav_push(&scr_home, NULL);
	if (reopen[0]) {
		nav_push(&scr_settings, NULL);
		settings_open_page(reopen);
	} else if (target && target != &scr_home) {
		nav_push(target, NULL);
	}
	status_update(0, NULL);
	opensky_firstrun_boot(reopen[0] != 0);
	if (ui_theme_current()->boot_splash)
		ui_theme_current()->boot_splash(reopen[0] != 0);
}
