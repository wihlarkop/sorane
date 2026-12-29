/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "theme_opensky.h"

#include <math.h>
#include <stdlib.h>
#include <time.h>

struct sky {
	lv_obj_t *root, *orb, *stars[5];
	lv_timer_t *timer;
};

static lv_color_t ui_color_sky(unsigned rgb)
{
	return lv_color_hex(rgb);
}

static lv_obj_t *sky_shape(lv_obj_t *parent, int x, int y, int size, unsigned color)
{
	lv_obj_t *o = lv_obj_create(parent);
	lv_obj_remove_style_all(o);
	lv_obj_set_clickable(o, false);
	lv_obj_set_scrollable(o, false);
	lv_obj_set_pos(o, x, y);
	lv_obj_set_size(o, size, size);
	lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(o, ui_color_sky(color), 0);
	lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
	return o;
}

static void sky_update(struct sky *s)
{
	time_t now = time(NULL);
	struct tm *tm = localtime(&now);
	int valid = tm && tm->tm_year + 1900 >= 2024;
	int hour = valid ? tm->tm_hour : 12;
	int phase = hour < 6 ? 3 : hour < 9 ? 0 : hour < 18 ? 1 : hour < 21 ? 2 : 3;
	/* Keep the token family chosen at startup until the next UI start. */
	static const unsigned top[2][4] = {
		{ 0xF8C9A4, 0x79B9DC, 0xDAC3CB, 0xB4C9DE },
		{ 0x58445B, 0x16395D, 0x44305C, 0x091932 },
	};
	static const unsigned bottom[2][4] = {
		{ 0xFFF1DC, 0xF3FAFF, 0xF2C4A9, 0xD6E8F1 },
		{ 0x6B4A50, 0x275175, 0x69435F, 0x193C59 },
	};
	int dark = ui_theme_is_dark() ? 1 : 0;
	lv_obj_set_style_bg_color(s->root, ui_color_sky(top[dark][phase]), 0);
	lv_obj_set_style_bg_grad_color(s->root, ui_color_sky(bottom[dark][phase]), 0);
	for (int i = 0; i < 5; i++) {
		lv_obj_set_hidden(s->stars[i], phase != 3);
	}
	if (!valid) {
		lv_obj_set_hidden(s->orb, true);
	} else {
		double angle = ((hour * 60 + tm->tm_min) / 1440.0) * 6.283185307179586 + 1.570796326794897;
		int x = 168 + (int)(145 * cos(angle));
		int y = 168 + (int)(145 * sin(angle));
		if (y < 95 && x > 60 && x < 276) {
			x = x < 168 ? 55 : 281;
			y = 75;
		}
		lv_obj_set_pos(s->orb, x, y);
		lv_obj_set_style_bg_color(s->orb, ui_color_sky(phase == 3 ? 0xF3F4E9 : 0xFFD678), 0);
		lv_obj_set_hidden(s->orb, false);
	}
}

static void sky_tick(lv_timer_t *timer)
{
	sky_update(lv_timer_get_user_data(timer));
}

static void sky_delete(lv_event_t *event)
{
	struct sky *s = lv_event_get_user_data(event);
	if (s->timer)
		lv_timer_delete(s->timer);
	free(s);
}

void opensky_sky_create(lv_obj_t *screen)
{
	static const int stars[5][2] = { { 60, 92 }, { 82, 55 }, { 290, 85 }, { 310, 142 }, { 48, 176 } };
	struct sky *s;
	lv_obj_t *ring;
	if (!screen || !(s = calloc(1, sizeof(*s))))
		return;
	s->root = lv_obj_create(screen);
	lv_obj_remove_style_all(s->root);
	lv_obj_set_clickable(s->root, false);
	lv_obj_set_scrollable(s->root, false);
	lv_obj_set_pos(s->root, 0, 0);
	lv_obj_set_size(s->root, 360, 360);
	lv_obj_set_style_bg_opa(s->root, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_grad_dir(s->root, LV_GRAD_DIR_VER, 0);
	lv_obj_move_to_index(s->root, 0);
	ring = sky_shape(s->root, 5, 5, 350, 0xFFFFFF);
	lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(ring, 1, 0);
	lv_obj_set_style_border_color(ring, ui_color_sky(0xFFFFFF), 0);
	lv_obj_set_style_border_opa(ring, LV_OPA_40, 0);
	for (int i = 0; i < 5; i++)
		s->stars[i] = sky_shape(s->root, stars[i][0], stars[i][1], 3, 0xFFFFFF);
	s->orb = sky_shape(s->root, 0, 0, 24, 0xFFD678);
	lv_obj_set_style_shadow_width(s->orb, 18, 0);
	lv_obj_set_style_shadow_color(s->orb, ui_color_sky(0xFFDFA2), 0);
	lv_obj_set_style_shadow_opa(s->orb, LV_OPA_50, 0);
	sky_update(s);
	s->timer = lv_timer_create(sky_tick, 60000, s);
	lv_obj_add_event_cb(s->root, sky_delete, LV_EVENT_DELETE, s);
}
