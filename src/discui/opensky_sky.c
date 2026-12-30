/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "theme_opensky.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CLOUD_W 46
#define CLOUD_H 28
#define CLOUD_PAD 2

struct sky {
	lv_obj_t *root, *orb, *progress, *stars[5], *clouds[2], *hills[2];
	lv_timer_t *timer;
	bool player, scenery, night_dark;
	unsigned elapsed, total;
	unsigned cover_rgb;
	int phase;
	struct sky *next;
};

static struct sky *player_skies;

static const unsigned sky_top[2][4] = {
	{ 0xF8C9A4, 0x79B9DC, 0xDAC3CB, 0xB4C9DE },
	{ 0x58445B, 0x16395D, 0x44305C, 0x091932 },
};
static const unsigned sky_bottom[2][4] = {
	{ 0xFFF1DC, 0xF3FAFF, 0xF2C4A9, 0xD6E8F1 },
	{ 0x6B4A50, 0x275175, 0x69435F, 0x193C59 },
};

static lv_color_t ui_color_sky(unsigned rgb)
{
	return lv_color_hex(rgb);
}

lv_color_t ui_color_sky_frame(void)
{
	return ui_color_sky(0xFFFFFF);
}

lv_color_t ui_color_sky_ink(void)
{
	return ui_color_sky(0x06324B);
}

lv_color_t ui_color_sky_dim(void)
{
	return ui_color_sky(0x04101C);
}

bool ui_sky_is_dark(void)
{
	time_t now = time(NULL);
	struct tm tm;
	return ui_theme_is_dark() || (localtime_r(&now, &tm) && tm.tm_year >= 124 && (tm.tm_hour < 6 || tm.tm_hour >= 21));
}

lv_color_t ui_color_sky_text(void)
{
	return ui_color_sky(ui_sky_is_dark() ? 0xF7FBFF : 0x06324B);
}

void opensky_sky_player_hide_orb(bool hide)
{
	for (struct sky *s = player_skies; s; s = s->next)
		lv_obj_set_hidden(s->orb, hide);
}

bool opensky_sky_player_orb_hit(struct sky *s, int x, int y)
{
	lv_area_t a;
	if (!s || !s->player || lv_obj_is_hidden(s->orb)) return false;
	lv_obj_get_coords(s->orb, &a);
	return x >= a.x1 - 15 && x <= a.x2 + 15 && y >= a.y1 - 15 && y <= a.y2 + 15;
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

static unsigned mix_rgb(unsigned a, unsigned b, unsigned opacity)
{
	unsigned result = 0;
	for (int shift = 0; shift <= 16; shift += 8) {
		unsigned x = (a >> shift) & 255, y = (b >> shift) & 255;
		result |= ((x * (255 - opacity) + y * opacity + 127) / 255) << shift;
	}
	return result;
}

static double luminance(unsigned rgb)
{
	static double linear[256];
	static bool ready;
	if (!ready) {
		for (int i = 0; i < 256; i++) {
			double c = i / 255.0;
			linear[i] = c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
		}
		ready = true;
	}
	return 0.0722 * linear[rgb & 255] + 0.7152 * linear[(rgb >> 8) & 255] + 0.2126 * linear[(rgb >> 16) & 255];
}

static bool hills_contrast(int dark, int phase, unsigned first, unsigned second, unsigned opacity)
{
	double text = luminance(lv_color_to_u32(ui_color_sky_text()));
	for (int y = 230; y < 360; y += 2) {
		unsigned bg = mix_rgb(sky_top[dark][phase], sky_bottom[dark][phase], y * 255 / 359);
		unsigned variants[] = { bg, mix_rgb(bg, first, opacity), mix_rgb(bg, second, opacity),
			mix_rgb(mix_rgb(bg, first, opacity), second, opacity) };
		for (int layer = 0; layer < 4; layer++) {
			double l = luminance(variants[layer]), hi = l > text ? l : text, lo = l < text ? l : text;
			if ((hi + 0.05) / (lo + 0.05) < 4.5) return false;
		}
	}
	return true;
}

static void sky_hills(struct sky *s, int dark, int phase)
{
	unsigned first = s->cover_rgb, second = mix_rgb(first, lv_color_to_u32(ui_color_accent()), 96);
	unsigned low = 0, high = 70;
	while (low < high) {
		unsigned mid = (low + high + 1) / 2;
		if (hills_contrast(dark, phase, first, second, mid)) low = mid; else high = mid - 1;
	}
	for (int i = 0; i < 2; i++) {
		lv_obj_set_style_bg_color(s->hills[i], ui_color_sky(i ? second : first), 0);
		lv_obj_set_style_bg_opa(s->hills[i], low, 0);
	}
}

static float smin(float a, float b, float k)
{
	float h = fmaxf(k - fabsf(a - b), 0.0f) / k;
	return fminf(a, b) - h * h * k * 0.25f;
}

static const lv_image_dsc_t *cloud_image(void)
{
	static uint8_t buf[CLOUD_W * CLOUD_H * 4];
	static lv_image_dsc_t dsc;
	static bool ready;

	if (!ready) {
		for (int py = 0; py < CLOUD_H; py++) {
			float fy = py + 0.5f - CLOUD_PAD;
			for (int px = 0; px < CLOUD_W; px++) {
				float fx = px + 0.5f - CLOUD_PAD;
				float d0 = hypotf(fx - 8.0f, fy - 15.0f) - 8.0f;
				float d1 = hypotf(fx - 22.0f, fy - 12.0f) - 12.0f;
				float d2 = hypotf(fx - 34.0f, fy - 15.0f) - 8.0f;
				float cx = fx < 11.5f ? 11.5f : (fx > 30.5f ? 30.5f : fx);
				float d3 = hypotf(fx - cx, fy - 18.5f) - 4.5f;
				float d = smin(smin(d0, d1, 2.0f), smin(d2, d3, 2.0f), 2.0f);
				float t = (1.5f - d) / 3.0f;
				uint8_t a;
				uint8_t *p = buf + ((size_t)py * CLOUD_W + px) * 4;
				if (t < 0.0f)
					t = 0.0f;
				else if (t > 1.0f)
					t = 1.0f;
				a = (uint8_t)(255.0f * t * t * (3.0f - 2.0f * t) + 0.5f);
				p[0] = p[1] = p[2] = 255;
				p[3] = a;
			}
		}
		memset(&dsc, 0, sizeof(dsc));
		dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
		dsc.header.cf = LV_COLOR_FORMAT_ARGB8888;
		dsc.header.w = CLOUD_W;
		dsc.header.h = CLOUD_H;
		dsc.header.stride = CLOUD_W * 4;
		dsc.data_size = sizeof(buf);
		dsc.data = buf;
		ready = true;
	}
	return &dsc;
}

static void sky_orb(struct sky *s, int hour, int minute)
{
	double fraction = s->player ? (s->total ? (double)s->elapsed / s->total : 0) :
		(hour % 12 * 60 + minute) / 720.0;
	double angle = (fraction > 1 ? 1 : fraction) * 6.283185307179586;
	lv_obj_set_pos(s->orb, 173 + (int)(168 * sin(angle)), 173 - (int)(168 * cos(angle)));
}

static void sky_update(struct sky *s)
{
	time_t now = time(NULL);
	struct tm *tm = localtime(&now);
	int valid = tm && tm->tm_year + 1900 >= 2024;
	int hour = valid ? tm->tm_hour : 12;
	int phase = hour < 6 ? 3 : hour < 9 ? 0 : hour < 18 ? 1 : hour < 21 ? 2 : 3;
	int dark = ui_theme_is_dark() || (s->night_dark && phase == 3) ? 1 : 0;
	if (phase != s->phase) {
		const lv_image_dsc_t *grad = opensky_grad_image(sky_top[dark][phase], sky_bottom[dark][phase]);
		s->phase = phase;
		lv_obj_set_style_bg_color(s->root, ui_color_sky(sky_top[dark][phase]), 0);
		lv_obj_set_style_bg_image_src(s->root, grad, 0);
		lv_obj_set_style_bg_image_opa(s->root, grad ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
		for (int i = 0; i < 5; i++) lv_obj_set_hidden(s->stars[i], phase != 3);
		if (s->scenery) {
			lv_opa_t cloud_opa = dark ? 64 : (phase == 2 ? 76 : 96);
			for (int i = 0; i < 2; i++) {
				lv_obj_set_hidden(s->clouds[i], phase == 3);
				lv_obj_set_style_image_opa(s->clouds[i], cloud_opa, 0);
			}
			sky_hills(s, dark, phase);
		}
		if (s->player)
			lv_obj_set_style_arc_color(s->progress, phase == 3 && !ui_theme_is_dark() ? ui_color_sky_frame() : ui_color_accent(), LV_PART_INDICATOR);
		lv_obj_set_style_bg_color(s->orb, ui_color_sky(phase == 3 ? 0xF3F4E9 : 0xFFD678), 0);
	}
	if (!s->player) sky_orb(s, hour, valid ? tm->tm_min : 0);
}

static void sky_tick(lv_timer_t *timer)
{
	sky_update(lv_timer_get_user_data(timer));
}

static void sky_delete(lv_event_t *event)
{
	struct sky *s = lv_event_get_user_data(event);
	if (s->player) {
		struct sky **link = &player_skies;
		while (*link && *link != s) link = &(*link)->next;
		if (*link) *link = s->next;
	}
	if (s->timer)
		lv_timer_delete(s->timer);
	free(s);
}

static struct sky *sky_create(lv_obj_t *screen, bool player, bool scenery, bool night_dark)
{
	static const int stars[5][2] = { { 60, 92 }, { 82, 55 }, { 272, 60 }, { 290, 85 }, { 58, 260 } };
	struct sky *s;
	lv_obj_t *ring;
	if (!screen || !(s = calloc(1, sizeof(*s))))
		return NULL;
	s->player = player;
	s->scenery = scenery;
	s->night_dark = night_dark;
	if (player) {
		s->next = player_skies;
		player_skies = s;
	}
	s->phase = -1;
	s->cover_rgb = lv_color_to_u32(ui_color_accent());
	s->root = lv_obj_create(screen);
	lv_obj_remove_style_all(s->root);
	lv_obj_set_clickable(s->root, false);
	lv_obj_set_scrollable(s->root, false);
	lv_obj_set_pos(s->root, 0, 0);
	lv_obj_set_size(s->root, 360, 360);
	lv_obj_set_style_bg_opa(s->root, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_grad_dir(s->root, LV_GRAD_DIR_NONE, 0);
	lv_obj_move_to_index(s->root, 0);
	if (scenery) {
		s->hills[0] = sky_shape(s->root, -110, 255, 440, 0xFFFFFF);
		s->hills[1] = sky_shape(s->root, -10, 290, 440, 0xFFFFFF);
		for (int c = 0; c < 2; c++) {
			int x = c ? (player ? 262 : 238) : (player ? 56 : 80);
			int y = player ? 74 : 49;
			lv_obj_t *img = lv_image_create(s->root);
			lv_image_set_src(img, cloud_image());
			lv_obj_set_pos(img, x - CLOUD_PAD, y - 7 - CLOUD_PAD);
			lv_obj_set_clickable(img, false);
			s->clouds[c] = img;
		}
	}
	ring = sky_shape(s->root, 12, 12, 336, 0xFFFFFF);
	lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(ring, 1, 0);
	lv_obj_set_style_border_color(ring, ui_color_sky(0xFFFFFF), 0);
	lv_obj_set_style_border_opa(ring, LV_OPA_60, 0);
	for (int i = 0; i < 5; i++)
		s->stars[i] = sky_shape(s->root, stars[i][0], stars[i][1], 3, 0xFFFFFF);
	if (player) {
		s->progress = lv_arc_create(s->root);
		lv_obj_set_size(s->progress, 336, 336);
		lv_obj_center(s->progress);
		lv_arc_set_rotation(s->progress, 270);
		lv_arc_set_bg_angles(s->progress, 0, 360);
		lv_arc_set_range(s->progress, 0, 1000);
		lv_obj_set_style_arc_opa(s->progress, LV_OPA_TRANSP, LV_PART_MAIN);
		lv_obj_set_style_arc_width(s->progress, 4, LV_PART_INDICATOR);
		lv_obj_set_style_arc_color(s->progress, ui_color_accent(), LV_PART_INDICATOR);
		lv_obj_set_style_bg_opa(s->progress, LV_OPA_TRANSP, LV_PART_KNOB);
		lv_obj_set_clickable(s->progress, false);
	}
	s->orb = sky_shape(s->root, 0, 0, 14, 0xFFD678);
	lv_obj_set_style_shadow_width(s->orb, 4, 0);
	lv_obj_set_style_shadow_spread(s->orb, 0, 0);
	lv_obj_set_style_shadow_color(s->orb, ui_color_sky(0xFFDFA2), 0);
	lv_obj_set_style_shadow_opa(s->orb, LV_OPA_50, 0);
	sky_update(s);
	s->timer = lv_timer_create(sky_tick, player ? 1000 : 60000, s);
	lv_obj_add_event_cb(s->root, sky_delete, LV_EVENT_DELETE, s);
	return s;
}

void opensky_sky_create(lv_obj_t *screen)
{
	(void)sky_create(screen, false, false, false);
}

void opensky_sky_create_no_orb(lv_obj_t *screen)
{
	struct sky *s = sky_create(screen, false, false, false);
	if (s)
		lv_obj_set_hidden(s->orb, true);
}

struct sky *opensky_sky_lock_create(lv_obj_t *screen)
{
	return sky_create(screen, false, true, true);
}

struct sky *opensky_sky_player_create(lv_obj_t *screen)
{
	return sky_create(screen, true, true, true);
}

void opensky_sky_refresh(struct sky *s)
{
	if (s)
		sky_update(s);
}

void opensky_sky_player_progress(struct sky *s, unsigned elapsed, unsigned total)
{
	if (!s || !s->player)
		return;
	s->elapsed = elapsed;
	s->total = total;
	lv_arc_set_value(s->progress, total ? (int)((uint64_t)LV_MIN(elapsed, total) * 1000 / total) : 0);
	sky_orb(s, 0, 0);
}

void opensky_sky_player_cover(struct sky *s, const lv_image_dsc_t *cover)
{
	uint64_t r = 0, g = 0, b = 0, count = 0;
	if (!s || !s->player) return;
	if (cover && cover->data && cover->header.cf == LV_COLOR_FORMAT_ARGB8888 && cover->header.w && cover->header.h &&
	    cover->header.stride >= cover->header.w * 4 && (uint64_t)cover->header.stride * cover->header.h <= cover->data_size) {
		for (unsigned y = 0; y < 8; y++) for (unsigned x = 0; x < 8; x++) {
			const uint8_t *p = cover->data + (size_t)(y * cover->header.h / 8) * cover->header.stride + (x * cover->header.w / 8) * 4;
			if (p[3]) { b += p[0]; g += p[1]; r += p[2]; count++; }
		}
	}
	s->cover_rgb = count ? (unsigned)(r / count) << 16 | (unsigned)(g / count) << 8 | (unsigned)(b / count) : lv_color_to_u32(ui_color_accent());
	if (s->phase >= 0) sky_hills(s, ui_theme_is_dark() || s->phase == 3 ? 1 : 0, s->phase);
}
