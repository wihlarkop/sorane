/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <lvgl/lvgl.h>
#include <stdbool.h>

enum ui_theme_capability {
	UI_THEME_SKY = 1 << 0,
	UI_THEME_WEATHER_SETTINGS = 1 << 1,
	UI_THEME_FIXED_ARTWORK = 1 << 2,
	UI_THEME_SOLID_CHROME = 1 << 3,
	UI_THEME_MINIMAL_CHROME = 1 << 4,
	UI_THEME_SMOKED_CARDS = 1 << 5,
};

struct ui_theme_screen {
	lv_obj_t *(*create)(void);
	void (*shown)(lv_obj_t *screen);
};

struct ui_theme {
	const char *id;
	const char *name;
	const char *preset; /* NULL for automatic Open Sky and SD tokens. */
	unsigned caps;
	struct ui_theme_screen now_playing, home;
	void (*lock_init)(void);
	void (*lock_update)(void);
	int (*lock_cover_px)(int *y);
	void (*lock_background)(lv_obj_t *root);
	void (*saver_content)(lv_obj_t *root);
	void (*boot_splash)(bool reopen);
	void (*np_fav_changed)(lv_obj_t *scr);
};

#define UI_THEME_BUILTIN_COUNT 7

extern const struct ui_theme ui_theme_builtins[UI_THEME_BUILTIN_COUNT];
const struct ui_theme *ui_theme_find(const char *id);
const struct ui_theme *ui_theme_current(void);
bool ui_theme_has(enum ui_theme_capability cap);
