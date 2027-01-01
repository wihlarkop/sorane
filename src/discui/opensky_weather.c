/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "lang.h"
#include "theme_opensky.h"
#include "ui.h"
#include "weather.h"

#include <disc/settings.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PILL_SZ 14
#define CARD_ICON_SZ 28
#define CARD_W 240
#define CARD_H 206
#define CARD_R 24

enum wx_glyph {
	WX_G_SUN = 0,
	WX_G_MOON,
	WX_G_PARTLY,
	WX_G_CLOUD,
	WX_G_FOG,
	WX_G_RAIN,
	WX_G_THUNDER,
	WX_G_SNOW,
	WX_G_COUNT
};

struct weather_card {
	lv_obj_t *root, *card, *city_lbl, *icon, *temp_lbl, *cond_lbl, *meta_lbl;
	lv_obj_t *refresh_btn, *refresh_lbl;
	bool closed;
	int last_glyph;
	int last_dark;
	bool last_pill_active;
};

static struct weather_card *open_card;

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

static float sminf(float a, float b, float k)
{
	float h = fmaxf(k - fabsf(a - b), 0.0f) / k;

	return fminf(a, b) - h * h * k * 0.25f;
}

static enum wx_glyph glyph_for(int mood, bool night)
{
	switch ((enum weather_mood)mood) {
	case WX_CLEAR:
		return night ? WX_G_MOON : WX_G_SUN;
	case WX_PARTLY_CLOUDY:
		return WX_G_PARTLY;
	case WX_CLOUDY:
	case WX_OVERCAST:
		return WX_G_CLOUD;
	case WX_FOG:
		return WX_G_FOG;
	case WX_DRIZZLE:
	case WX_RAIN:
	case WX_HEAVY_RAIN:
		return WX_G_RAIN;
	case WX_THUNDER:
		return WX_G_THUNDER;
	case WX_SLEET:
	case WX_ICE_PELLETS:
	case WX_SNOW:
	case WX_HEAVY_SNOW:
		return WX_G_SNOW;
	default:
		return night ? WX_G_MOON : WX_G_CLOUD;
	}
}

static void init_argb_dsc(lv_image_dsc_t *dsc, uint8_t *buf, uint32_t sz)
{
	memset(dsc, 0, sizeof(*dsc));
	dsc->header.magic = LV_IMAGE_HEADER_MAGIC;
	dsc->header.cf = LV_COLOR_FORMAT_ARGB8888;
	dsc->header.w = sz;
	dsc->header.h = sz;
	dsc->header.stride = sz * 4;
	dsc->data_size = sz * sz * 4;
	dsc->data = buf;
}

static void blend_px(uint8_t *p, uint32_t rgb, uint8_t a)
{
	uint8_t r = (uint8_t)((rgb >> 16) & 0xFF);
	uint8_t g = (uint8_t)((rgb >> 8) & 0xFF);
	uint8_t b = (uint8_t)(rgb & 0xFF);
	uint8_t old_a = p[3];

	if (!a)
		return;
	if (!old_a || a == 255) {
		p[0] = b;
		p[1] = g;
		p[2] = r;
		p[3] = a;
		return;
	}
	{
		uint32_t inv = 255 - a;
		uint32_t out_a = a + ((uint32_t)old_a * inv + 127) / 255;

		p[0] = (uint8_t)(((uint32_t)b * a + (uint32_t)p[0] * old_a * inv / 255 + out_a / 2) / out_a);
		p[1] = (uint8_t)(((uint32_t)g * a + (uint32_t)p[1] * old_a * inv / 255 + out_a / 2) / out_a);
		p[2] = (uint8_t)(((uint32_t)r * a + (uint32_t)p[2] * old_a * inv / 255 + out_a / 2) / out_a);
		p[3] = (uint8_t)(out_a > 255 ? 255 : out_a);
	}
}

static float cloud_sdf(float fx, float fy, float cx, float cy, float s)
{
	float x = (fx - cx) / s;
	float y = (fy - cy) / s;
	float d0 = hypotf(x + 4.2f, y - 0.8f) - 2.9f;
	float d1 = hypotf(x - 0.3f, y + 1.2f) - 3.9f;
	float d2 = hypotf(x - 4.4f, y - 0.9f) - 2.7f;
	float bx = x < -4.0f ? -4.0f : (x > 4.2f ? 4.2f : x);
	float d3 = hypotf(x - bx, y - 1.9f) - 1.8f;

	return sminf(sminf(d0, d1, 0.8f), sminf(d2, d3, 0.8f), 0.8f) * s;
}

const lv_image_dsc_t *opensky_weather_pill_icon(int mood, bool night)
{
	static uint8_t bufs[WX_G_COUNT][PILL_SZ * PILL_SZ * 4];
	static lv_image_dsc_t dscs[WX_G_COUNT];
	static bool ready[WX_G_COUNT];
	enum wx_glyph g = glyph_for(mood, night);

	if (ready[g])
		return &dscs[g];

	for (int py = 0; py < PILL_SZ; py++) {
		float fy = py + 0.5f;
		for (int px = 0; px < PILL_SZ; px++) {
			float fx = px + 0.5f;
			float d = 1e6f;
			uint8_t *p = bufs[g] + ((size_t)py * PILL_SZ + px) * 4;

			switch (g) {
			case WX_G_SUN: {
				float sx = fx - 7.0f, sy = fy - 7.0f;
				d = hypotf(sx, sy) - 2.8f;
				for (int k = 0; k < 8; k++) {
					float a = k * 0.78539816f;
					float ca = cosf(a), sa = sinf(a);
					float rd = seg_dist(sx, sy, ca * 4.3f, sa * 4.3f, ca * 5.8f, sa * 5.8f) - 0.65f;
					if (rd < d)
						d = rd;
				}
				break;
			}
			case WX_G_MOON: {
				float d_out = hypotf(fx - 6.8f, fy - 7.0f) - 4.8f;
				float d_in = hypotf(fx - 9.0f, fy - 5.4f) - 4.0f;
				d = fmaxf(d_out, -d_in);
				break;
			}
			case WX_G_PARTLY: {
				float d_sun = hypotf(fx - 4.8f, fy - 5.2f) - 2.3f;
				float d_cld = cloud_sdf(fx, fy, 8.0f, 8.6f, 0.72f);
				d = fminf(d_sun, d_cld);
				break;
			}
			case WX_G_CLOUD:
				d = cloud_sdf(fx, fy, 7.0f, 7.6f, 0.85f);
				break;
			case WX_G_FOG: {
				for (int row = 0; row < 3; row++) {
					float y = 4.2f + row * 2.8f;
					float x0 = row == 1 ? 2.0f : 3.0f;
					float x1 = row == 1 ? 12.0f : 11.0f;
					float rd = seg_dist(fx, fy, x0, y, x1, y) - 0.75f;
					if (rd < d)
						d = rd;
				}
				break;
			}
			case WX_G_RAIN: {
				d = cloud_sdf(fx, fy, 7.0f, 5.4f, 0.75f);
				for (int k = 0; k < 2; k++) {
					float rx = 5.5f + k * 3.5f;
					float rd = seg_dist(fx, fy, rx, 9.6f, rx - 1.2f, 12.2f) - 0.65f;
					if (rd < d)
						d = rd;
				}
				break;
			}
			case WX_G_THUNDER: {
				d = cloud_sdf(fx, fy, 7.0f, 5.2f, 0.75f);
				float b0 = seg_dist(fx, fy, 8.0f, 8.2f, 5.8f, 10.6f) - 0.65f;
				float b1 = seg_dist(fx, fy, 5.8f, 10.6f, 8.2f, 10.6f) - 0.65f;
				float b2 = seg_dist(fx, fy, 8.2f, 10.6f, 6.2f, 13.0f) - 0.60f;
				d = fminf(d, fminf(b0, fminf(b1, b2)));
				break;
			}
			case WX_G_SNOW: {
				d = cloud_sdf(fx, fy, 7.0f, 5.4f, 0.75f);
				for (int k = 0; k < 3; k++) {
					float sx = 4.4f + k * 2.6f;
					float sy = k == 1 ? 11.6f : 10.4f;
					float rd = hypotf(fx - sx, fy - sy) - 0.95f;
					if (rd < d)
						d = rd;
				}
				break;
			}
			default:
				break;
			}
			p[0] = p[1] = p[2] = 255;
			p[3] = smooth_alpha(d, 0.75f);
		}
	}
	init_argb_dsc(&dscs[g], bufs[g], PILL_SZ);
	ready[g] = true;
	return &dscs[g];
}

static const lv_image_dsc_t *card_weather_icon(enum wx_glyph g, bool dark)
{
	static uint8_t bufs[2][WX_G_COUNT][CARD_ICON_SZ * CARD_ICON_SZ * 4];
	static lv_image_dsc_t dscs[2][WX_G_COUNT];
	static bool ready[2][WX_G_COUNT];
	int d_idx = dark ? 1 : 0;
	uint32_t col_sun = 0xF5A623U;
	uint32_t col_moon = dark ? 0xFFE199U : 0xD49B2AU;
	uint32_t col_cloud = dark ? 0xD8EAFAU : 0x7BA0C4U;
	uint32_t col_rain = dark ? 0x7CC4FFU : 0x2F82CEU;
	uint32_t col_bolt = dark ? 0xFFE066U : 0xE59400U;
	uint32_t col_snow = dark ? 0xE6F4FFU : 0x5B98D4U;

	if (ready[d_idx][g])
		return &dscs[d_idx][g];

	memset(bufs[d_idx][g], 0, sizeof(bufs[d_idx][g]));
	for (int py = 0; py < CARD_ICON_SZ; py++) {
		float fy = py + 0.5f;
		for (int px = 0; px < CARD_ICON_SZ; px++) {
			float fx = px + 0.5f;
			uint8_t *p = bufs[d_idx][g] + ((size_t)py * CARD_ICON_SZ + px) * 4;

			switch (g) {
			case WX_G_SUN: {
				float sx = fx - 14.0f, sy = fy - 14.0f;
				float d = hypotf(sx, sy) - 5.4f;
				for (int k = 0; k < 8; k++) {
					float a = k * 0.78539816f;
					float ca = cosf(a), sa = sinf(a);
					float rd = seg_dist(sx, sy, ca * 8.2f, sa * 8.2f, ca * 11.4f, sa * 11.4f) - 1.15f;
					if (rd < d)
						d = rd;
				}
				blend_px(p, col_sun, smooth_alpha(d, 0.85f));
				break;
			}
			case WX_G_MOON: {
				float d_out = hypotf(fx - 13.5f, fy - 14.0f) - 9.2f;
				float d_in = hypotf(fx - 18.0f, fy - 10.6f) - 7.6f;
				blend_px(p, col_moon, smooth_alpha(fmaxf(d_out, -d_in), 0.85f));
				break;
			}
			case WX_G_PARTLY: {
				float sx = fx - 9.6f, sy = fy - 10.2f;
				float ds = hypotf(sx, sy) - 4.2f;
				for (int k = 0; k < 8; k++) {
					float a = k * 0.78539816f;
					float ca = cosf(a), sa = sinf(a);
					float rd = seg_dist(sx, sy, ca * 6.0f, sa * 6.0f, ca * 7.8f, sa * 7.8f) - 0.85f;
					if (rd < ds)
						ds = rd;
				}
				blend_px(p, col_sun, smooth_alpha(ds, 0.85f));
				blend_px(p, col_cloud, smooth_alpha(cloud_sdf(fx, fy, 16.0f, 17.5f, 1.4f), 0.85f));
				break;
			}
			case WX_G_CLOUD:
				blend_px(p, col_cloud, smooth_alpha(cloud_sdf(fx, fy, 14.0f, 15.0f, 1.65f), 0.85f));
				break;
			case WX_G_FOG: {
				float d = 1e6f;
				for (int row = 0; row < 3; row++) {
					float y = 8.4f + row * 5.6f;
					float x0 = row == 1 ? 3.5f : 5.5f;
					float x1 = row == 1 ? 24.5f : 22.5f;
					float rd = seg_dist(fx, fy, x0, y, x1, y) - 1.4f;
					if (rd < d)
						d = rd;
				}
				blend_px(p, col_cloud, smooth_alpha(d, 0.85f));
				break;
			}
			case WX_G_RAIN: {
				float dr = 1e6f;
				for (int k = 0; k < 3; k++) {
					float rx = 9.0f + k * 5.2f;
					float rd = seg_dist(fx, fy, rx, 19.2f, rx - 2.0f, 24.4f) - 1.05f;
					if (rd < dr)
						dr = rd;
				}
				blend_px(p, col_rain, smooth_alpha(dr, 0.85f));
				blend_px(p, col_cloud, smooth_alpha(cloud_sdf(fx, fy, 14.0f, 11.2f, 1.45f), 0.85f));
				break;
			}
			case WX_G_THUNDER: {
				float b0 = seg_dist(fx, fy, 15.6f, 16.0f, 11.6f, 20.8f) - 1.1f;
				float b1 = seg_dist(fx, fy, 11.6f, 20.8f, 16.2f, 20.8f) - 1.05f;
				float b2 = seg_dist(fx, fy, 16.2f, 20.8f, 12.2f, 25.8f) - 0.95f;
				float db = fminf(b0, fminf(b1, b2));
				blend_px(p, col_bolt, smooth_alpha(db, 0.85f));
				blend_px(p, col_cloud, smooth_alpha(cloud_sdf(fx, fy, 14.0f, 10.8f, 1.45f), 0.85f));
				break;
			}
			case WX_G_SNOW: {
				float ds = 1e6f;
				for (int k = 0; k < 3; k++) {
					float sx = 8.8f + k * 5.2f;
					float sy = k == 1 ? 23.2f : 20.6f;
					float rd = hypotf(fx - sx, fy - sy) - 1.75f;
					if (rd < ds)
						ds = rd;
				}
				blend_px(p, col_snow, smooth_alpha(ds, 0.85f));
				blend_px(p, col_cloud, smooth_alpha(cloud_sdf(fx, fy, 14.0f, 11.2f, 1.45f), 0.85f));
				break;
			}
			default:
				break;
			}
		}
	}
	init_argb_dsc(&dscs[d_idx][g], bufs[d_idx][g], CARD_ICON_SZ);
	ready[d_idx][g] = true;
	return &dscs[d_idx][g];
}

static void set_label_if_changed(lv_obj_t *lbl, const char *text)
{
	if (strcmp(lv_label_get_text(lbl), text))
		lv_label_set_text(lbl, text);
}

static void style_card(struct weather_card *c, bool dark)
{
	lv_color_t text = dark ? ui_color_sky_frame() : ui_color_text();
	lv_color_t muted = dark ? lv_color_hex(0xBFD1E4) : ui_color_muted();

	lv_obj_set_style_bg_opa(c->root, dark ? LV_OPA_60 : LV_OPA_40, 0);
	lv_obj_set_style_bg_color(c->card, lv_color_hex(dark ? 0x23354F : 0xF9FDFF), 0);
	lv_obj_set_style_bg_grad_color(c->card, lv_color_hex(dark ? 0x142238 : 0xE6F3FB), 0);
	lv_obj_set_style_border_color(c->card, dark ? lv_color_hex(0x526A85) : ui_color_border(), 0);
	lv_obj_set_style_text_color(c->city_lbl, muted, 0);
	lv_obj_set_style_text_color(c->temp_lbl, text, 0);
	lv_obj_set_style_text_color(c->cond_lbl, text, 0);
	lv_obj_set_style_text_color(c->meta_lbl, muted, 0);
}

static void refresh_card(struct weather_card *c)
{
	struct weather_meta m;
	char city_buf[96], temp_buf[16], meta_buf[96], age_buf[32];
	bool dark = ui_sky_is_dark();
	bool palette_changed, pill_active;
	enum wx_glyph g;

	if (!c || c->closed)
		return;
	if (!weather_meta_current(&m)) {
		ui_modal_close();
		return;
	}

	if (m.city[0] && m.is_auto)
		snprintf(city_buf, sizeof(city_buf), "%s · %s", tr("Auto"), m.city);
	else if (m.city[0])
		snprintf(city_buf, sizeof(city_buf), "%s", m.city);
	else
		snprintf(city_buf, sizeof(city_buf), "%s", tr("No city set"));
	set_label_if_changed(c->city_lbl, city_buf);

	if (m.valid) {
		struct weather_data wd = { true, m.code, m.mood, m.temp_c };
		weather_format_temp(&wd, temp_buf, sizeof(temp_buf));
	} else {
		snprintf(temp_buf, sizeof(temp_buf), "--\xc2\xb0");
	}
	set_label_if_changed(c->temp_lbl, temp_buf);

	if (m.valid)
		set_label_if_changed(c->cond_lbl, tr(m.condition));
	else if (m.fetching)
		set_label_if_changed(c->cond_lbl, tr("Updating…"));
	else if (!m.wifi_connected)
		set_label_if_changed(c->cond_lbl, tr("Offline"));
	else
		set_label_if_changed(c->cond_lbl, tr("Unavailable"));

	if (m.fetching) {
		snprintf(meta_buf, sizeof(meta_buf), "%s", tr("Refreshing forecast…"));
	} else if (m.valid && m.updated_mono_ms > 0) {
		int64_t age_ms = mono_ms() - m.updated_mono_ms;
		weather_format_age(age_ms < 0 ? 0 : age_ms, age_buf, sizeof(age_buf));
		snprintf(meta_buf, sizeof(meta_buf), "%s %s", tr("Updated"), age_buf);
	} else if (!m.wifi_connected) {
		snprintf(meta_buf, sizeof(meta_buf), "%s", tr("Wi-Fi offline"));
	} else if (!m.city[0]) {
		snprintf(meta_buf, sizeof(meta_buf), "%s", tr("Set city in Settings"));
	} else {
		snprintf(meta_buf, sizeof(meta_buf), "%s", tr("Tap Refresh to update"));
	}
	set_label_if_changed(c->meta_lbl, meta_buf);

	palette_changed = c->last_dark != (int)dark;
	if (palette_changed) {
		style_card(c, dark);
		c->last_dark = dark;
	}
	g = glyph_for(m.mood, dark);
	if (c->last_glyph != (int)g || palette_changed) {
		c->last_glyph = (int)g;
		lv_image_set_src(c->icon, card_weather_icon(g, dark));
	}

	set_label_if_changed(c->refresh_lbl, m.fetching ? tr("Updating…") : tr("Refresh"));
	pill_active = m.wifi_connected && m.city[0] && !m.fetching;
	if (palette_changed || c->last_pill_active != pill_active) {
		c->last_pill_active = pill_active;
		discui_opensky_style_pill(c->refresh_btn, pill_active);
		if (dark) {
			lv_obj_set_style_bg_color(c->refresh_btn, lv_color_hex(pill_active ? 0x315B78 : 0x2A405C), 0);
			lv_obj_set_style_border_color(c->refresh_btn, lv_color_hex(0x7399BD), 0);
			lv_obj_set_style_text_color(c->refresh_btn, ui_color_sky_frame(), 0);
		}
		lv_obj_set_style_pad_hor(c->refresh_btn, 18, 0);
		lv_obj_set_style_pad_ver(c->refresh_btn, 6, 0);
	}
}

static void backdrop_clicked(lv_event_t *e)
{
	struct weather_card *c = lv_event_get_user_data(e);

	if (c && !c->closed && lv_event_get_target_obj(e) == c->root)
		ui_modal_close();
}

static void refresh_clicked(lv_event_t *e)
{
	struct weather_card *c = lv_event_get_user_data(e);
	struct weather_meta m;

	if (!c || c->closed)
		return;
	weather_meta_current(&m);
	if (!m.wifi_connected) {
		ui_toast("Wi-Fi not connected");
		return;
	}
	if (!m.city[0]) {
		ui_toast("Set weather city in Settings");
		return;
	}
	weather_refresh_now();
	refresh_card(c);
}

static void on_event(uint32_t evs, void *ctx)
{
	struct weather_card *c = ctx;

	if (!c || c->closed)
		return;
	if (evs & (EV_SETTINGS | EV_SYS)) {
		if (!ui_theme_is_opensky() || !set_get_bool("weather.enabled")) {
			ui_modal_close();
			return;
		}
	}
	if (!app.sys.screen_on)
		return;
	refresh_card(c);
}

static void on_closed(void *ctx)
{
	struct weather_card *c = ctx;

	c->closed = true;
	if (open_card == c)
		open_card = NULL;
}

static void on_delete(lv_event_t *e)
{
	struct weather_card *c = lv_event_get_user_data(e);

	c->closed = true;
	if (open_card == c)
		open_card = NULL;
	free(c);
}

void opensky_weather_card_open(void)
{
	struct weather_card *c;
	lv_obj_t *hero;

	if (open_card || !ui_theme_is_opensky() || !set_get_bool("weather.enabled"))
		return;
	c = calloc(1, sizeof(*c));
	if (!c)
		return;
	c->last_glyph = -1;
	c->last_dark = -1;

	c->root = ui_modal(on_closed, c);
	lv_obj_add_event_cb(c->root, on_delete, LV_EVENT_DELETE, c);
	lv_obj_set_style_bg_image_src(c->root, NULL, 0);
	lv_obj_set_style_bg_color(c->root, ui_color_sky_dim(), 0);
	lv_obj_set_clickable(c->root, true);
	lv_obj_add_event_cb(c->root, backdrop_clicked, LV_EVENT_CLICKED, c);
	lv_obj_move_foreground(c->root);

	c->card = lv_obj_create(c->root);
	lv_obj_remove_style_all(c->card);
	lv_obj_set_size(c->card, CARD_W, CARD_H);
	lv_obj_center(c->card);
	lv_obj_set_clickable(c->card, true);
	lv_obj_set_scrollable(c->card, false);
	/* Keep the sky visible around the card and fully mask it within the card. */
	lv_obj_set_style_bg_opa(c->card, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_grad_dir(c->card, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_radius(c->card, CARD_R, 0);
	lv_obj_set_style_border_width(c->card, 1, 0);
	lv_obj_set_flex_flow(c->card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(c->card, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_hor(c->card, 16, 0);
	lv_obj_set_style_pad_ver(c->card, 12, 0);
	lv_obj_set_style_pad_row(c->card, 2, 0);

	c->city_lbl = ui_label(c->card, app.font.s, "");
	lv_obj_set_width(c->city_lbl, CARD_W - 32);
	lv_label_set_long_mode(c->city_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_align(c->city_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_clickable(c->city_lbl, false);

	hero = lv_obj_create(c->card);
	lv_obj_remove_style_all(hero);
	lv_obj_set_size(hero, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(hero, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(hero, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(hero, 10, 0);
	lv_obj_set_clickable(hero, false);
	lv_obj_set_scrollable(hero, false);

	c->icon = lv_image_create(hero);
	lv_obj_set_clickable(c->icon, false);

	c->temp_lbl = ui_label(hero, app.font.big, "");
	lv_obj_set_clickable(c->temp_lbl, false);

	c->cond_lbl = ui_label(c->card, app.font.m, "");
	lv_obj_set_width(c->cond_lbl, CARD_W - 32);
	lv_label_set_long_mode(c->cond_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_align(c->cond_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_clickable(c->cond_lbl, false);

	c->meta_lbl = ui_label(c->card, app.font.s, "");
	lv_obj_set_width(c->meta_lbl, CARD_W - 32);
	lv_label_set_long_mode(c->meta_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_align(c->meta_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_clickable(c->meta_lbl, false);

	c->refresh_btn = lv_button_create(c->card);
	lv_obj_set_height(c->refresh_btn, 34);
	lv_obj_set_style_min_width(c->refresh_btn, 112, 0);
	lv_obj_add_event_cb(c->refresh_btn, refresh_clicked, LV_EVENT_CLICKED, c);
	c->refresh_lbl = ui_label(c->refresh_btn, app.font.s, "");
	lv_obj_center(c->refresh_lbl);
	lv_obj_set_clickable(c->refresh_lbl, false);

	open_card = c;
	refresh_card(c);
	app_listen(c->root, EV_WEATHER | EV_SYS | EV_SETTINGS | EV_SECOND, on_event, c);
}

bool opensky_weather_card_active(void)
{
	return open_card != NULL;
}
