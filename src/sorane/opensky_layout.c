/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Open Sky 360x360 round-screen layout geometry for Sorane Next.
 * Pure ISO C11, zero LVGL dependencies, zero dynamic allocation.
 */
#include <sorane/opensky_layout.h>

static const struct sor_opensky_home_layout HOME_LAYOUT = {
	.header        = { 100,  30, 160,  72 },
	.status        = {  96, 106, 168,  22 },
	.carousel_card = { 108, 134, 144,  88 },
	.nav_prev      = {  52, 156,  44,  44 },
	.nav_next      = { 264, 156,  44,  44 },
	.footer_pill   = {  70, 234, 220,  76 },
};

static const struct sor_opensky_np_layout NP_LAYOUT = {
	.top_meta       = { 114,  26, 132,  20 },
	.art_box        = { 122,  50, 116, 116 },
	.side_left      = {  48,  92,  44,  44 },
	.side_right     = { 268,  92,  44,  44 },
	.progress_bar   = {  62, 172, 236,  10 },
	.title          = {  52, 186, 256,  22 },
	.artist         = {  62, 210, 236,  18 },
	.format         = {  72, 230, 216,  16 },
	.btn_prev       = {  96, 254,  44,  44 },
	.btn_play       = { 156, 252,  48,  48 },
	.btn_next       = { 220, 254,  44,  44 },
	.bottom_actions = { 108, 304, 144,  28 },
};

static const struct sor_opensky_list_layout LIST_LAYOUT = {
	.header   = { 100,  30, 160,  28 },
	.list_box = {  58,  62, 244, 236 },
	.row_top  = {  58,  62, 244,  48 },
	.row_mid  = {  36, 156, 288,  48 },
	.row_bot  = {  58, 250, 244,  48 },
	.footer   = { 100, 304, 160,  26 },
};

/*
 * Safe EQ geometry: Manage pill sits centered at (110, 286, 140, 44) with
 * max corner distance ~165.5 px (14.5 px inside bezel), avoiding PR #74's
 * clipped top-right (263, 47, 70, 34) button (~202.7 px from center).
 */
static const struct sor_opensky_eq_layout EQ_LAYOUT = {
	.header       = { 100,  30, 160,  28 },
	.output_bar   = {  64,  66, 232,  44 },
	.chart_box    = {  44, 118, 272, 132 },
	.band_summary = {  64, 256, 232,  22 },
	.manage_pill  = { 110, 286, 140,  44 },
};

static const struct sor_opensky_lock_layout LOCK_LAYOUT = {
	.status        = { 114,  24, 132,  24 },
	.clock         = {  82,  54, 196,  76 },
	.art_slot      = { 126, 136, 108, 108 },
	.track_summary = {  64, 250, 232,  46 },
	.unlock_hint   = { 106, 304, 148,  28 },
};

static const struct sor_opensky_shade_layout SHADE_LAYOUT = {
	.grabber           = { 148,  18,  64,  8 },
	.tile_wifi         = {  72,  52,  68, 48 },
	.tile_bt           = { 146,  52,  68, 48 },
	.tile_out          = { 220,  52,  68, 48 },
	.tile_mode         = {  58, 110, 116, 44 },
	.tile_lock         = { 186, 110, 116, 44 },
	.brightness_slider = {  54, 168, 252, 44 },
	.volume_readout    = {  78, 224, 204, 44 },
	.footer_info       = { 100, 278, 160, 28 },
};

const struct sor_opensky_home_layout *sor_opensky_home(void)
{
	return &HOME_LAYOUT;
}

const struct sor_opensky_np_layout *sor_opensky_np(void)
{
	return &NP_LAYOUT;
}

const struct sor_opensky_list_layout *sor_opensky_list(void)
{
	return &LIST_LAYOUT;
}

const struct sor_opensky_eq_layout *sor_opensky_eq(void)
{
	return &EQ_LAYOUT;
}

const struct sor_opensky_lock_layout *sor_opensky_lock(void)
{
	return &LOCK_LAYOUT;
}

const struct sor_opensky_shade_layout *sor_opensky_shade(void)
{
	return &SHADE_LAYOUT;
}

const char *sor_opensky_screen_name(enum sor_opensky_screen screen)
{
	switch (screen) {
	case SOR_OPENSKY_HOME:        return "home";
	case SOR_OPENSKY_NOW_PLAYING: return "now_playing";
	case SOR_OPENSKY_LIST:        return "list";
	case SOR_OPENSKY_EQ:          return "eq";
	case SOR_OPENSKY_LOCK:        return "lock";
	case SOR_OPENSKY_SHADE:       return "shade";
	default:                      return "unknown";
	}
}

bool sor_rect_is_empty(struct sor_rect r)
{
	return r.w <= 0 || r.h <= 0;
}

bool sor_rect_overlaps(struct sor_rect a, struct sor_rect b)
{
	int ax1, ay1, bx1, by1;

	if (sor_rect_is_empty(a) || sor_rect_is_empty(b))
		return false;

	ax1 = a.x + a.w;
	ay1 = a.y + a.h;
	bx1 = b.x + b.w;
	by1 = b.y + b.h;

	return a.x < bx1 && ax1 > b.x && a.y < by1 && ay1 > b.y;
}

static size_t copy_rects(const struct sor_rect *src, size_t count,
			 struct sor_rect *out_rects, size_t max_rects)
{
	if (out_rects && max_rects > 0) {
		size_t n = count < max_rects ? count : max_rects;
		for (size_t i = 0; i < n; i++)
			out_rects[i] = src[i];
	}
	return count;
}

size_t sor_opensky_layout_rects(enum sor_opensky_screen screen,
				struct sor_rect *out_rects,
				size_t max_rects)
{
	switch (screen) {
	case SOR_OPENSKY_HOME: {
		const struct sor_rect rects[] = {
			HOME_LAYOUT.header,
			HOME_LAYOUT.status,
			HOME_LAYOUT.carousel_card,
			HOME_LAYOUT.nav_prev,
			HOME_LAYOUT.nav_next,
			HOME_LAYOUT.footer_pill,
		};
		return copy_rects(rects, sizeof(rects) / sizeof(rects[0]),
				  out_rects, max_rects);
	}
	case SOR_OPENSKY_NOW_PLAYING: {
		const struct sor_rect rects[] = {
			NP_LAYOUT.top_meta,
			NP_LAYOUT.art_box,
			NP_LAYOUT.side_left,
			NP_LAYOUT.side_right,
			NP_LAYOUT.progress_bar,
			NP_LAYOUT.title,
			NP_LAYOUT.artist,
			NP_LAYOUT.format,
			NP_LAYOUT.btn_prev,
			NP_LAYOUT.btn_play,
			NP_LAYOUT.btn_next,
			NP_LAYOUT.bottom_actions,
		};
		return copy_rects(rects, sizeof(rects) / sizeof(rects[0]),
				  out_rects, max_rects);
	}
	case SOR_OPENSKY_LIST: {
		const struct sor_rect rects[] = {
			LIST_LAYOUT.header,
			LIST_LAYOUT.list_box,
			LIST_LAYOUT.row_top,
			LIST_LAYOUT.row_mid,
			LIST_LAYOUT.row_bot,
			LIST_LAYOUT.footer,
		};
		return copy_rects(rects, sizeof(rects) / sizeof(rects[0]),
				  out_rects, max_rects);
	}
	case SOR_OPENSKY_EQ: {
		const struct sor_rect rects[] = {
			EQ_LAYOUT.header,
			EQ_LAYOUT.output_bar,
			EQ_LAYOUT.chart_box,
			EQ_LAYOUT.band_summary,
			EQ_LAYOUT.manage_pill,
		};
		return copy_rects(rects, sizeof(rects) / sizeof(rects[0]),
				  out_rects, max_rects);
	}
	case SOR_OPENSKY_LOCK: {
		const struct sor_rect rects[] = {
			LOCK_LAYOUT.status,
			LOCK_LAYOUT.clock,
			LOCK_LAYOUT.art_slot,
			LOCK_LAYOUT.track_summary,
			LOCK_LAYOUT.unlock_hint,
		};
		return copy_rects(rects, sizeof(rects) / sizeof(rects[0]),
				  out_rects, max_rects);
	}
	case SOR_OPENSKY_SHADE: {
		const struct sor_rect rects[] = {
			SHADE_LAYOUT.grabber,
			SHADE_LAYOUT.tile_wifi,
			SHADE_LAYOUT.tile_bt,
			SHADE_LAYOUT.tile_out,
			SHADE_LAYOUT.tile_mode,
			SHADE_LAYOUT.tile_lock,
			SHADE_LAYOUT.brightness_slider,
			SHADE_LAYOUT.volume_readout,
			SHADE_LAYOUT.footer_info,
		};
		return copy_rects(rects, sizeof(rects) / sizeof(rects[0]),
				  out_rects, max_rects);
	}
	default:
		return 0;
	}
}

bool sor_opensky_layout_validate(enum sor_opensky_screen screen, int margin_px)
{
	struct sor_rect rects[16];
	size_t count;

	if (margin_px < SOR_OPENSKY_MIN_MARGIN_PX || margin_px >= SOR_SCREEN_RADIUS)
		return false;

	count = sor_opensky_layout_rects(screen, rects, sizeof(rects) / sizeof(rects[0]));
	if (count == 0 || count > sizeof(rects) / sizeof(rects[0]))
		return false;

	for (size_t i = 0; i < count; i++) {
		if (sor_rect_is_empty(rects[i]))
			continue;
		if (!sor_rect_in_round_screen(rects[i].x, rects[i].y,
					      rects[i].w, rects[i].h,
					      SOR_SCREEN_RADIUS, margin_px))
			return false;
	}
	return true;
}
