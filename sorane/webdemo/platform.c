/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "mpdc.h"
#include "ui.h"
#include "weather.h"
#include "webdemo.h"

#include <disc/settings.h>
#include <emscripten.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef WEBDEMO_THEME
#define WEBDEMO_THEME "opensky-light"
#endif

static lv_display_t *display;
static _Alignas(64) uint32_t draw[SCR_W * SCR_H];
static bool active = true;
static int rotation;

EM_JS(void, restore_files, (), {
	Module.webdemoStorage(false);
});

EM_JS(void, persist_files, (), {
	Module.webdemoStorage(true);
});

EM_JS(void, present, (const uint8_t *pixels), {
	Module.webdemoPaint(HEAPU8, pixels);
});

EM_JS(void, display_state, (int on, int degrees), {
	Module.webdemoDisplay(on, degrees);
});

EM_JS(void, demo_ready, (), {
	Module.webdemoReady();
});

EM_JS(void, request_reload, (), {
	window.location.reload();
});

static void seed(const char *path, const char *contents)
{
	if (access(path, F_OK) == 0)
		return;
	FILE *f = fopen(path, "w");
	if (f) {
		fputs(contents, f);
		fclose(f);
	}
}

void webdemo_prepare(void)
{
	setenv("DISC_DATA_DIR", "/demo", 1);
	setenv("DISC_MUSIC_ROOT", "/music", 1);
	setenv("DISCUI_FONT", "/assets/IBMPlexSans-Regular.ttf", 1);
	setenv("DISCUI_CJK_FONT", "", 1);
	setenv("DISCUI_SPLASH", "0", 1);
	mkdir("/run", 0755);
	mkdir("/demo", 0755);
	mkdir("/demo/eq", 0755);
	mkdir("/music", 0755);
	restore_files();
	seed(SETTINGS_PATH, "ui.theme=" WEBDEMO_THEME "\n"
	     "weather.enabled=1\nlib.scan=manual\n");
	seed("/run/discfw.missing", "airplay rtp storage usbdac spdif usbhost\n");
	seed("/run/discfw.version", "Sorane Web Demo\n");
	seed("/run/time.synced", "1\n");
}

void webdemo_save_settings(void)
{
	if (settings_save(SETTINGS_PATH) == 0)
		persist_files();
}

EMSCRIPTEN_KEEPALIVE void webdemo_save(void)
{
	state_save();
	favs_save();
	persist_files();
}

_Noreturn void webdemo_reload(void)
{
	webdemo_save();
	request_reload();
	emscripten_cancel_main_loop();
	emscripten_exit_with_live_runtime();
	abort();
}

static void flush(lv_display_t *d, const lv_area_t *area, uint8_t *pixels)
{
	(void)area;
	if (active)
		present(pixels);
	lv_display_flush_ready(d);
}

lv_display_t *disp_create(void)
{
	display = lv_display_create(SCR_W, SCR_H);
	if (!display)
		return NULL;
	lv_display_set_color_format(display, LV_COLOR_FORMAT_XRGB8888);
	lv_display_set_buffers(display, draw, NULL, sizeof(draw), LV_DISPLAY_RENDER_MODE_FULL);
	lv_display_set_flush_cb(display, flush);
	disp_set_rotation(set_get_int("ui.rotation"));
	return display;
}

void disp_set_rotation(int deg)
{
	rotation = (deg % 360 + 360) % 360 / 90 * 90;
	display_state(active, rotation);
}

int disp_rotation(void) { return rotation; }
bool disp_active(void) { return active; }

void disp_set_active(bool on)
{
	active = on;
	lv_display_enable_invalidation(display, on);
	display_state(on, rotation);
	if (on) {
		lv_obj_invalidate(lv_screen_active());
		lv_obj_invalidate(lv_layer_top());
		lv_obj_invalidate(lv_layer_sys());
	}
}

static void apply_scene(void)
{
	const char *theme = set_get("ui.theme");
	int hour = !strcmp(theme, "opensky-light") ? 12 : !strcmp(theme, "opensky-dark") ? 23 : -1;
	int code = 113, temp = 21;
	FILE *f = fopen("/demo/scene", "r");
	if (f) {
		if (fscanf(f, "%d %d", &code, &temp) != 2 || weather_map_code(code) == WX_NONE) {
			code = 113;
			temp = 21;
		}
		fclose(f);
	}
	opensky_sky_set_debug_hour(hour);
	weather_inject(code, temp);
}

static void frame(void)
{
	webdemo_sys_tick();
	webdemo_mpd_tick();
	lv_timer_handler();
}

void webdemo_start(void)
{
	apply_scene();
	frame();
	demo_ready();
	emscripten_set_main_loop(frame, 0, false);
}

EMSCRIPTEN_KEEPALIVE void webdemo_pointer(int x, int y, int pressed)
{
	if (app.sys.screen_on)
		input_inject(x, y, pressed != 0);
}

static bool wake_or_close(void)
{
	if (!app.sys.screen_on) {
		webdemo_power();
		return true;
	}
	if (opensky_saver_active()) {
		opensky_saver_close();
		return true;
	}
	return false;
}

/* Indices are shared with the page controls and keyboard bindings. */
EMSCRIPTEN_KEEPALIVE void webdemo_action(int action)
{
	if (action == 0) {
		webdemo_power();
		return;
	}
	opensky_saver_touch();
	if (action <= 6 && wake_or_close())
		return;
	if (action >= 1 && action <= 5 && app.sys.locked && set_get_bool("lock.buttons"))
		return;
	switch (action) {
	case 1: mpdc_toggle(); break;
	case 2: sysc_send("vol %d", app.sys.volume + 5); ui_volume_overlay(); break;
	case 3: sysc_send("vol %d", app.sys.volume - 5); ui_volume_overlay(); break;
	case 4: mpdc_prev(); break;
	case 5: mpdc_next(); break;
	case 6: nav_back(); break;
	case 7: sysc_set("ui.theme", "opensky-light"); break;
	case 8: sysc_set("ui.theme", "opensky-dark"); break;
	case 9:
	case 10:
	case 11: {
		int code = action == 9 ? 113 : action == 10 ? 302 : 332;
		int temp = action == 9 ? 21 : action == 10 ? 14 : -2;
		FILE *f = fopen("/demo/scene", "w");
		if (f) {
			fprintf(f, "%d %d\n", code, temp);
			fclose(f);
		}
		sysc_set("weather.enabled", "1");
		weather_inject(code, temp);
		break;
	}
	case 12:
		if (!app.sys.screen_on)
			webdemo_power();
		opensky_saver_close();
		sysc_send("screen lock");
		break;
	case 13:
		if (!app.sys.screen_on)
			webdemo_power();
		if (opensky_saver_active())
			opensky_saver_close();
		else
			opensky_saver_open();
		break;
	}
}

EMSCRIPTEN_KEEPALIVE int webdemo_text(unsigned ch)
{
	return app.sys.screen_on && !app.sys.locked && ui_text_key(ch);
}

EMSCRIPTEN_KEEPALIVE int webdemo_key(int code)
{
	static const uint32_t keys[] = {
		0, LV_KEY_ENTER, LV_KEY_BACKSPACE, LV_KEY_DEL,
		LV_KEY_LEFT, LV_KEY_RIGHT, LV_KEY_HOME, LV_KEY_END,
	};

	if (!app.sys.screen_on || app.sys.locked)
		return 0;
	if (code >= 1 && code < (int)(sizeof(keys) / sizeof(*keys)))
		return ui_text_key(keys[code]);
	return 0;
}

EMSCRIPTEN_KEEPALIVE int webdemo_scroll(int dy)
{
	lv_obj_t *list = vlist_top();
	if (!list || !app.sys.screen_on || app.sys.locked || ui_modal_active() || opensky_saver_active())
		return 0;
	int target = vlist_first(list) + dy;
	if (target >= 0 && target < vlist_count(list))
		vlist_scroll_to(list, target, false);
	return 1;
}

void hid_init(void) {}
bool hid_cursor(int *x, int *y) { (void)x; (void)y; return false; }
void dbg_init(void) {}
