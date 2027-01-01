/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui_theme.h"
#include "chrono_minimal.h"
#include "cassette_deck.h"
#include "theme_opensky.h"
#include "vinyl_deck.h"

#include <string.h>

lv_obj_t *opensky_np_create(void);
void opensky_np_shown(lv_obj_t *scr);
lv_obj_t *opensky_home_create(void);
void opensky_home_shown(lv_obj_t *scr);

#define SKY_HOOKS \
	.caps = UI_THEME_SKY | UI_THEME_WEATHER_SETTINGS, \
	.now_playing = { opensky_np_create, opensky_np_shown }, \
	.home = { opensky_home_create, opensky_home_shown }, \
	.lock_init = opensky_lock_init, .lock_update = opensky_lock_update, \
	.lock_cover_px = opensky_lock_cover_px, .boot_splash = opensky_splash_boot

const struct ui_theme ui_theme_builtins[UI_THEME_BUILTIN_COUNT] = {
	{
		.id = "discfw-dark", .name = "discFW Dark", .preset = "discfw-dark",
		.caps = UI_THEME_WEATHER_SETTINGS,
	},
	{ .id = "opensky", .name = "Open Sky Auto", SKY_HOOKS },
	{ .id = "opensky-light", .name = "Open Sky Light", .preset = "opensky-light", SKY_HOOKS },
	{ .id = "opensky-dark", .name = "Open Sky Dark", .preset = "opensky-dark", SKY_HOOKS },
	{
		.id = "vinyl-deck", .name = "Vinyl Deck", .preset = "vinyl-deck",
		.caps = UI_THEME_FIXED_ARTWORK | UI_THEME_SOLID_CHROME,
		.now_playing = { vinyl_np_create, vinyl_np_shown },
		.home = { vinyl_home_create, NULL },
		.lock_background = vinyl_lock_background,
		.saver_content = vinyl_saver_content,
		.np_fav_changed = vinyl_player_favorite_changed,
	},
	{
		.id = "chrono-minimal", .name = "Chrono Minimal", .preset = "chrono-minimal",
		.caps = UI_THEME_SOLID_CHROME | UI_THEME_MINIMAL_CHROME,
		.now_playing = { chrono_np_create, chrono_np_shown },
		.home = { chrono_home_create, chrono_home_shown },
		.lock_init = chrono_lock_init,
		.lock_update = chrono_lock_update,
		.lock_cover_px = chrono_lock_cover_px,
		.saver_content = chrono_saver_content,
		.np_fav_changed = chrono_np_favorite_changed,
	},
	{
		.id = "cassette-deck", .name = "Cassette Deck", .preset = "cassette-deck",
		.caps = UI_THEME_FIXED_ARTWORK | UI_THEME_SOLID_CHROME | UI_THEME_SMOKED_CARDS,
		.now_playing = { cassette_np_create, cassette_np_shown },
		.home = { cassette_home_create, cassette_home_shown },
		.lock_background = cassette_lock_background,
		.saver_content = cassette_saver_content,
		.np_fav_changed = cassette_np_favorite_changed,
	},
};

static const struct ui_theme sd = { .id = "sd", .caps = UI_THEME_WEATHER_SETTINGS };

const struct ui_theme *ui_theme_find(const char *id)
{
	if (!id)
		return NULL;
	for (size_t i = 0; i < UI_THEME_BUILTIN_COUNT; ++i)
		if (!strcmp(id, ui_theme_builtins[i].id))
			return &ui_theme_builtins[i];
	return NULL;
}

const struct ui_theme *ui_theme_current(void)
{
	const char *id = discui_opensky_tokens()->id;
	const struct ui_theme *theme = ui_theme_find(id);

	if (theme)
		return theme;
	return id && !strcmp(id, "sd") ? &sd : &ui_theme_builtins[0];
}

bool ui_theme_has(enum ui_theme_capability cap)
{
	return (ui_theme_current()->caps & cap) != 0;
}
