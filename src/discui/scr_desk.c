/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Desk Clock & Weather Station (Charging Standby Mode).
 * Low-pixel-count LVGL standby screen using normal display brightness/idle
 * pipeline (zero deep-sleep or sysfs writes), minute-boundary updates with
 * optional 1 Hz seconds, +/-3 px OLED burn-in drift, and safe 0/90/270 deg
 * orientation toggle that restores ui.rotation on exit.
 */
#include "scr_desk.h"
#include "lang.h"
#include "mpdc.h"
#include "weather.h"

#include <disc/paths.h>
#include <disc/settings.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BAT_ARC_SIZE     344
#define WX_ICON_SZ       20
#define BAT_ROW_Y        26
#define WX_ROW_Y         56
#define CLOCK_Y          86
#define DATE_Y           176
#define MINI_Y           216
#define MINI_W           248
#define MINI_H           60
#define ROT_Y            294
#define ROT_W            76
#define ROT_H            28
#define TAP_SLOP_PX      20

enum wx_icon_kind {
	WX_ICON_SUN = 0,
	WX_ICON_MOON,
	WX_ICON_CLOUD,
	WX_ICON_PARTLY,
	WX_ICON_FOG,
	WX_ICON_RAIN,
	WX_ICON_STORM,
	WX_ICON_SNOW,
	WX_ICON_COUNT
};

struct desk_clock {
	lv_obj_t *scr;
	lv_obj_t *root;
	lv_obj_t *dial_layer;
	lv_obj_t *bat_arc;
	lv_obj_t *ticks[4];
	lv_obj_t *content;
	lv_obj_t *bat_row;
	lv_obj_t *bat_icon;
	lv_obj_t *bat_lbl;
	lv_obj_t *wx_row;
	lv_obj_t *wx_icon;
	lv_obj_t *wx_lbl;
	lv_obj_t *clock_lbl;
	lv_obj_t *sec_lbl;
	lv_obj_t *ampm_lbl;
	lv_obj_t *date_lbl;
	lv_obj_t *mini_card;
	lv_obj_t *title_lbl;
	lv_obj_t *artist_lbl;
	lv_obj_t *prog_bar;
	lv_obj_t *play_btn;
	lv_obj_t *play_lbl;
	lv_obj_t *rot_btn;
	lv_obj_t *rot_lbl;

	int rot_deg;
	int press_x, press_y;
	bool auto_entered;

	/* Dirty-tracking caches so idle ticks cause zero redundant draws/allocs. */
	int last_min, last_hour, last_mday, last_sec;
	int last_24h, last_show_sec, last_valid;
	int last_dim, last_opensky;
	int last_bat_cap, last_powered, last_bat_valid;
	char last_bat_state[16];
	int last_wx_enabled, last_wx_valid, last_wx_mood, last_wx_temp, last_wx_night, last_wifi;
	int last_mpd_state, last_qlen, last_prog_pct;
	char last_uri[1024];
	char last_title[256];
	char last_artist[256];
	char last_date[64];
	unsigned fallback_step;
};

/* Gentle 12-minute perimeter loop (+/-3 px x, +/-3 px y) for burn-in protection. */
static const int8_t desk_shifts[12][2] = {
	{  0,  0 }, {  2, -1 }, {  3, -2 }, {  3,  0 },
	{  3,  2 }, {  1,  3 }, {  0,  3 }, { -2,  3 },
	{ -3,  2 }, { -3,  0 }, { -3, -2 }, { -1, -2 },
};

static struct desk_clock *cur_desk;
static bool pending_auto;
static bool have_power_baseline;
static bool last_powered;

static float clamp01(float v)
{
	return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

static uint8_t aa_alpha(float d, float half_aa)
{
	float t = clamp01((half_aa - d) / (2.0f * half_aa));
	return (uint8_t)(255.0f * t * t * (3.0f - 2.0f * t) + 0.5f);
}

static float seg_dist(float px, float py, float ax, float ay, float bx, float by)
{
	float vx = bx - ax, vy = by - ay;
	float len2 = vx * vx + vy * vy;
	float t = len2 > 0.0f ? clamp01(((px - ax) * vx + (py - ay) * vy) / len2) : 0.0f;
	return hypotf(px - (ax + t * vx), py - (ay + t * vy));
}

static float cloud_sdf(float fx, float fy, float cx, float cy, float scale)
{
	float x = (fx - cx) / scale;
	float y = (fy - cy) / scale;
	float d0 = hypotf(x + 3.5f, y - 1.2f) - 3.3f;
	float d1 = hypotf(x - 0.3f, y + 1.0f) - 4.2f;
	float d2 = hypotf(x - 3.8f, y - 1.2f) - 3.0f;
	float bx = x < -3.5f ? -3.5f : (x > 3.8f ? 3.8f : x);
	float by = y < 1.0f ? 1.0f : (y > 4.5f ? 4.5f : y);
	float db = (x >= -3.5f && x <= 3.8f && y >= 1.0f && y <= 4.5f)
		   ? -fminf(fminf(x + 3.5f, 3.8f - x), fminf(y - 1.0f, 4.5f - y))
		   : hypotf(x - bx, y - by);
	return fminf(fminf(d0, d1), fminf(d2, db)) * scale;
}

static const lv_image_dsc_t *wx_icon_dsc(enum wx_icon_kind kind)
{
	static uint8_t bufs[WX_ICON_COUNT][WX_ICON_SZ * WX_ICON_SZ * 4];
	static lv_image_dsc_t dscs[WX_ICON_COUNT];
	static bool ready[WX_ICON_COUNT];
	int k = (int)kind;

	if (k < 0 || k >= WX_ICON_COUNT)
		k = WX_ICON_CLOUD;
	if (ready[k])
		return &dscs[k];

	for (int py = 0; py < WX_ICON_SZ; py++) {
		float fy = py + 0.5f;
		for (int px = 0; px < WX_ICON_SZ; px++) {
			float fx = px + 0.5f;
			float d = 100.0f;
			uint8_t *p = bufs[k] + ((size_t)py * WX_ICON_SZ + px) * 4;

			switch ((enum wx_icon_kind)k) {
			case WX_ICON_SUN:
				d = hypotf(fx - 10.0f, fy - 10.0f) - 3.8f;
				for (int i = 0; i < 8; i++) {
					float a = i * 0.78539816f;
					float ca = cosf(a), sa = sinf(a);
					float rd = seg_dist(fx, fy, 10.0f + ca * 6.0f, 10.0f + sa * 6.0f,
							    10.0f + ca * 8.4f, 10.0f + sa * 8.4f) - 0.85f;
					d = fminf(d, rd);
				}
				break;
			case WX_ICON_MOON: {
				float d_out = hypotf(fx - 9.0f, fy - 10.0f) - 6.0f;
				float d_in = hypotf(fx - 12.2f, fy - 8.2f) - 5.0f;
				d = fmaxf(d_out, -d_in);
				break;
			}
			case WX_ICON_CLOUD:
				d = cloud_sdf(fx, fy, 10.0f, 10.5f, 1.0f);
				break;
			case WX_ICON_PARTLY: {
				float d_sun = hypotf(fx - 13.8f, fy - 6.6f) - 3.2f;
				float d_cld = cloud_sdf(fx, fy, 8.8f, 11.8f, 0.85f);
				d = fminf(d_sun, d_cld);
				break;
			}
			case WX_ICON_FOG: {
				float d0 = seg_dist(fx, fy, 3.5f, 6.0f, 16.5f, 6.0f) - 0.95f;
				float d1 = seg_dist(fx, fy, 2.5f, 10.0f, 14.5f, 10.0f) - 0.95f;
				float d2 = seg_dist(fx, fy, 4.5f, 14.0f, 17.0f, 14.0f) - 0.95f;
				d = fminf(d0, fminf(d1, d2));
				break;
			}
			case WX_ICON_RAIN: {
				float d_cld = cloud_sdf(fx, fy, 10.0f, 7.6f, 0.82f);
				float r0 = seg_dist(fx, fy, 6.8f, 13.4f, 5.6f, 17.2f) - 0.8f;
				float r1 = seg_dist(fx, fy, 10.4f, 13.4f, 9.2f, 17.2f) - 0.8f;
				float r2 = seg_dist(fx, fy, 14.0f, 13.4f, 12.8f, 17.2f) - 0.8f;
				d = fminf(d_cld, fminf(r0, fminf(r1, r2)));
				break;
			}
			case WX_ICON_STORM: {
				float d_cld = cloud_sdf(fx, fy, 10.0f, 7.4f, 0.82f);
				float b0 = seg_dist(fx, fy, 11.4f, 11.0f, 8.2f, 14.6f) - 0.85f;
				float b1 = seg_dist(fx, fy, 8.2f, 14.6f, 11.2f, 14.6f) - 0.8f;
				float b2 = seg_dist(fx, fy, 11.2f, 14.6f, 8.8f, 18.4f) - 0.75f;
				d = fminf(d_cld, fminf(b0, fminf(b1, b2)));
				break;
			}
			case WX_ICON_SNOW: {
				d = hypotf(fx - 10.0f, fy - 10.0f) - 1.8f;
				for (int i = 0; i < 3; i++) {
					float a = i * 1.04719755f;
					float ca = cosf(a) * 6.8f, sa = sinf(a) * 6.8f;
					float sd = seg_dist(fx, fy, 10.0f - ca, 10.0f - sa, 10.0f + ca, 10.0f + sa) - 0.8f;
					d = fminf(d, sd);
				}
				break;
			}
			default:
				break;
			}
			p[0] = p[1] = p[2] = 255;
			p[3] = aa_alpha(d, 0.8f);
		}
	}
	memset(&dscs[k], 0, sizeof(dscs[k]));
	dscs[k].header.magic = LV_IMAGE_HEADER_MAGIC;
	dscs[k].header.cf = LV_COLOR_FORMAT_ARGB8888;
	dscs[k].header.w = WX_ICON_SZ;
	dscs[k].header.h = WX_ICON_SZ;
	dscs[k].header.stride = WX_ICON_SZ * 4;
	dscs[k].data_size = sizeof(bufs[k]);
	dscs[k].data = bufs[k];
	ready[k] = true;
	return &dscs[k];
}

static int sanitize_rot(int deg)
{
	return (deg == 90 || deg == 270) ? deg : 0;
}

static void apply_rotation(int desk_rot)
{
	int base = set_get_int("ui.rotation");
	disp_set_rotation((base + sanitize_rot(desk_rot)) % 360);
}

static void restore_rotation(void)
{
	disp_set_rotation(set_get_int("ui.rotation"));
}

static const char *battery_symbol(int cap)
{
	return cap >= 90 ? LV_SYMBOL_BATTERY_FULL :
	       cap >= 65 ? LV_SYMBOL_BATTERY_3 :
	       cap >= 40 ? LV_SYMBOL_BATTERY_2 :
	       cap >= 15 ? LV_SYMBOL_BATTERY_1 : LV_SYMBOL_BATTERY_EMPTY;
}

static const char *weather_label(enum weather_mood mood)
{
	switch (mood) {
	case WX_CLEAR:         return tr("Clear");
	case WX_PARTLY_CLOUDY: return tr("Partly cloudy");
	case WX_CLOUDY:        return tr("Cloudy");
	case WX_OVERCAST:      return tr("Overcast");
	case WX_FOG:           return tr("Fog");
	case WX_DRIZZLE:       return tr("Drizzle");
	case WX_RAIN:          return tr("Rain");
	case WX_HEAVY_RAIN:    return tr("Heavy rain");
	case WX_THUNDER:       return tr("Thunderstorm");
	case WX_SLEET:         return tr("Sleet");
	case WX_ICE_PELLETS:   return tr("Hail");
	case WX_SNOW:          return tr("Snow");
	case WX_HEAVY_SNOW:    return tr("Heavy snow");
	default:               return "";
	}
}

static enum wx_icon_kind weather_icon_for(enum weather_mood mood, bool night, uint32_t *color_out)
{
	switch (mood) {
	case WX_CLEAR:
		*color_out = night ? 0xDCEBFFU : 0xFFD166U;
		return night ? WX_ICON_MOON : WX_ICON_SUN;
	case WX_PARTLY_CLOUDY:
		*color_out = 0xA8D4F0U;
		return night ? WX_ICON_CLOUD : WX_ICON_PARTLY;
	case WX_CLOUDY:
	case WX_OVERCAST:
		*color_out = 0xB8C7D6U;
		return WX_ICON_CLOUD;
	case WX_FOG:
		*color_out = 0xB8C7D6U;
		return WX_ICON_FOG;
	case WX_DRIZZLE:
	case WX_RAIN:
	case WX_HEAVY_RAIN:
	case WX_SLEET:
		*color_out = 0x8ECAE6U;
		return WX_ICON_RAIN;
	case WX_THUNDER:
		*color_out = 0xFFBE55U;
		return WX_ICON_STORM;
	case WX_ICE_PELLETS:
	case WX_SNOW:
	case WX_HEAVY_SNOW:
		*color_out = 0xCBE8FFU;
		return WX_ICON_SNOW;
	default:
		*color_out = 0xB8C7D6U;
		return WX_ICON_CLOUD;
	}
}

static lv_obj_t *make_box(lv_obj_t *parent, int x, int y, int w, int h)
{
	lv_obj_t *o = lv_obj_create(parent);

	lv_obj_remove_style_all(o);
	lv_obj_set_clickable(o, false);
	lv_obj_set_scrollable(o, false);
	lv_obj_set_pos(o, x, y);
	lv_obj_set_size(o, w, h);
	return o;
}

static void update_palette(struct desk_clock *s, bool dim_mode)
{
	bool opensky = ui_theme_is_opensky();
	uint32_t bg_top, bg_bot, fg_clock, fg_sub, card_bg, card_border, arc_track, btn_bg;
	lv_opa_t tick_opa, card_opa;

	if (s->last_dim == (int)dim_mode && s->last_opensky == (int)opensky)
		return;
	s->last_dim = (int)dim_mode;
	s->last_opensky = (int)opensky;

	if (opensky) {
		bg_top = dim_mode ? 0x02060DU : 0x040A14U;
		bg_bot = dim_mode ? 0x040B16U : 0x091628U;
		fg_clock = dim_mode ? 0x8FA8C4U : 0xE8F1FCU;
		fg_sub = dim_mode ? 0x7A93ADU : 0xA8C2DCU;
		card_bg = dim_mode ? 0x081322U : 0x0E2036U;
		card_border = dim_mode ? 0x1A304AU : 0x2D4E73U;
		arc_track = dim_mode ? 0x102033U : 0x1D324AU;
		btn_bg = dim_mode ? 0x12263EU : 0x1B3654U;
		tick_opa = dim_mode ? 40 : 72;
		card_opa = dim_mode ? 185 : 210;
	} else {
		bg_top = 0x000000U;
		bg_bot = 0x000000U;
		fg_clock = dim_mode ? 0x9AA4B0U : 0xF2F5F8U;
		fg_sub = dim_mode ? 0x7E8690U : 0xB0B8C2U;
		card_bg = dim_mode ? 0x0D0F12U : 0x14161BU;
		card_border = dim_mode ? 0x1F242CU : 0x2B303AU;
		arc_track = dim_mode ? 0x16191EU : 0x1F232AU;
		btn_bg = dim_mode ? 0x1A1E26U : 0x242830U;
		tick_opa = dim_mode ? 36 : 64;
		card_opa = dim_mode ? 200 : 230;
	}

	if (opensky && !dim_mode) {
		const lv_image_dsc_t *grad = opensky_grad_image(bg_top, bg_bot);
		lv_obj_set_style_bg_color(s->root, lv_color_hex(bg_top), 0);
		lv_obj_set_style_bg_image_src(s->root, grad, 0);
		lv_obj_set_style_bg_image_opa(s->root, grad ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
	} else {
		lv_obj_set_style_bg_image_src(s->root, NULL, 0);
		lv_obj_set_style_bg_color(s->root, lv_color_hex(bg_bot), 0);
	}

	lv_obj_set_style_arc_color(s->bat_arc, lv_color_hex(arc_track), LV_PART_MAIN);
	for (int i = 0; i < 4; i++) {
		lv_obj_set_style_bg_color(s->ticks[i], lv_color_hex(fg_sub), 0);
		lv_obj_set_style_bg_opa(s->ticks[i], tick_opa, 0);
	}

	lv_obj_set_style_text_color(s->clock_lbl, lv_color_hex(fg_clock), 0);
	lv_obj_set_style_text_color(s->sec_lbl, lv_color_hex(fg_sub), 0);
	lv_obj_set_style_text_color(s->ampm_lbl, lv_color_hex(fg_sub), 0);
	lv_obj_set_style_text_color(s->date_lbl, lv_color_hex(fg_sub), 0);
	lv_obj_set_style_text_color(s->bat_lbl, lv_color_hex(fg_sub), 0);
	lv_obj_set_style_text_color(s->wx_lbl, lv_color_hex(fg_sub), 0);
	lv_obj_set_style_image_opa(s->wx_icon, dim_mode ? 195 : LV_OPA_COVER, 0);

	lv_obj_set_style_bg_color(s->mini_card, lv_color_hex(card_bg), 0);
	lv_obj_set_style_bg_opa(s->mini_card, card_opa, 0);
	lv_obj_set_style_border_color(s->mini_card, lv_color_hex(card_border), 0);
	lv_obj_set_style_text_color(s->title_lbl, lv_color_hex(fg_clock), 0);
	lv_obj_set_style_text_color(s->artist_lbl, lv_color_hex(fg_sub), 0);
	lv_obj_set_style_bg_opa(s->prog_bar, LV_OPA_COVER, LV_PART_MAIN);
	lv_obj_set_style_bg_color(s->prog_bar, lv_color_hex(arc_track), LV_PART_MAIN);
	lv_obj_set_style_bg_opa(s->prog_bar, LV_OPA_COVER, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(s->prog_bar, lv_color_hex(fg_sub), LV_PART_INDICATOR);

	lv_obj_set_style_bg_color(s->play_btn, lv_color_hex(btn_bg), 0);
	lv_obj_set_style_text_color(s->play_lbl, lv_color_hex(fg_clock), 0);
	lv_obj_set_style_bg_color(s->rot_btn, lv_color_hex(card_bg), 0);
	lv_obj_set_style_bg_opa(s->rot_btn, card_opa, 0);
	lv_obj_set_style_border_color(s->rot_btn, lv_color_hex(card_border), 0);
	lv_obj_set_style_text_color(s->rot_lbl, lv_color_hex(fg_sub), 0);

	/* Force battery/weather colors to re-sync under the new dim palette. */
	s->last_bat_valid = -1;
	s->last_wx_valid = -1;
}

static void update_battery(struct desk_clock *s, bool dim_mode)
{
	int cap = app.bat.valid ? LV_CLAMP(0, app.bat.cap, 100) : -1;
	int powered = app.sys.powered ? 1 : 0;
	int valid = app.bat.valid ? 1 : 0;
	bool charging, full_held, low;
	uint32_t arc_hex, icon_hex;
	const char *sym;
	char buf[16];

	if (valid == s->last_bat_valid && cap == s->last_bat_cap &&
	    powered == s->last_powered && !strcmp(app.bat.state, s->last_bat_state))
		return;

	s->last_bat_valid = valid;
	s->last_bat_cap = cap;
	s->last_powered = powered;
	snprintf(s->last_bat_state, sizeof(s->last_bat_state), "%s", app.bat.state);

	charging = valid && !strcmp(app.bat.state, "charging");
	full_held = valid && (!strcmp(app.bat.state, "full") || !strcmp(app.bat.state, "held"));
	low = valid && !powered && cap <= 15;

	if (charging) {
		arc_hex = dim_mode ? 0x34A85BU : 0x4CD97BU;
		icon_hex = arc_hex;
		sym = LV_SYMBOL_CHARGE;
	} else if (full_held || (powered && !valid)) {
		arc_hex = dim_mode ? 0x459DB8U : 0x5CC8E6U;
		icon_hex = arc_hex;
		sym = LV_SYMBOL_USB;
	} else if (low) {
		arc_hex = dim_mode ? 0xC95B54U : 0xFF7B72U;
		icon_hex = arc_hex;
		sym = battery_symbol(cap);
	} else {
		arc_hex = ui_theme_is_opensky()
			  ? (dim_mode ? 0x5C8BB8U : 0x7EB8E6U)
			  : (dim_mode ? 0x708498U : 0xA0B8D0U);
		icon_hex = arc_hex;
		sym = valid ? battery_symbol(cap) : LV_SYMBOL_BATTERY_EMPTY;
	}

	lv_obj_set_style_arc_color(s->bat_arc, lv_color_hex(arc_hex), LV_PART_INDICATOR);
	lv_arc_set_value(s->bat_arc, valid ? cap : (powered ? 100 : 0));
	lv_obj_set_style_text_color(s->bat_icon, lv_color_hex(icon_hex), 0);
	lv_label_set_text(s->bat_icon, sym);
	if (valid)
		snprintf(buf, sizeof(buf), "%d%%", cap);
	else
		snprintf(buf, sizeof(buf), "--%%");
	lv_label_set_text(s->bat_lbl, buf);
}

static void update_weather(struct desk_clock *s, bool night)
{
	int enabled = (ui_theme_is_opensky() && set_get_bool("weather.enabled")) ? 1 : 0;
	int wifi = app.sys.wifi_connected ? 1 : 0;
	struct weather_data w;
	int has_w;

	if (!enabled) {
		if (s->last_wx_enabled == 0)
			return;
		s->last_wx_enabled = 0;
		s->last_wx_valid = -1;
		lv_obj_set_hidden(s->wx_row, true);
		return;
	}

	has_w = weather_current(&w) ? 1 : 0;
	if (s->last_wx_enabled == 1 && has_w == s->last_wx_valid && wifi == s->last_wifi &&
	    (!has_w || ((int)w.mood == s->last_wx_mood && w.temp_c == s->last_wx_temp &&
			(int)night == s->last_wx_night)))
		return;

	s->last_wx_enabled = 1;
	s->last_wx_valid = has_w;
	s->last_wifi = wifi;
	lv_obj_set_hidden(s->wx_row, false);

	if (has_w) {
		char tbuf[16], line[128];
		uint32_t icon_rgb = 0xB8C7D6U;
		enum wx_icon_kind kind = weather_icon_for(w.mood, night, &icon_rgb);
		const char *mood_txt = weather_label(w.mood);

		s->last_wx_mood = (int)w.mood;
		s->last_wx_temp = w.temp_c;
		s->last_wx_night = (int)night;

		weather_format_temp(&w, tbuf, sizeof(tbuf));
		if (mood_txt[0])
			snprintf(line, sizeof(line), "%s · %.80s", tbuf, mood_txt);
		else
			snprintf(line, sizeof(line), "%s", tbuf);
		lv_image_set_src(s->wx_icon, wx_icon_dsc(kind));
		lv_obj_set_style_image_recolor(s->wx_icon, lv_color_hex(icon_rgb), 0);
		lv_obj_set_hidden(s->wx_icon, false);
		lv_label_set_text(s->wx_lbl, line);
	} else {
		lv_obj_set_hidden(s->wx_icon, true);
		lv_label_set_text(s->wx_lbl, tr("Weather offline"));
	}
}

static void update_clock(struct desk_clock *s, const struct tm *tm, bool valid)
{
	int use_24h = set_get_bool("time.24h") ? 1 : 0;
	int show_sec = set_get_bool("display.desk_clock_seconds") ? 1 : 0;
	bool min_changed = !valid ? (s->last_valid != 0 || s->last_24h != use_24h || s->last_show_sec != show_sec)
				  : (s->last_valid != 1 || tm->tm_min != s->last_min || tm->tm_hour != s->last_hour ||
				     tm->tm_mday != s->last_mday || use_24h != s->last_24h || show_sec != s->last_show_sec);

	if (min_changed) {
		int idx = valid ? ((tm->tm_hour * 60) + tm->tm_min) % 12 : (int)(s->fallback_step++ % 12);
		int sx = desk_shifts[idx][0];
		int sy = desk_shifts[idx][1];

		lv_obj_set_pos(s->dial_layer, sx / 2, sy / 2);
		lv_obj_set_pos(s->content, sx, sy);

		if (!valid) {
			lv_label_set_text(s->clock_lbl, "--:--");
			lv_obj_align(s->clock_lbl, LV_ALIGN_TOP_MID, 0, CLOCK_Y);
			lv_obj_set_hidden(s->sec_lbl, true);
			lv_obj_set_hidden(s->ampm_lbl, true);
			lv_obj_set_hidden(s->date_lbl, true);
			s->last_date[0] = 0;
		} else {
			char cbuf[16], dbuf[sizeof(s->last_date)];
			int x_nudge = 0;

			if (use_24h) {
				strftime(cbuf, sizeof(cbuf), "%H:%M", tm);
				lv_label_set_text(s->clock_lbl, cbuf);
				lv_obj_set_hidden(s->ampm_lbl, true);
				x_nudge = show_sec ? -18 : 0;
			} else {
				const char *p = cbuf;

				strftime(cbuf, sizeof(cbuf), "%I:%M", tm);
				if (p[0] == '0')
					p++;
				lv_label_set_text(s->clock_lbl, p);
				lv_label_set_text(s->ampm_lbl, tm->tm_hour >= 12 ? "PM" : "AM");
				lv_obj_set_hidden(s->ampm_lbl, false);
				x_nudge = show_sec ? -18 : -14;
			}

			lv_obj_align(s->clock_lbl, LV_ALIGN_TOP_MID, x_nudge, CLOCK_Y);
			lv_obj_update_layout(s->clock_lbl);

			if (show_sec) {
				lv_obj_set_hidden(s->sec_lbl, false);
				lv_obj_align_to(s->sec_lbl, s->clock_lbl, LV_ALIGN_OUT_RIGHT_BOTTOM, 4, -14);
				if (!use_24h)
					lv_obj_align_to(s->ampm_lbl, s->clock_lbl, LV_ALIGN_OUT_RIGHT_TOP, 5, 16);
			} else {
				lv_obj_set_hidden(s->sec_lbl, true);
				if (!use_24h)
					lv_obj_align_to(s->ampm_lbl, s->clock_lbl, LV_ALIGN_OUT_RIGHT_BOTTOM, 5, -13);
			}

			strftime(dbuf, sizeof(dbuf), "%A, %d %b", tm);
			if (strcmp(dbuf, s->last_date)) {
				snprintf(s->last_date, sizeof(s->last_date), "%s", dbuf);
				lv_label_set_text(s->date_lbl, dbuf);
			}
			lv_obj_set_hidden(s->date_lbl, false);
		}

		s->last_min = valid ? tm->tm_min : -1;
		s->last_hour = valid ? tm->tm_hour : -1;
		s->last_mday = valid ? tm->tm_mday : -1;
		s->last_24h = use_24h;
		s->last_show_sec = show_sec;
		s->last_valid = valid ? 1 : 0;
		s->last_sec = -1;
	}

	if (show_sec && valid && tm->tm_sec != s->last_sec) {
		char sbuf[16];
		unsigned sec = (unsigned)(tm->tm_sec >= 0 && tm->tm_sec < 60 ? tm->tm_sec : 0);

		s->last_sec = tm->tm_sec;
		snprintf(sbuf, sizeof(sbuf), ":%02u", sec);
		lv_label_set_text(s->sec_lbl, sbuf);
	}
}

static void update_player(struct desk_clock *s)
{
	const char *uri = app.mpd.cur.uri;
	const char *title = uri[0] ? (app.mpd.cur.title[0] ? app.mpd.cur.title : uri) : tr("Nothing playing");
	const char *artist = uri[0] ? app.mpd.cur.artist : "";
	int st = (int)app.mpd.state;
	int qlen = app.mpd.queue_len;
	unsigned total = app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;
	int pct = (uri[0] && total) ? (int)((uint64_t)mpd_elapsed_now() * 100 / total) : -1;

	if (pct > 100)
		pct = 100;

	if (strcmp(uri, s->last_uri) || strcmp(title, s->last_title) ||
	    strcmp(artist, s->last_artist) || st != s->last_mpd_state || qlen != s->last_qlen) {
		bool has_track = uri[0] != 0;
		bool has_artist = has_track && artist[0] != 0;
		bool show_btn = has_track || qlen > 0;
		int text_w = show_btn ? 172 : (MINI_W - 28);
		lv_label_long_mode_t marquee = ui_marquee_mode(has_track && st == PS_PLAY);

		snprintf(s->last_uri, sizeof(s->last_uri), "%s", uri);
		snprintf(s->last_title, sizeof(s->last_title), "%s", title);
		snprintf(s->last_artist, sizeof(s->last_artist), "%s", artist);
		s->last_mpd_state = st;
		s->last_qlen = qlen;

		lv_obj_set_width(s->title_lbl, text_w);
		if (lv_label_get_long_mode(s->title_lbl) != marquee)
			lv_label_set_long_mode(s->title_lbl, marquee);
		lv_label_set_text(s->title_lbl, title);
		lv_obj_set_style_text_align(s->title_lbl, show_btn ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, 0);

		lv_obj_set_hidden(s->artist_lbl, !has_artist);
		if (has_artist) {
			lv_obj_set_width(s->artist_lbl, text_w);
			lv_label_set_text(s->artist_lbl, artist);
		}

		if (has_artist)
			lv_obj_align(s->title_lbl, LV_ALIGN_TOP_LEFT, 14, 9);
		else if (show_btn)
			lv_obj_align(s->title_lbl, LV_ALIGN_LEFT_MID, 14, 0);
		else
			lv_obj_align(s->title_lbl, LV_ALIGN_CENTER, 0, 0);

		lv_obj_set_hidden(s->play_btn, !show_btn);
		if (show_btn) {
			bool playing = st == PS_PLAY;
			lv_label_set_text(s->play_lbl, playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
			lv_obj_align(s->play_lbl, LV_ALIGN_CENTER, playing ? 0 : 1, 0);
		}
	}

	if (pct != s->last_prog_pct) {
		s->last_prog_pct = pct;
		lv_obj_set_hidden(s->prog_bar, pct < 0);
		if (pct >= 0)
			lv_bar_set_value(s->prog_bar, pct, LV_ANIM_OFF);
	}
}

static void update_rot_label(struct desk_clock *s)
{
	char buf[24];
	snprintf(buf, sizeof(buf), LV_SYMBOL_REFRESH " %d°", s->rot_deg);
	lv_label_set_text(s->rot_lbl, buf);
}

static void refresh(struct desk_clock *s, uint32_t evs)
{
	time_t now = time(NULL);
	struct tm tm;
	bool valid, night, dim_mode;

	if (!s || s != cur_desk || !app.sys.screen_on)
		return;
	if (evs && lv_screen_active() != s->scr)
		return;

	localtime_r(&now, &tm);
	valid = tm.tm_year >= 125;
	night = valid && (tm.tm_hour < 6 || tm.tm_hour >= 21);

	/* Fast path on 1 Hz tick when only seconds/progress might need updating. */
	if (evs == EV_SECOND) {
		bool show_sec = set_get_bool("display.desk_clock_seconds");
		bool min_same = valid ? (s->last_valid == 1 && tm.tm_min == s->last_min &&
					 tm.tm_hour == s->last_hour && tm.tm_mday == s->last_mday)
				      : (s->last_valid == 0);
		if (min_same) {
			if (show_sec && valid)
				update_clock(s, &tm, valid);
			if (app.mpd.state == PS_PLAY)
				update_player(s);
			return;
		}
	}

	dim_mode = app.sys.dimmed || (set_get_bool("display.desk_clock_dim_night") && night);
	update_palette(s, dim_mode);
	update_clock(s, &tm, valid);
	update_battery(s, dim_mode);
	update_weather(s, night);
	update_player(s);
}

static void on_event(uint32_t evs, void *ctx)
{
	struct desk_clock *s = ctx;

	if (!s || s != cur_desk)
		return;
	if (evs & EV_SETTINGS)
		apply_rotation(s->rot_deg);
	refresh(s, evs);
}

static void on_play_click(lv_event_t *e)
{
	(void)e;
	sysc_send("screen activity");
	mpdc_toggle();
}

static void on_rot_click(lv_event_t *e)
{
	struct desk_clock *s = lv_event_get_user_data(e);

	if (!s || s != cur_desk)
		return;
	sysc_send("screen activity");
	s->rot_deg = s->rot_deg == 0 ? 90 : s->rot_deg == 90 ? 270 : 0;
	state_set_int("desk.rotation", s->rot_deg);
	apply_rotation(s->rot_deg);
	update_rot_label(s);
}

static void on_root_touch(lv_event_t *e)
{
	struct desk_clock *s = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *in = lv_indev_active();
	lv_point_t p = { 0, 0 };

	if (!s || s != cur_desk)
		return;
	if (in)
		lv_indev_get_point(in, &p);
	if (code == LV_EVENT_PRESSED) {
		s->press_x = p.x;
		s->press_y = p.y;
		sysc_send("screen activity");
	} else if (code == LV_EVENT_CLICKED) {
		if (lv_event_get_target_obj(e) != s->root)
			return;
		if (abs(p.x - s->press_x) >= TAP_SLOP_PX || abs(p.y - s->press_y) >= TAP_SLOP_PX)
			return;
		desk_clock_close();
	}
}

static void on_delete(lv_event_t *e)
{
	struct desk_clock *s = lv_event_get_user_data(e);

	if (!s)
		return;
	if (cur_desk == s)
		cur_desk = NULL;
	restore_rotation();
	opensky_saver_touch();
	status_set_visible(!(app.sys.locked && app.sys.screen_on && app.sys.connected));
	free(s);
}

static lv_obj_t *create(void *arg)
{
	static const int tick_pos[4][2] = {
		{ 179, 15 }, { 343, 179 }, { 179, 343 }, { 15, 179 }
	};
	struct desk_clock *s = calloc(1, sizeof(*s));

	(void)arg;
	if (!s)
		return NULL;
	s->auto_entered = pending_auto;
	pending_auto = false;
	s->rot_deg = sanitize_rot(state_get_int("desk.rotation", 0));
	s->last_min = s->last_hour = s->last_mday = s->last_sec = -1;
	s->last_24h = s->last_show_sec = s->last_valid = -1;
	s->last_dim = s->last_opensky = -1;
	s->last_bat_valid = s->last_bat_cap = s->last_powered = -1;
	s->last_wx_enabled = s->last_wx_valid = s->last_wx_mood = s->last_wx_night = s->last_wifi = -1;
	s->last_mpd_state = s->last_qlen = -1;
	s->last_prog_pct = -2;

	s->scr = lv_obj_create(NULL);
	lv_obj_remove_style_all(s->scr);
	lv_obj_set_size(s->scr, SCR_W, SCR_H);
	lv_obj_set_scrollable(s->scr, false);
	lv_obj_set_style_bg_color(s->scr, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(s->scr, LV_OPA_COVER, 0);

	s->root = lv_obj_create(s->scr);
	lv_obj_remove_style_all(s->root);
	lv_obj_set_size(s->root, SCR_W, SCR_H);
	lv_obj_set_pos(s->root, 0, 0);
	lv_obj_set_style_bg_opa(s->root, LV_OPA_COVER, 0);
	lv_obj_set_scrollable(s->root, false);
	lv_obj_set_clickable(s->root, true);
	lv_obj_add_event_cb(s->root, on_root_touch, LV_EVENT_PRESSED, s);
	lv_obj_add_event_cb(s->root, on_root_touch, LV_EVENT_CLICKED, s);
	lv_obj_add_event_cb(s->scr, on_delete, LV_EVENT_DELETE, s);

	s->dial_layer = make_box(s->root, 0, 0, SCR_W, SCR_H);
	s->bat_arc = lv_arc_create(s->dial_layer);
	lv_obj_set_size(s->bat_arc, BAT_ARC_SIZE, BAT_ARC_SIZE);
	lv_obj_center(s->bat_arc);
	lv_arc_set_rotation(s->bat_arc, 270);
	lv_arc_set_bg_angles(s->bat_arc, 0, 360);
	lv_arc_set_range(s->bat_arc, 0, 100);
	lv_obj_set_style_arc_width(s->bat_arc, 4, LV_PART_MAIN);
	lv_obj_set_style_arc_opa(s->bat_arc, 110, LV_PART_MAIN);
	lv_obj_set_style_arc_width(s->bat_arc, 4, LV_PART_INDICATOR);
	lv_obj_set_style_arc_rounded(s->bat_arc, true, LV_PART_INDICATOR);
	lv_obj_remove_style(s->bat_arc, NULL, LV_PART_KNOB);
	lv_obj_set_clickable(s->bat_arc, false);

	for (int i = 0; i < 4; i++) {
		s->ticks[i] = make_box(s->dial_layer, tick_pos[i][0], tick_pos[i][1], 3, 3);
		lv_obj_set_style_radius(s->ticks[i], LV_RADIUS_CIRCLE, 0);
	}

	s->content = make_box(s->root, 0, 0, SCR_W, SCR_H);

	/* Top battery + charging bolt badge */
	s->bat_row = make_box(s->content, 0, BAT_ROW_Y, LV_SIZE_CONTENT, 22);
	lv_obj_set_layout(s->bat_row, LV_LAYOUT_FLEX);
	lv_obj_set_flex_flow(s->bat_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(s->bat_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(s->bat_row, 5, 0);
	lv_obj_align(s->bat_row, LV_ALIGN_TOP_MID, 0, BAT_ROW_Y);

	s->bat_icon = ui_label(s->bat_row, &lv_font_montserrat_14, "");
	lv_obj_set_clickable(s->bat_icon, false);
	s->bat_lbl = ui_label(s->bat_row, &lv_font_montserrat_14, "");
	lv_obj_set_clickable(s->bat_lbl, false);

	/* Weather summary row */
	s->wx_row = make_box(s->content, 0, WX_ROW_Y, LV_SIZE_CONTENT, 24);
	lv_obj_set_layout(s->wx_row, LV_LAYOUT_FLEX);
	lv_obj_set_flex_flow(s->wx_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(s->wx_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(s->wx_row, 6, 0);
	lv_obj_align(s->wx_row, LV_ALIGN_TOP_MID, 0, WX_ROW_Y);

	s->wx_icon = lv_image_create(s->wx_row);
	lv_obj_set_clickable(s->wx_icon, false);
	lv_obj_set_style_image_recolor_opa(s->wx_icon, LV_OPA_COVER, 0);
	s->wx_lbl = ui_label(s->wx_row, app.font.s, "");
	lv_obj_set_clickable(s->wx_lbl, false);

	/* Big tabular clock + optional seconds + AM/PM */
	s->clock_lbl = ui_label(s->content, app.font.clock, "");
	lv_obj_set_clickable(s->clock_lbl, false);
	lv_obj_align(s->clock_lbl, LV_ALIGN_TOP_MID, 0, CLOCK_Y);

	s->sec_lbl = ui_label(s->content, app.font.l, "");
	lv_obj_set_clickable(s->sec_lbl, false);
	lv_obj_set_width(s->sec_lbl, 42);
	lv_obj_set_style_text_align(s->sec_lbl, LV_TEXT_ALIGN_LEFT, 0);
	lv_obj_set_hidden(s->sec_lbl, true);

	s->ampm_lbl = ui_label(s->content, &lv_font_montserrat_14, "");
	lv_obj_set_clickable(s->ampm_lbl, false);
	lv_obj_set_hidden(s->ampm_lbl, true);

	/* Crisp date */
	s->date_lbl = ui_label(s->content, app.font.m, "");
	lv_obj_set_clickable(s->date_lbl, false);
	lv_obj_set_style_text_align(s->date_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_align(s->date_lbl, LV_ALIGN_TOP_MID, 0, DATE_Y);

	/* Compact bottom mini-player strip */
	s->mini_card = make_box(s->content, (SCR_W - MINI_W) / 2, MINI_Y, MINI_W, MINI_H);
	lv_obj_set_style_radius(s->mini_card, 20, 0);
	lv_obj_set_style_bg_opa(s->mini_card, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(s->mini_card, 1, 0);
	lv_obj_set_style_border_opa(s->mini_card, LV_OPA_80, 0);

	s->title_lbl = ui_label(s->mini_card, app.font.s, "");
	lv_obj_set_clickable(s->title_lbl, false);
	lv_obj_set_size(s->title_lbl, 172, lv_font_get_line_height(app.font.s));
	lv_label_set_long_mode(s->title_lbl, LV_LABEL_LONG_MODE_DOTS);

	s->artist_lbl = ui_label(s->mini_card, &lv_font_montserrat_14, "");
	lv_obj_set_clickable(s->artist_lbl, false);
	lv_obj_set_size(s->artist_lbl, 172, lv_font_get_line_height(&lv_font_montserrat_14));
	lv_label_set_long_mode(s->artist_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_align(s->artist_lbl, LV_ALIGN_TOP_LEFT, 14, 30);

	s->prog_bar = lv_bar_create(s->mini_card);
	lv_obj_set_clickable(s->prog_bar, false);
	lv_obj_set_size(s->prog_bar, 172, 2);
	lv_obj_set_pos(s->prog_bar, 14, 51);
	lv_bar_set_range(s->prog_bar, 0, 100);
	lv_obj_set_style_radius(s->prog_bar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
	lv_obj_set_style_radius(s->prog_bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
	lv_obj_set_hidden(s->prog_bar, true);

	s->play_btn = ui_round_button(s->mini_card, LV_SYMBOL_PLAY, 38, on_play_click, s);
	lv_obj_align(s->play_btn, LV_ALIGN_RIGHT_MID, -10, 0);
	lv_obj_set_ext_click_area(s->play_btn, 6);
	lv_obj_set_style_bg_opa(s->play_btn, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(s->play_btn, 0, 0);
	s->play_lbl = lv_obj_get_child(s->play_btn, 0);
	lv_obj_set_style_text_font(s->play_lbl, &lv_font_montserrat_16, 0);

	/* Quick orientation toggle pill (0 / 90 / 270 deg) */
	s->rot_btn = lv_button_create(s->content);
	lv_obj_remove_style_all(s->rot_btn);
	lv_obj_set_size(s->rot_btn, ROT_W, ROT_H);
	lv_obj_align(s->rot_btn, LV_ALIGN_TOP_MID, 0, ROT_Y);
	lv_obj_set_style_radius(s->rot_btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_border_width(s->rot_btn, 1, 0);
	lv_obj_set_style_border_opa(s->rot_btn, LV_OPA_70, 0);
	lv_obj_set_ext_click_area(s->rot_btn, 8);
	lv_obj_add_event_cb(s->rot_btn, on_rot_click, LV_EVENT_CLICKED, s);
	s->rot_lbl = ui_label(s->rot_btn, &lv_font_montserrat_14, "");
	lv_obj_set_clickable(s->rot_lbl, false);
	lv_obj_center(s->rot_lbl);
	update_rot_label(s);

	cur_desk = s;
	apply_rotation(s->rot_deg);
	refresh(s, 0);
	app_listen(s->scr, EV_SECOND | EV_SONG | EV_STATUS | EV_BAT | EV_SYS | EV_SETTINGS | EV_WEATHER, on_event, s);
	return s->scr;
}

static void shown(lv_obj_t *scr)
{
	status_set_visible(false);
	if (cur_desk && cur_desk->scr == scr) {
		apply_rotation(cur_desk->rot_deg);
		refresh(cur_desk, 0);
	}
}

const struct screen_ops scr_desk = {
	.name = "desk",
	.create = create,
	.shown = shown,
};

static bool can_auto_enter(void)
{
	return app.sys.connected && app.sys.screen_on && !app.sys.shutting_down &&
	       !app.sys.locked && !app.safe_mode && !strcmp(disc_boot_mode(), "player") &&
	       !opensky_splash_active() && !opensky_firstrun_active() &&
	       !ui_modal_active() && !shade_is_open() && !desk_clock_active();
}

void desk_clock_open(bool auto_entered)
{
	if (desk_clock_active() || app.sys.shutting_down || !app.sys.screen_on || app.sys.locked)
		return;
	if (strcmp(disc_boot_mode(), "player") != 0)
		return;
	pending_auto = auto_entered;
	nav_push(&scr_desk, NULL);
	if (!cur_desk)
		pending_auto = false;
}

void desk_clock_close(void)
{
	restore_rotation();
	opensky_saver_touch();
	if (!desk_clock_active())
		return;
	ui_modal_close_all();
	shade_close();
	if (nav_top() == &scr_desk)
		nav_back();
}

bool desk_clock_active(void)
{
	return cur_desk != NULL && nav_top() == &scr_desk;
}

int desk_clock_rotation(void)
{
	return cur_desk ? cur_desk->rot_deg : 0;
}

void desk_clock_on_power(bool initial)
{
	if (initial || !have_power_baseline) {
		have_power_baseline = true;
		last_powered = app.sys.powered;
		return;
	}
	if (!last_powered && app.sys.powered) {
		last_powered = true;
		if (set_get_int("display.desk_clock") == 2 && can_auto_enter()) {
			if (opensky_saver_active())
				opensky_saver_close();
			desk_clock_open(true);
		}
	} else if (last_powered && !app.sys.powered) {
		last_powered = false;
		if (desk_clock_active() && (cur_desk->auto_entered || set_get_int("display.desk_clock") == 2))
			desk_clock_close();
	}
}
