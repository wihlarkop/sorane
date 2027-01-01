/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "vinyl_deck.h"
#include "ui.h"
#include "lang.h"

#include <disc/paths.h>
#include <disc/settings.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define RECORD_PX 360
#define RECORD_R 178
#define CENTER (RECORD_PX / 2)

static uint16_t *record_pixels;
static lv_image_dsc_t record_image;
static unsigned record_users;

static uint16_t rgb565(unsigned r, unsigned g, unsigned b)
{
	return (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3);
}

static bool make_record(void)
{
	record_pixels = malloc(RECORD_PX * RECORD_PX * sizeof(*record_pixels));
	if (!record_pixels)
		return false;

	for (int y = 0; y < RECORD_PX; ++y) {
		int dy = y - CENTER, r = CENTER * 2;

		/* Track the integer radius while walking toward the centre. Mirror the
		 * two halves geometrically, with a fixed diagonal reflection. */
		for (int x = 0; x <= CENTER; ++x) {
			int dx = CENTER - x, dist = dx * dx + dy * dy;

			while (r * r > dist)
				--r;
			for (int side = 0; side < 2; ++side) {
				int px = side ? CENTER + dx : x;
				int across = abs((px - CENTER) + dy * 2);
				int sheen = LV_MAX(0, 120 - across) / 7;
				int groove = r % 4 == 0 ? 5 : r % 4 == 1 ? -3 : 0;
				int base = r >= 173 ? 13 : r >= 166 ? 24 : r < 72 ? 18 : 20 + groove;
				int value = base + (r < 166 ? sheen : sheen / 3);

				if (px < RECORD_PX)
					record_pixels[y * RECORD_PX + px] = r < RECORD_R ?
						rgb565(value + 3, value + 1, value) :
						rgb565(52 + y % 3 * 3, 37 + y % 3 * 3, 29 + y % 3 * 3);
			}
		}
	}
	for (int i = 0; i < 96; ++i) {
		double a = 2 * M_PI * i / 96;
		int x = CENTER + (int)lround(cos(a) * 170);
		int y = CENTER + (int)lround(sin(a) * 170);
		uint16_t dot = i % 4 == 0 ? rgb565(105, 79, 52) : rgb565(71, 59, 47);

		record_pixels[y * RECORD_PX + x] = dot;
		record_pixels[y * RECORD_PX + x + 1] = dot;
		record_pixels[(y + 1) * RECORD_PX + x] = dot;
		record_pixels[(y + 1) * RECORD_PX + x + 1] = dot;
	}
	record_image = (lv_image_dsc_t) {
		.header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
			.w = RECORD_PX, .h = RECORD_PX, .stride = RECORD_PX * 2 },
		.data_size = RECORD_PX * RECORD_PX * 2,
		.data = (const uint8_t *)record_pixels,
	};
	return true;
}

static void record_deleted(lv_event_t *e)
{
	(void)e;
	if (--record_users == 0) {
#if defined(LV_CACHE_DEF_SIZE) && LV_CACHE_DEF_SIZE > 0
		lv_image_cache_drop(&record_image);
#endif
		free(record_pixels);
		record_pixels = NULL;
	}
}

void vinyl_record_create(lv_obj_t *parent)
{
	if (!record_pixels && !make_record())
		return;
	lv_obj_t *image = lv_image_create(parent);

	++record_users;
	lv_image_set_src(image, &record_image);
	lv_obj_set_clickable(image, false);
	lv_obj_add_event_cb(image, record_deleted, LV_EVENT_DELETE, NULL);
}

static lv_obj_t *block(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color)
{
	lv_obj_t *o = lv_obj_create(parent);

	lv_obj_remove_style_all(o);
	lv_obj_set_pos(o, x, y);
	lv_obj_set_size(o, w, h);
	lv_obj_set_scrollable(o, false);
	lv_obj_set_clickable(o, false);
	lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
	lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
	return o;
}

void vinyl_lock_background(lv_obj_t *root)
{
	static const lv_point_precise_t parked_arm[] = { { 269, 91 }, { 303, 210 } };
	lv_obj_t *arm;

	vinyl_record_create(root);
	lv_obj_t *dim = block(root, 0, 0, SCR_W, SCR_H, 0x080605);

	lv_obj_set_style_bg_opa(dim, 166, 0);
	lv_obj_set_style_radius(block(root, 116, 116, 128, 128, 0x221911), LV_RADIUS_CIRCLE, 0);
	arm = lv_line_create(root);
	lv_obj_remove_style_all(arm);
	lv_obj_set_size(arm, SCR_W, SCR_H);
	lv_obj_set_clickable(arm, false);
	lv_obj_set_style_line_color(arm, lv_color_hex(0x46382C), 0);
	lv_obj_set_style_line_width(arm, 5, 0);
	lv_obj_set_style_line_rounded(arm, true, 0);
	lv_line_set_points(arm, parked_arm, 2);
	lv_obj_set_style_radius(block(root, 257, 79, 24, 24, 0x534437), LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_radius(block(root, 266, 88, 6, 6, 0x957655), LV_RADIUS_CIRCLE, 0);
}

static void saver_clock(uint32_t evs, void *ctx)
{
	lv_obj_t *label = ctx;
	char text[16];
	time_t now = time(NULL);
	struct tm tm;

	(void)evs;
	if (!app.sys.screen_on || app.sys.shutting_down)
		return;
	if (!localtime_r(&now, &tm) || tm.tm_year < 125)
		snprintf(text, sizeof(text), "--:--");
	else
		strftime(text, sizeof(text), set_get_bool("time.24h") ? "%H:%M" : "%I:%M", &tm);
	if (strcmp(lv_label_get_text(label), text))
		lv_label_set_text(label, text);
}

void vinyl_saver_content(lv_obj_t *root)
{
	vinyl_lock_background(root);
	lv_obj_t *clock = ui_label(root, app.font.clock, "");

	lv_obj_set_style_text_color(clock, ui_color_text(), 0);
	lv_obj_center(clock);
	saver_clock(0, clock);
	app_listen(root, EV_SECOND | EV_SETTINGS, saver_clock, clock);
}

static const struct sleeve {
	const char *title, *icon;
	const struct screen_ops *screen;
} sleeves[] = {
	{ "Playing", LV_SYMBOL_PLAY, &scr_np },
	{ "Library", LV_SYMBOL_AUDIO, &scr_library },
	{ "Albums", LV_SYMBOL_IMAGE, NULL },
	{ "Favorites", LV_SYMBOL_OK, NULL },
	{ "Playlists", LV_SYMBOL_FILE, &scr_playlists },
	{ "Folders", LV_SYMBOL_DIRECTORY, &scr_folders },
	{ "Queue", LV_SYMBOL_LIST, &scr_queue },
	{ "Connect", LV_SYMBOL_BLUETOOTH, NULL },
	{ "Settings", LV_SYMBOL_SETTINGS, &scr_settings },
};

static void connect_pick(int index, void *ctx)
{
	static const struct screen_ops *const screens[] = { &scr_mode, &scr_bt, &scr_beam, &scr_wifi };

	(void)ctx;
	if (index >= 0 && index < (int)(sizeof(screens) / sizeof(screens[0])))
		nav_push(screens[index], NULL);
}

static void sleeve_clicked(lv_event_t *e)
{
	const struct sleeve *sleeve = lv_event_get_user_data(e);

	if (sleeve->screen)
		nav_push(sleeve->screen, NULL);
	else if (sleeve == &sleeves[2] || sleeve == &sleeves[3])
		library_open_category(sleeve == &sleeves[2]);
	else {
		const char *items[] = { tr("Audio source"), tr("Bluetooth"), tr("Beam"), tr("Wi-Fi") };

		ui_menu(tr("Connect"), items, 4, connect_pick, NULL);
	}
}

lv_obj_t *vinyl_home_create(void)
{
	lv_obj_t *scr = ui_screen(tr("Home"), NULL);

	for (int i = 0; i < (int)(sizeof(sleeves) / sizeof(sleeves[0])); ++i) {
		int row = i / 3, col = i % 3, x = 50 + col * 88, y = 77 + row * 69;
		lv_obj_t *sleeve = lv_button_create(scr);
		lv_obj_t *icon, *title;

		if (col == 0) {
			block(scr, 46, y + 51, 268, 11, 0x4D392B);
			block(scr, 46, y + 51, 268, 2, 0x795A40);
		}
		lv_obj_remove_style_all(sleeve);
		lv_obj_set_pos(sleeve, x, y);
		lv_obj_set_size(sleeve, 84, 58);
		lv_obj_set_style_radius(sleeve, 3, 0);
		lv_obj_set_style_bg_color(sleeve, col == 1 ? ui_color_raised() : ui_color_surface(), 0);
		lv_obj_set_style_bg_opa(sleeve, LV_OPA_COVER, 0);
		lv_obj_set_style_bg_color(sleeve, ui_color_accent_soft(), LV_STATE_PRESSED);
		lv_obj_set_style_border_color(sleeve, ui_color_border(), 0);
		lv_obj_set_style_border_width(sleeve, 1, 0);
		lv_obj_set_scrollable(sleeve, false);
		lv_obj_add_event_cb(sleeve, sleeve_clicked, LV_EVENT_CLICKED, (void *)&sleeves[i]);
		block(sleeve, 4, 4, 2, 48, col == 1 ? 0xBA8553 : 0x84644F);
		icon = ui_label(sleeve, &lv_font_montserrat_20, sleeves[i].icon);
		lv_obj_set_style_text_color(icon, ui_color_accent(), 0);
		lv_obj_align(icon, LV_ALIGN_TOP_MID, 2, 6);
		title = ui_label(sleeve, app.font.s, tr(sleeves[i].title));
		lv_obj_set_size(title, 74, lv_font_get_line_height(app.font.s));
		lv_obj_set_style_text_color(title, ui_color_text(), 0);
		lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
		lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
		lv_obj_align(title, LV_ALIGN_BOTTOM_MID, 2, -5);
	}
	return scr;
}
