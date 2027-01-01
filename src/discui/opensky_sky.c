/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "theme_opensky.h"
#include "app.h"
#include "weather.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CLOUD_W 46
#define CLOUD_H 28
#define CLOUD_PAD 2
#define CLOUD_LG_W 72
#define CLOUD_LG_H 36
#define FOG_W 200
#define FOG_H 20
#define BOLT_W 24
#define BOLT_H 40
#define ICE_SZ 10
#define GLOW_SZ 56
#define CRESCENT_SZ 12
#define N_STARS 8
#define N_WX_CLOUDS 4
#define N_WX_FOG 3
#define N_WX_DROPS 10
#define N_WX_FLAKES 10
#define N_WX_BOLTS 2

struct sky {
	lv_obj_t *root, *orb, *progress, *stars[N_STARS], *clouds[2], *hills[2];
	lv_obj_t *wx_glow, *wx_flash, *meteor, *wx_clouds[N_WX_CLOUDS], *wx_fog[N_WX_FOG];
	lv_obj_t *wx_drops[N_WX_DROPS], *wx_flakes[N_WX_FLAKES], *wx_ice[N_WX_FLAKES], *wx_bolts[N_WX_BOLTS];
	lv_point_precise_t drop_pts[N_WX_DROPS][2];
	lv_point_precise_t meteor_pts[2];
	lv_timer_t *timer, *anim_timer;
	bool player, scenery, night_dark, was_visible;
	unsigned elapsed, total;
	unsigned cover_rgb, top_rgb, bot_rgb;
	int phase, dark, sleep_step;
	enum weather_mood mood;
	int n_drops, n_flakes, n_ice, n_fog, n_bolts;
	float drop_x[N_WX_DROPS], drop_y[N_WX_DROPS], drop_len[N_WX_DROPS], drop_vy[N_WX_DROPS];
	float flake_x[N_WX_FLAKES], flake_y[N_WX_FLAKES], flake_vy[N_WX_FLAKES], flake_phase[N_WX_FLAKES];
	float fog_base_x[N_WX_FOG], fog_base_y[N_WX_FOG];
	float particle_speed, fog_phase;
	int64_t next_flash_ms, flash_start_ms;
	int64_t next_meteor_ms, meteor_start_ms;
	int meteor_x0, meteor_y0, meteor_dx, meteor_dy;
	uint32_t rng;
	struct sky *next;
};

static struct sky *player_skies;
static int debug_hour = -1;

static const unsigned sky_top[2][4] = {
	{ 0xF8C9A4, 0x79B9DC, 0xDAC3CB, 0xB4C9DE },
	{ 0x58445B, 0x16395D, 0x44305C, 0x091932 },
};
static const unsigned sky_bottom[2][4] = {
	{ 0xFFF1DC, 0xF3FAFF, 0xF2C4A9, 0xD6E8F1 },
	{ 0x6B4A50, 0x275175, 0x69435F, 0x193C59 },
};

static const unsigned wx_top[2][WX_MOOD_COUNT] = {
	{ 0x79B9DC, 0x6EB4E0, 0x84BBD9, 0x9BB5C9, 0xA6B5C2, 0xB8C7D1, 0x95B2C7,
	  0x83A4BE, 0x7898B2, 0x8B94B5, 0x8FAEC2, 0x8EB8D1, 0xA2C0D9, 0xAEC2D4 },
	{ 0x091932, 0x07162E, 0x112744, 0x19293D, 0x1B2430, 0x212D38, 0x16293D,
	  0x112238, 0x0D1A2E, 0x191830, 0x13283A, 0x102942, 0x162A44, 0x1B2C42 },
};
static const unsigned wx_bot[2][WX_MOOD_COUNT] = {
	{ 0xF3FAFF, 0xEBF7FF, 0xEEF5FA, 0xE3ECF2, 0xDCE3E8, 0xEBF0F2, 0xDCE7EE,
	  0xCFDCE6, 0xC3D1DD, 0xCFCBD9, 0xDCE9EF, 0xE2F2FA, 0xEDF4FA, 0xE9EFF5 },
	{ 0x193C59, 0x163959, 0x244261, 0x2B4157, 0x2F3B4A, 0x384654, 0x294259,
	  0x223B54, 0x1C314A, 0x2D2A4A, 0x264457, 0x224966, 0x294666, 0x30455E },
};

static float clamp01f(float v)
{
	return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

static uint8_t smooth_alpha(float d, float half_aa)
{
	float t = clamp01f((half_aa - d) / (2.0f * half_aa));
	return (uint8_t)(255.0f * t * t * (3.0f - 2.0f * t) + 0.5f);
}

static float seg_dist(float px, float py, float ax, float ay, float bx, float by)
{
	float vx = bx - ax, vy = by - ay;
	float len2 = vx * vx + vy * vy;
	float t = len2 > 0.0f ? clamp01f(((px - ax) * vx + (py - ay) * vy) / len2) : 0.0f;
	return hypotf(px - (ax + t * vx), py - (ay + t * vy));
}

static lv_color_t ui_color_sky(unsigned rgb)
{
	return lv_color_hex(rgb);
}

static int effective_hour(int *minute_out)
{
	time_t now = time(NULL);
	struct tm tm;
	bool valid = localtime_r(&now, &tm) && tm.tm_year >= 124;

	if (minute_out)
		*minute_out = debug_hour >= 0 ? 0 : (valid ? tm.tm_min : 0);
	if (debug_hour >= 0)
		return debug_hour;
	return valid ? tm.tm_hour : 12;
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
	int hour = effective_hour(NULL);
	return ui_theme_is_dark() || hour < 6 || hour >= 21;
}

lv_color_t ui_color_sky_text(void)
{
	return ui_color_sky(ui_sky_is_dark() ? 0xF7FBFF : 0x06324B);
}

void opensky_sky_set_debug_hour(int hour)
{
	debug_hour = (hour >= 0 && hour <= 23) ? hour : -1;
	app_notify(EV_WEATHER);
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

static double contrast_ratio(unsigned a, unsigned b)
{
	double la = luminance(a), lb = luminance(b);
	double hi = la > lb ? la : lb, lo = la < lb ? la : lb;
	return (hi + 0.05) / (lo + 0.05);
}

static unsigned clamp_sky_contrast(int dark, unsigned bg)
{
	unsigned text = dark ? 0xF7FBFF : 0x06324B;
	unsigned safe = dark ? 0x091932 : 0xF3FAFF;
	unsigned lo = 0, hi = 255;

	if (contrast_ratio(bg, text) >= 4.5)
		return bg;
	while (lo < hi) {
		unsigned mid = (lo + hi) / 2;
		if (contrast_ratio(mix_rgb(bg, safe, mid), text) >= 4.5)
			hi = mid;
		else
			lo = mid + 1;
	}
	return mix_rgb(bg, safe, lo);
}

static bool hills_contrast(unsigned top, unsigned bot, int dark, unsigned first, unsigned second, unsigned opacity)
{
	double text = luminance(dark ? 0xF7FBFF : 0x06324B);
	for (int y = 230; y < 360; y += 2) {
		unsigned bg = mix_rgb(top, bot, (unsigned)(y * 255 / 359));
		unsigned variants[] = { bg, mix_rgb(bg, first, opacity), mix_rgb(bg, second, opacity),
			mix_rgb(mix_rgb(bg, first, opacity), second, opacity) };
		for (int layer = 0; layer < 4; layer++) {
			double l = luminance(variants[layer]), hi = l > text ? l : text, lo = l < text ? l : text;
			if ((hi + 0.05) / (lo + 0.05) < 4.5) return false;
		}
	}
	return true;
}

static void sky_hills(struct sky *s, int dark)
{
	unsigned first = s->cover_rgb, second = mix_rgb(first, lv_color_to_u32(ui_color_accent()), 96);
	unsigned low = 0, high = 70;
	while (low < high) {
		unsigned mid = (low + high + 1) / 2;
		if (hills_contrast(s->top_rgb, s->bot_rgb, dark, first, second, mid)) low = mid; else high = mid - 1;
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

static void init_dsc(lv_image_dsc_t *dsc, uint8_t *buf, uint32_t w, uint32_t h, uint32_t size)
{
	memset(dsc, 0, sizeof(*dsc));
	dsc->header.magic = LV_IMAGE_HEADER_MAGIC;
	dsc->header.cf = LV_COLOR_FORMAT_ARGB8888;
	dsc->header.w = w;
	dsc->header.h = h;
	dsc->header.stride = w * 4;
	dsc->data_size = size;
	dsc->data = buf;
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
				uint8_t *p = buf + ((size_t)py * CLOUD_W + px) * 4;
				p[0] = p[1] = p[2] = 255;
				p[3] = smooth_alpha(d, 1.5f);
			}
		}
		init_dsc(&dsc, buf, CLOUD_W, CLOUD_H, sizeof(buf));
		ready = true;
	}
	return &dsc;
}

static const lv_image_dsc_t *cloud_lg_image(void)
{
	static uint8_t buf[CLOUD_LG_W * CLOUD_LG_H * 4];
	static lv_image_dsc_t dsc;
	static bool ready;

	if (!ready) {
		for (int py = 0; py < CLOUD_LG_H; py++) {
			float fy = py + 0.5f - 2.0f;
			for (int px = 0; px < CLOUD_LG_W; px++) {
				float fx = px + 0.5f - 2.0f;
				float d0 = hypotf(fx - 14.0f, fy - 20.0f) - 10.5f;
				float d1 = hypotf(fx - 29.0f, fy - 14.0f) - 13.0f;
				float d2 = hypotf(fx - 46.0f, fy - 16.0f) - 11.5f;
				float d3 = hypotf(fx - 56.0f, fy - 21.0f) - 9.0f;
				float bx = fx < 16.0f ? 16.0f : (fx > 54.0f ? 54.0f : fx);
				float d4 = hypotf(fx - bx, fy - 24.5f) - 5.5f;
				float d = smin(smin(d0, d1, 2.5f), smin(smin(d2, d3, 2.5f), d4, 2.5f), 2.5f);
				uint8_t *p = buf + ((size_t)py * CLOUD_LG_W + px) * 4;
				p[0] = p[1] = p[2] = 255;
				p[3] = smooth_alpha(d, 1.5f);
			}
		}
		init_dsc(&dsc, buf, CLOUD_LG_W, CLOUD_LG_H, sizeof(buf));
		ready = true;
	}
	return &dsc;
}

static const lv_image_dsc_t *fog_band_image(void)
{
	static uint8_t buf[FOG_W * FOG_H * 4];
	static lv_image_dsc_t dsc;
	static bool ready;

	if (!ready) {
		for (int py = 0; py < FOG_H; py++) {
			float sy = sinf((py + 0.5f) * 3.14159265f / FOG_H);
			float wy = sy * sy;
			for (int px = 0; px < FOG_W; px++) {
				float sx = sinf((px + 0.5f) * 3.14159265f / FOG_W);
				float wx = sx * sqrtf(sx);
				uint8_t *p = buf + ((size_t)py * FOG_W + px) * 4;
				p[0] = p[1] = p[2] = 255;
				p[3] = (uint8_t)(215.0f * wx * wy + 0.5f);
			}
		}
		init_dsc(&dsc, buf, FOG_W, FOG_H, sizeof(buf));
		ready = true;
	}
	return &dsc;
}

static const lv_image_dsc_t *bolt_image(void)
{
	static uint8_t buf[BOLT_W * BOLT_H * 4];
	static lv_image_dsc_t dsc;
	static bool ready;

	if (!ready) {
		for (int py = 0; py < BOLT_H; py++) {
			float fy = py + 0.5f;
			for (int px = 0; px < BOLT_W; px++) {
				float fx = px + 0.5f;
				float d0 = seg_dist(fx, fy, 14.5f, 3.0f, 7.0f, 19.5f) - 2.3f;
				float d1 = seg_dist(fx, fy, 7.0f, 19.5f, 15.0f, 19.5f) - 2.1f;
				float d2 = seg_dist(fx, fy, 15.0f, 19.5f, 9.0f, 36.5f) - 1.6f;
				float d = fminf(d0, fminf(d1, d2));
				uint8_t *p = buf + ((size_t)py * BOLT_W + px) * 4;
				p[0] = 0x80;
				p[1] = 0xE6;
				p[2] = 0xFF;
				p[3] = smooth_alpha(d, 0.9f);
			}
		}
		init_dsc(&dsc, buf, BOLT_W, BOLT_H, sizeof(buf));
		ready = true;
	}
	return &dsc;
}

static const lv_image_dsc_t *ice_image(void)
{
	static uint8_t buf[ICE_SZ * ICE_SZ * 4];
	static lv_image_dsc_t dsc;
	static bool ready;

	if (!ready) {
		for (int py = 0; py < ICE_SZ; py++) {
			float fy = py + 0.5f - 5.0f;
			for (int px = 0; px < ICE_SZ; px++) {
				float fx = px + 0.5f - 5.0f;
				float d = (fabsf(fx) + fabsf(fy)) * 0.70710678f - 2.4f;
				uint8_t *p = buf + ((size_t)py * ICE_SZ + px) * 4;
				p[0] = 0xFF;
				p[1] = 0xF8;
				p[2] = 0xE8;
				p[3] = smooth_alpha(d, 0.75f);
			}
		}
		init_dsc(&dsc, buf, ICE_SZ, ICE_SZ, sizeof(buf));
		ready = true;
	}
	return &dsc;
}

static const lv_image_dsc_t *glow_image(void)
{
	static uint8_t buf[GLOW_SZ * GLOW_SZ * 4];
	static lv_image_dsc_t dsc;
	static bool ready;

	if (!ready) {
		float half = GLOW_SZ * 0.5f;
		for (int py = 0; py < GLOW_SZ; py++) {
			float fy = py + 0.5f - half;
			for (int px = 0; px < GLOW_SZ; px++) {
				float fx = px + 0.5f - half;
				float r = clamp01f(1.0f - hypotf(fx, fy) / half);
				uint8_t *p = buf + ((size_t)py * GLOW_SZ + px) * 4;
				p[0] = 0xBD;
				p[1] = 0xF4;
				p[2] = 0xFF;
				p[3] = (uint8_t)(135.0f * r * r + 0.5f);
			}
		}
		init_dsc(&dsc, buf, GLOW_SZ, GLOW_SZ, sizeof(buf));
		ready = true;
	}
	return &dsc;
}

const lv_image_dsc_t *opensky_sleep_crescent_icon(void)
{
	static uint8_t buf[CRESCENT_SZ * CRESCENT_SZ * 4];
	static lv_image_dsc_t dsc;
	static bool ready;

	if (!ready) {
		for (int py = 0; py < CRESCENT_SZ; py++) {
			float fy = py + 0.5f;
			for (int px = 0; px < CRESCENT_SZ; px++) {
				float fx = px + 0.5f;
				float d_out = hypotf(fx - 6.0f, fy - 6.0f) - 4.7f;
				float d_in = hypotf(fx - 8.2f, fy - 4.6f) - 3.9f;
				float d = fmaxf(d_out, -d_in);
				uint8_t *p = buf + ((size_t)py * CRESCENT_SZ + px) * 4;
				p[0] = p[1] = p[2] = 255;
				p[3] = smooth_alpha(d, 0.7f);
			}
		}
		init_dsc(&dsc, buf, CRESCENT_SZ, CRESCENT_SZ, sizeof(buf));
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

static uint32_t sky_rand(struct sky *s)
{
	uint32_t x = s->rng ? s->rng : 0x6D2B79F5u;

	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	s->rng = x;
	return x;
}

static bool sky_is_visible(const struct sky *s)
{
	lv_obj_t *parent, *scr;

	if (!s || !s->root || !app.sys.screen_on)
		return false;
	parent = lv_obj_get_parent(s->root);
	if (!parent || lv_obj_is_hidden(parent))
		return false;
	scr = lv_obj_get_screen(s->root);
	if (scr == lv_layer_top())
		return true;
	return scr == lv_screen_active();
}

static void sky_anim_tick(lv_timer_t *timer);

static void sky_sync_timers(struct sky *s)
{
	bool vis = sky_is_visible(s);
	bool playing = app.mpd.state == PS_PLAY;
	bool has_particles = s->n_drops > 0 || s->n_flakes > 0 || s->n_ice > 0;
	bool need_anim = vis && ((has_particles && (playing || s->particle_speed > 0.001f)) ||
				 s->n_fog > 0 || s->flash_start_ms > 0 || s->meteor_start_ms > 0);

	s->was_visible = vis;

	if (s->timer) {
		if (vis)
			lv_timer_resume(s->timer);
		else
			lv_timer_pause(s->timer);
	}
	if (need_anim) {
		if (!s->anim_timer)
			s->anim_timer = lv_timer_create(sky_anim_tick, 100, s);
		else
			lv_timer_resume(s->anim_timer);
	} else if (s->anim_timer) {
		lv_timer_pause(s->anim_timer);
	}
}

static void sky_schedule_events(struct sky *s, int64_t t_ms)
{
	bool vis = sky_is_visible(s);
	bool playing = app.mpd.state == PS_PLAY;

	if (!vis) {
		if (s->flash_start_ms) {
			s->flash_start_ms = 0;
			lv_obj_set_hidden(s->wx_flash, true);
		}
		if (s->meteor_start_ms) {
			s->meteor_start_ms = 0;
			lv_obj_set_hidden(s->meteor, true);
		}
		return;
	}

	if (s->mood == WX_THUNDER) {
		if (!s->next_flash_ms)
			s->next_flash_ms = t_ms + 8000 + (int64_t)(sky_rand(s) % 6001);
		if (s->flash_start_ms == 0 && t_ms >= s->next_flash_ms) {
			s->flash_start_ms = t_ms;
			s->next_flash_ms = t_ms + 8000 + (int64_t)(sky_rand(s) % 6001);
		}
	} else {
		s->next_flash_ms = 0;
		if (s->flash_start_ms) {
			s->flash_start_ms = 0;
			lv_obj_set_hidden(s->wx_flash, true);
		}
	}

	if (s->phase == 3 && s->mood == WX_CLEAR && playing) {
		if (!s->next_meteor_ms)
			s->next_meteor_ms = t_ms + 14000 + (int64_t)(sky_rand(s) % 12001);
		if (s->meteor_start_ms == 0 && t_ms >= s->next_meteor_ms) {
			bool ltr = (sky_rand(s) & 1u) == 0;
			s->meteor_start_ms = t_ms;
			s->next_meteor_ms = t_ms + 16000 + (int64_t)(sky_rand(s) % 12001);
			s->meteor_x0 = ltr ? (64 + (int)(sky_rand(s) % 52)) : (296 - (int)(sky_rand(s) % 52));
			s->meteor_y0 = 44 + (int)(sky_rand(s) % 34);
			s->meteor_dx = ltr ? 64 : -64;
			s->meteor_dy = 26;
		}
	} else {
		s->next_meteor_ms = 0;
		if (s->meteor_start_ms) {
			s->meteor_start_ms = 0;
			lv_obj_set_hidden(s->meteor, true);
		}
	}
}

static void sky_anim_tick(lv_timer_t *timer)
{
	struct sky *s = lv_timer_get_user_data(timer);
	int64_t t_ms = mono_ms();
	bool playing = app.mpd.state == PS_PLAY;
	float target_spd = playing ? 1.0f : 0.0f;

	if (!sky_is_visible(s)) {
		sky_sync_timers(s);
		return;
	}

	if (s->particle_speed < target_spd) {
		s->particle_speed += 0.12f;
		if (s->particle_speed > 1.0f)
			s->particle_speed = 1.0f;
	} else if (s->particle_speed > target_spd) {
		s->particle_speed -= 0.10f;
		if (s->particle_speed < 0.0f)
			s->particle_speed = 0.0f;
	}

	if (s->particle_speed > 0.001f) {
		float rain_mult = (s->mood == WX_DRIZZLE || s->mood == WX_SLEET) ? 0.65f :
				  (s->mood == WX_HEAVY_RAIN || s->mood == WX_THUNDER) ? 1.35f : 1.0f;
		float snow_mult = s->mood == WX_HEAVY_SNOW ? 1.25f : 0.85f;

		for (int i = 0; i < s->n_drops; i++) {
			float dy = s->drop_vy[i] * rain_mult * s->particle_speed;
			s->drop_y[i] += dy;
			s->drop_x[i] -= dy * 0.25f;
			if (s->drop_y[i] > 286.0f) {
				s->drop_y[i] = 74.0f + (float)(sky_rand(s) % 24);
				s->drop_x[i] = (i % 2 == 0) ? (30.0f + (float)(sky_rand(s) % 34)) :
							      (296.0f + (float)(sky_rand(s) % 34));
			}
			s->drop_pts[i][0] = (lv_point_precise_t){ (lv_value_precise_t)s->drop_x[i],
								  (lv_value_precise_t)s->drop_y[i] };
			s->drop_pts[i][1] = (lv_point_precise_t){ (lv_value_precise_t)(s->drop_x[i] - 4.0f),
								  (lv_value_precise_t)(s->drop_y[i] + s->drop_len[i]) };
			lv_line_set_points(s->wx_drops[i], s->drop_pts[i], 2);
		}
		for (int i = 0; i < s->n_flakes; i++) {
			s->flake_phase[i] += 0.16f * s->particle_speed;
			s->flake_y[i] += s->flake_vy[i] * snow_mult * s->particle_speed;
			s->flake_x[i] += sinf(s->flake_phase[i]) * 0.75f * s->particle_speed;
			if (s->flake_y[i] > 282.0f) {
				s->flake_y[i] = 78.0f + (float)(sky_rand(s) % 26);
				s->flake_x[i] = (i % 2 == 0) ? (28.0f + (float)(sky_rand(s) % 34)) :
							       (294.0f + (float)(sky_rand(s) % 34));
			}
			lv_obj_set_pos(s->wx_flakes[i], (int32_t)s->flake_x[i], (int32_t)s->flake_y[i]);
		}
		for (int i = 0; i < s->n_ice; i++) {
			s->flake_y[i] += s->flake_vy[i] * 1.45f * s->particle_speed;
			if (s->flake_y[i] > 282.0f) {
				s->flake_y[i] = 78.0f + (float)(sky_rand(s) % 26);
				s->flake_x[i] = (i % 2 == 0) ? (28.0f + (float)(sky_rand(s) % 34)) :
							       (294.0f + (float)(sky_rand(s) % 34));
			}
			lv_obj_set_pos(s->wx_ice[i], (int32_t)s->flake_x[i] - 2, (int32_t)s->flake_y[i] - 2);
		}
	}

	if (s->n_fog > 0) {
		s->fog_phase += 0.035f;
		for (int i = 0; i < s->n_fog; i++) {
			float dir = (i % 2 == 0) ? 1.0f : -1.0f;
			float fx = s->fog_base_x[i] + dir * 24.0f * sinf(s->fog_phase + (float)i * 1.9f);
			lv_obj_set_pos(s->wx_fog[i], (int32_t)fx, (int32_t)s->fog_base_y[i]);
		}
	}

	if (s->flash_start_ms > 0) {
		int64_t dt = t_ms - s->flash_start_ms;
		if (s->mood != WX_THUNDER || dt >= 480) {
			s->flash_start_ms = 0;
			lv_obj_set_hidden(s->wx_flash, true);
			for (int i = 0; i < s->n_bolts; i++)
				lv_obj_set_style_image_opa(s->wx_bolts[i], 38, 0);
		} else {
			float env = sinf(((float)dt / 480.0f) * 3.14159265f);
			lv_opa_t f_opa = (lv_opa_t)(env * (s->dark ? 28.0f : 20.0f));
			lv_opa_t b_opa = (lv_opa_t)(38.0f + env * 125.0f);
			lv_obj_set_hidden(s->wx_flash, f_opa == 0);
			lv_obj_set_style_bg_opa(s->wx_flash, f_opa, 0);
			for (int i = 0; i < s->n_bolts; i++)
				lv_obj_set_style_image_opa(s->wx_bolts[i], b_opa, 0);
		}
	}

	if (s->meteor_start_ms > 0) {
		int64_t dt = t_ms - s->meteor_start_ms;
		if (s->phase != 3 || s->mood != WX_CLEAR || !playing || dt >= 850) {
			s->meteor_start_ms = 0;
			lv_obj_set_hidden(s->meteor, true);
		} else {
			float p = (float)dt / 850.0f;
			float tp = p - 0.28f;
			lv_opa_t m_opa = (lv_opa_t)(sinf(p * 3.14159265f) * 210.0f);
			if (tp < 0.0f)
				tp = 0.0f;
			s->meteor_pts[0] = (lv_point_precise_t){
				(lv_value_precise_t)(s->meteor_x0 + s->meteor_dx * tp),
				(lv_value_precise_t)(s->meteor_y0 + s->meteor_dy * tp)
			};
			s->meteor_pts[1] = (lv_point_precise_t){
				(lv_value_precise_t)(s->meteor_x0 + s->meteor_dx * p),
				(lv_value_precise_t)(s->meteor_y0 + s->meteor_dy * p)
			};
			lv_line_set_points(s->meteor, s->meteor_pts, 2);
			lv_obj_set_style_line_opa(s->meteor, m_opa, 0);
			lv_obj_set_hidden(s->meteor, m_opa == 0);
		}
	}

	sky_sync_timers(s);
}

static void apply_weather_overlay(struct sky *s, enum weather_mood mood, int dark, int phase)
{
	int n_clouds = 0, n_fog = 0, n_drops = 0, n_flakes = 0, n_ice = 0, n_bolts = 0;
	unsigned cloud_rgb = dark ? 0x9FB6CE : 0xFFFFFF;
	lv_opa_t cloud_opa = dark ? 76 : 165;
	unsigned drop_rgb = dark ? 0xB8D8F5 : 0x2F5E85;
	lv_opa_t drop_opa = dark ? 110 : 95;
	int drop_w = 2;
	lv_opa_t fog_opa = dark ? 85 : 135;

	lv_obj_set_hidden(s->wx_glow, !(mood == WX_CLEAR && !dark));
	for (int i = 0; i < N_STARS; i++) {
		bool show_star = phase == 3 && ((i < 5 && (mood == WX_NONE || mood == WX_CLEAR || mood == WX_PARTLY_CLOUDY || mood == WX_CLOUDY)) ||
						(i >= 5 && mood == WX_CLEAR));
		lv_obj_set_hidden(s->stars[i], !show_star);
		if (show_star)
			lv_obj_set_style_bg_opa(s->stars[i], mood == WX_CLOUDY ? LV_OPA_40 : LV_OPA_COVER, 0);
	}

	switch (mood) {
	case WX_PARTLY_CLOUDY:
		n_clouds = 2;
		cloud_opa = dark ? 72 : 160;
		break;
	case WX_CLOUDY:
		n_clouds = 4;
		cloud_rgb = dark ? 0x8AA2BD : 0xF5F9FC;
		cloud_opa = dark ? 90 : 180;
		break;
	case WX_OVERCAST:
		n_clouds = 4;
		n_fog = 1;
		cloud_rgb = dark ? 0x6F849C : 0xE5ECF2;
		cloud_opa = dark ? 110 : 195;
		fog_opa = dark ? 55 : 85;
		break;
	case WX_FOG:
		n_fog = N_WX_FOG;
		fog_opa = dark ? 105 : 155;
		break;
	case WX_DRIZZLE:
		n_clouds = 2;
		n_drops = 6;
		cloud_rgb = dark ? 0x7A93AE : 0xEAEFF5;
		cloud_opa = dark ? 95 : 175;
		drop_w = 1;
		drop_opa = dark ? 95 : 85;
		break;
	case WX_RAIN:
		n_clouds = 4;
		n_drops = 8;
		cloud_rgb = dark ? 0x6A849E : 0xDAE4EE;
		cloud_opa = dark ? 105 : 185;
		drop_opa = dark ? 125 : 110;
		break;
	case WX_HEAVY_RAIN:
		n_clouds = 4;
		n_fog = 1;
		n_drops = N_WX_DROPS;
		cloud_rgb = dark ? 0x59718A : 0xC8D6E3;
		cloud_opa = dark ? 120 : 195;
		drop_opa = dark ? 150 : 130;
		fog_opa = dark ? 55 : 80;
		break;
	case WX_THUNDER:
		n_clouds = 4;
		n_drops = 8;
		n_bolts = N_WX_BOLTS;
		cloud_rgb = dark ? 0x5E6285 : 0xB8C2D6;
		cloud_opa = dark ? 125 : 195;
		drop_opa = dark ? 130 : 115;
		break;
	case WX_SLEET:
		n_clouds = 3;
		n_drops = 6;
		n_flakes = 6;
		cloud_rgb = dark ? 0x718EA8 : 0xE2ECF5;
		cloud_opa = dark ? 105 : 185;
		drop_w = 1;
		drop_opa = dark ? 115 : 100;
		break;
	case WX_ICE_PELLETS:
		n_clouds = 3;
		n_ice = N_WX_FLAKES;
		cloud_rgb = dark ? 0x7090AD : 0xE6F2FA;
		cloud_opa = dark ? 100 : 185;
		break;
	case WX_SNOW:
		n_clouds = 3;
		n_flakes = 8;
		cloud_rgb = dark ? 0x8BA6C4 : 0xFFFFFF;
		cloud_opa = dark ? 90 : 190;
		break;
	case WX_HEAVY_SNOW:
		n_clouds = 4;
		n_fog = 2;
		n_flakes = N_WX_FLAKES;
		cloud_rgb = dark ? 0x7A93B0 : 0xF4F8FC;
		cloud_opa = dark ? 115 : 205;
		fog_opa = dark ? 70 : 115;
		break;
	case WX_NONE:
	case WX_CLEAR:
	default:
		break;
	}

	s->n_drops = n_drops;
	s->n_flakes = n_flakes;
	s->n_ice = n_ice;
	s->n_fog = n_fog;
	s->n_bolts = n_bolts;
	if (!n_bolts) {
		s->flash_start_ms = 0;
		lv_obj_set_hidden(s->wx_flash, true);
	}
	if (s->scenery) {
		lv_opa_t sc_opa = dark ? 64 : (phase == 2 ? 76 : 96);
		for (int i = 0; i < 2; i++) {
			lv_obj_set_hidden(s->clouds[i], mood != WX_NONE || phase == 3);
			lv_obj_set_style_image_opa(s->clouds[i], sc_opa, 0);
		}
	}
	for (int i = 0; i < N_WX_CLOUDS; i++) {
		lv_obj_set_hidden(s->wx_clouds[i], i >= n_clouds);
		if (i < n_clouds) {
			lv_obj_set_style_image_recolor(s->wx_clouds[i], ui_color_sky(cloud_rgb), 0);
			lv_obj_set_style_image_recolor_opa(s->wx_clouds[i], LV_OPA_COVER, 0);
			lv_obj_set_style_image_opa(s->wx_clouds[i], cloud_opa, 0);
		}
	}
	for (int i = 0; i < N_WX_FOG; i++) {
		lv_obj_set_hidden(s->wx_fog[i], i >= n_fog);
		if (i < n_fog) {
			lv_obj_set_style_image_recolor(s->wx_fog[i], ui_color_sky(dark ? 0xA8BFD6 : 0xFFFFFF), 0);
			lv_obj_set_style_image_recolor_opa(s->wx_fog[i], LV_OPA_COVER, 0);
			lv_obj_set_style_image_opa(s->wx_fog[i], fog_opa, 0);
		}
	}
	for (int i = 0; i < N_WX_DROPS; i++) {
		lv_obj_set_hidden(s->wx_drops[i], i >= n_drops);
		if (i < n_drops) {
			lv_obj_set_style_line_color(s->wx_drops[i], ui_color_sky(drop_rgb), 0);
			lv_obj_set_style_line_opa(s->wx_drops[i], drop_opa, 0);
			lv_obj_set_style_line_width(s->wx_drops[i], drop_w, 0);
		}
	}
	for (int i = 0; i < N_WX_FLAKES; i++) {
		lv_obj_set_hidden(s->wx_flakes[i], i >= n_flakes);
		lv_obj_set_style_bg_opa(s->wx_flakes[i], dark ? 190 : 225, 0);
		lv_obj_set_hidden(s->wx_ice[i], i >= n_ice);
		lv_obj_set_style_image_opa(s->wx_ice[i], dark ? 185 : 220, 0);
	}
	for (int i = 0; i < N_WX_BOLTS; i++) {
		lv_obj_set_hidden(s->wx_bolts[i], i >= n_bolts);
		if (i < n_bolts)
			lv_obj_set_style_image_opa(s->wx_bolts[i], 38, 0);
	}
}

static void sky_update(struct sky *s)
{
	int minute = 0;
	int hour = effective_hour(&minute);
	int phase = hour < 6 ? 3 : hour < 9 ? 0 : hour < 18 ? 1 : hour < 21 ? 2 : 3;
	int dark = ui_theme_is_dark() || (s->night_dark && phase == 3) ? 1 : 0;
	struct weather_data w;
	enum weather_mood mood = weather_current(&w) ? w.mood : WX_NONE;
	int sleep_step = -1;
	double sleep_prog = 0.0, fade_frac = 0.0;

	if (!s->player && app.sys.sleep_left > 0) {
		int total = app.sys.sleep_total > app.sys.sleep_left ? app.sys.sleep_total : app.sys.sleep_left;
		sleep_prog = total > 0 ? 1.0 - (double)app.sys.sleep_left / total : 0.0;
		if (sleep_prog < 0.0)
			sleep_prog = 0.0;
		if (sleep_prog > 1.0)
			sleep_prog = 1.0;
		sleep_step = (int)(sleep_prog * 20.0 + 0.5);
		if (app.sys.sleep_left <= 20) {
			fade_frac = 1.0 - (double)(app.sys.sleep_left - 1) / 19.0;
			if (fade_frac < 0.0)
				fade_frac = 0.0;
			if (fade_frac > 1.0)
				fade_frac = 1.0;
			sleep_step = 100 + (20 - app.sys.sleep_left);
		}
	}

	if (phase != s->phase || dark != s->dark || mood != s->mood || sleep_step != s->sleep_step) {
		unsigned top = mood == WX_NONE ? sky_top[dark][phase] : wx_top[dark][mood];
		unsigned bot = mood == WX_NONE ? sky_bottom[dark][phase] : wx_bot[dark][mood];
		const lv_image_dsc_t *grad;
		unsigned orb_rgb = phase == 3 ? 0xF3F4E9 : 0xFFD678;
		unsigned orb_shadow = 0xFFDFA2;
		lv_opa_t orb_opa = LV_OPA_COVER;
		lv_opa_t orb_shadow_opa = LV_OPA_50;

		if (mood != WX_NONE && (phase == 0 || phase == 2)) {
			top = mix_rgb(top, sky_top[dark][phase], 64);
			bot = mix_rgb(bot, sky_bottom[dark][phase], 64);
		}
		if (sleep_step >= 0) {
			unsigned bias = (unsigned)(140.0 + sleep_prog * 95.0);
			unsigned sun_top = dark ? 0x4A2242 : 0xE89B78;
			unsigned sun_bot = dark ? 0x8C3D42 : 0xFFE0B8;
			top = mix_rgb(top, sun_top, bias);
			bot = mix_rgb(bot, sun_bot, bias);
			orb_rgb = mix_rgb(orb_rgb, 0xFF7B47, (unsigned)(150.0 + sleep_prog * 105.0));
			orb_shadow = 0xFF9F5A;
			orb_shadow_opa = LV_OPA_80;
			if (fade_frac > 0.0) {
				unsigned dim_top = dark ? 0x091932 : 0x5E4764;
				unsigned dim_bot = dark ? 0x162238 : 0x8A5D6E;
				unsigned dim_bias = (unsigned)(fade_frac * (dark ? 185.0 : 120.0));
				top = mix_rgb(top, dim_top, dim_bias);
				bot = mix_rgb(bot, dim_bot, dim_bias);
				orb_rgb = mix_rgb(orb_rgb, 0xB84A39, (unsigned)(fade_frac * 150.0));
				orb_opa = (lv_opa_t)(255.0 - fade_frac * 145.0);
				orb_shadow_opa = (lv_opa_t)(orb_shadow_opa * (1.0 - fade_frac * 0.7));
			}
			top = clamp_sky_contrast(dark, top);
			bot = clamp_sky_contrast(dark, bot);
		}
		s->top_rgb = top;
		s->bot_rgb = bot;
		s->phase = phase;
		s->dark = dark;
		s->mood = mood;
		s->sleep_step = sleep_step;

		grad = opensky_grad_image(top, bot);
		lv_obj_set_style_bg_color(s->root, ui_color_sky(top), 0);
		lv_obj_set_style_bg_image_src(s->root, grad, 0);
		lv_obj_set_style_bg_image_opa(s->root, grad ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
		apply_weather_overlay(s, mood, dark, phase);
		if (s->scenery)
			sky_hills(s, dark);
		if (s->player)
			lv_obj_set_style_arc_color(s->progress, phase == 3 && !ui_theme_is_dark() ? ui_color_sky_frame() : ui_color_accent(), LV_PART_INDICATOR);
		lv_obj_set_style_bg_color(s->orb, ui_color_sky(orb_rgb), 0);
		lv_obj_set_style_bg_opa(s->orb, orb_opa, 0);
		lv_obj_set_style_shadow_color(s->orb, ui_color_sky(orb_shadow), 0);
		lv_obj_set_style_shadow_opa(s->orb, orb_shadow_opa, 0);
	}
	if (!s->player)
		sky_orb(s, hour, minute);
	sky_schedule_events(s, mono_ms());
	sky_sync_timers(s);
}

static void sky_tick(lv_timer_t *timer)
{
	struct sky *s = lv_timer_get_user_data(timer);

	if (!sky_is_visible(s)) {
		sky_sync_timers(s);
		return;
	}
	sky_update(s);
}

static void sky_event(uint32_t evs, void *ctx)
{
	struct sky *s = ctx;
	bool vis = sky_is_visible(s);

	if ((evs & (EV_WEATHER | EV_SYS | EV_STATUS)) || (vis && !s->was_visible) ||
	    ((evs & EV_SECOND) && vis &&
	     ((!s->player && app.sys.sleep_left > 0 && app.sys.sleep_left <= 20) ||
	      s->mood == WX_THUNDER || (s->phase == 3 && s->mood == WX_CLEAR && app.mpd.state == PS_PLAY))))
		sky_update(s);
	else
		sky_sync_timers(s);
}

static void sky_delete(lv_event_t *event)
{
	struct sky *s = lv_event_get_user_data(event);
	if (s->player) {
		struct sky **link = &player_skies;
		while (*link && *link != s) link = &(*link)->next;
		if (*link) *link = s->next;
	}
	if (s->anim_timer)
		lv_timer_delete(s->anim_timer);
	if (s->timer)
		lv_timer_delete(s->timer);
	free(s);
}

static void create_weather_layers(struct sky *s)
{
	static const int cloud_pos[N_WX_CLOUDS][3] = {
		{ 28, 62, 1 }, { 258, 66, 1 }, { 18, 130, 0 }, { 294, 124, 0 }
	};
	static const int fog_pos[N_WX_FOG][2] = {
		{ 80, 126 }, { 16, 208 }, { 140, 286 }
	};
	static const int drop_pos[N_WX_DROPS][3] = {
		{ 38, 108, 12 }, { 316, 112, 12 }, { 26, 162, 14 }, { 326, 166, 14 },
		{ 48, 206, 13 }, { 304, 204, 13 }, { 54, 134, 11 }, { 298, 138, 11 },
		{ 36, 242, 12 }, { 314, 244, 12 },
	};
	static const int flake_pos[N_WX_FLAKES][3] = {
		{ 40, 108, 5 }, { 312, 112, 5 }, { 26, 168, 4 }, { 326, 172, 4 },
		{ 48, 218, 5 }, { 302, 222, 5 }, { 34, 138, 3 }, { 318, 140, 3 },
		{ 56, 260, 4 }, { 296, 258, 4 },
	};
	static const int bolt_pos[N_WX_BOLTS][2] = {
		{ 52, 88 }, { 282, 92 }
	};

	s->wx_glow = lv_image_create(s->root);
	lv_image_set_src(s->wx_glow, glow_image());
	lv_obj_set_pos(s->wx_glow, 274, 52);
	lv_obj_set_clickable(s->wx_glow, false);
	lv_obj_set_hidden(s->wx_glow, true);

	s->meteor = lv_line_create(s->root);
	lv_obj_set_style_line_color(s->meteor, ui_color_sky(0xEBF6FF), 0);
	lv_obj_set_style_line_width(s->meteor, 2, 0);
	lv_obj_set_style_line_rounded(s->meteor, true, 0);
	lv_obj_set_clickable(s->meteor, false);
	lv_obj_set_hidden(s->meteor, true);

	for (int i = 0; i < N_WX_FOG; i++) {
		lv_obj_t *img = lv_image_create(s->root);
		lv_image_set_src(img, fog_band_image());
		s->fog_base_x[i] = (float)fog_pos[i][0];
		s->fog_base_y[i] = (float)fog_pos[i][1];
		lv_obj_set_pos(img, fog_pos[i][0], fog_pos[i][1]);
		lv_obj_set_clickable(img, false);
		lv_obj_set_hidden(img, true);
		s->wx_fog[i] = img;
	}
	for (int i = 0; i < N_WX_DROPS; i++) {
		lv_obj_t *line = lv_line_create(s->root);
		s->drop_x[i] = (float)drop_pos[i][0];
		s->drop_y[i] = (float)drop_pos[i][1];
		s->drop_len[i] = (float)drop_pos[i][2];
		s->drop_vy[i] = 5.5f + (float)(i % 3) * 1.4f;
		s->drop_pts[i][0] = (lv_point_precise_t){ drop_pos[i][0], drop_pos[i][1] };
		s->drop_pts[i][1] = (lv_point_precise_t){ drop_pos[i][0] - 4, drop_pos[i][1] + drop_pos[i][2] };
		lv_line_set_points(line, s->drop_pts[i], 2);
		lv_obj_set_style_line_width(line, 2, 0);
		lv_obj_set_style_line_rounded(line, true, 0);
		lv_obj_set_clickable(line, false);
		lv_obj_set_hidden(line, true);
		s->wx_drops[i] = line;
	}
	for (int i = 0; i < N_WX_FLAKES; i++) {
		lv_obj_t *f = sky_shape(s->root, flake_pos[i][0], flake_pos[i][1], flake_pos[i][2], 0xFFFFFF);
		lv_obj_t *ice = lv_image_create(s->root);
		s->flake_x[i] = (float)flake_pos[i][0];
		s->flake_y[i] = (float)flake_pos[i][1];
		s->flake_vy[i] = 1.4f + (float)(i % 3) * 0.45f;
		s->flake_phase[i] = (float)i * 0.8f;
		lv_obj_set_hidden(f, true);
		s->wx_flakes[i] = f;
		lv_image_set_src(ice, ice_image());
		lv_obj_set_pos(ice, flake_pos[i][0] - 2, flake_pos[i][1] - 2);
		lv_obj_set_clickable(ice, false);
		lv_obj_set_hidden(ice, true);
		s->wx_ice[i] = ice;
	}
	for (int i = 0; i < N_WX_BOLTS; i++) {
		lv_obj_t *b = lv_image_create(s->root);
		lv_image_set_src(b, bolt_image());
		lv_obj_set_pos(b, bolt_pos[i][0], bolt_pos[i][1]);
		lv_obj_set_clickable(b, false);
		lv_obj_set_hidden(b, true);
		s->wx_bolts[i] = b;
	}
	for (int i = 0; i < N_WX_CLOUDS; i++) {
		lv_obj_t *c = lv_image_create(s->root);
		lv_image_set_src(c, cloud_pos[i][2] ? cloud_lg_image() : cloud_image());
		lv_obj_set_pos(c, cloud_pos[i][0], cloud_pos[i][1]);
		lv_obj_set_clickable(c, false);
		lv_obj_set_hidden(c, true);
		s->wx_clouds[i] = c;
	}
	s->wx_flash = sky_shape(s->root, 0, 0, SCR_W, 0xDCE8FF);
	lv_obj_set_style_bg_opa(s->wx_flash, LV_OPA_TRANSP, 0);
	lv_obj_set_hidden(s->wx_flash, true);
}

static struct sky *sky_create(lv_obj_t *screen, bool player, bool scenery, bool night_dark)
{
	static const int stars[N_STARS][3] = {
		{ 60, 92, 3 }, { 82, 55, 3 }, { 272, 60, 3 }, { 290, 85, 3 }, { 58, 260, 3 },
		{ 112, 42, 2 }, { 246, 44, 2 }, { 296, 254, 2 },
	};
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
	s->dark = -1;
	s->mood = WX_NONE;
	s->sleep_step = -2;
	s->particle_speed = app.mpd.state == PS_PLAY ? 1.0f : 0.0f;
	s->rng = (uint32_t)(mono_ms() ^ (uintptr_t)s);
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
	for (int i = 0; i < N_STARS; i++)
		s->stars[i] = sky_shape(s->root, stars[i][0], stars[i][1], stars[i][2], 0xFFFFFF);
	create_weather_layers(s);
	ring = sky_shape(s->root, 12, 12, 336, 0xFFFFFF);
	lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(ring, 1, 0);
	lv_obj_set_style_border_color(ring, ui_color_sky(0xFFFFFF), 0);
	lv_obj_set_style_border_opa(ring, LV_OPA_60, 0);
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
	s->timer = lv_timer_create(sky_tick, player ? 1000 : 60000, s);
	sky_update(s);
	app_listen(s->root, EV_WEATHER | EV_SYS | EV_STATUS | EV_SECOND, sky_event, s);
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
	if (s->phase >= 0) sky_hills(s, s->dark >= 0 ? s->dark : (ui_theme_is_dark() || s->phase == 3 ? 1 : 0));
}
