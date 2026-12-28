/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Open Sky 360x360 round-screen layout geometry for Sorane Next.
 *
 * Pure ISO C11, zero LVGL dependencies, zero dynamic allocation.
 * Every non-empty rectangle is constrained inside the 360x360 circular
 * panel (center 180,180, radius 180) with >= SOR_OPENSKY_MIN_MARGIN_PX
 * (4 px) clearance from the bezel edge.
 */
#ifndef SORANE_OPENSKY_LAYOUT_H
#define SORANE_OPENSKY_LAYOUT_H

#include <sorane/theme.h>

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SOR_OPENSKY_MIN_MARGIN_PX 4

struct sor_rect {
	int x;
	int y;
	int w;
	int h;
};

enum sor_opensky_screen {
	SOR_OPENSKY_HOME = 0,
	SOR_OPENSKY_NOW_PLAYING,
	SOR_OPENSKY_LIST,
	SOR_OPENSKY_EQ,
	SOR_OPENSKY_LOCK,
	SOR_OPENSKY_SHADE,
	SOR_OPENSKY_SCREEN_COUNT
};

/* Home: clock/date header, single destination carousel slot, footer pill. */
struct sor_opensky_home_layout {
	struct sor_rect header;
	struct sor_rect status;
	struct sor_rect carousel_card;
	struct sor_rect nav_prev;
	struct sor_rect nav_next;
	struct sor_rect footer_pill;
};

/* Now Playing: top meta, art/vinyl box, side actions, progress, meta, transport. */
struct sor_opensky_np_layout {
	struct sor_rect top_meta;
	struct sor_rect art_box;
	struct sor_rect side_left;
	struct sor_rect side_right;
	struct sor_rect progress_bar;
	struct sor_rect title;
	struct sor_rect artist;
	struct sor_rect format;
	struct sor_rect btn_prev;
	struct sor_rect btn_play;
	struct sor_rect btn_next;
	struct sor_rect bottom_actions;
};

/* Shared safe geometry for Library/Folders/Playlists/Queue/Settings/Net. */
struct sor_opensky_list_layout {
	struct sor_rect header;
	struct sor_rect list_box;
	struct sor_rect row_top;
	struct sor_rect row_mid;
	struct sor_rect row_bot;
	struct sor_rect footer;
};

/* EQ: header, output/preset bar, response chart box, summary, safe Manage pill. */
struct sor_opensky_eq_layout {
	struct sor_rect header;
	struct sor_rect output_bar;
	struct sor_rect chart_box;
	struct sor_rect band_summary;
	struct sor_rect manage_pill;
};

/* Lock: battery/status row, clock, cover slot, track summary, unlock hint. */
struct sor_opensky_lock_layout {
	struct sor_rect status;
	struct sor_rect clock;
	struct sor_rect art_slot;
	struct sor_rect track_summary;
	struct sor_rect unlock_hint;
};

/* Shade: grabber, quick-settings tiles, brightness slider, volume readout. */
struct sor_opensky_shade_layout {
	struct sor_rect grabber;
	struct sor_rect tile_wifi;
	struct sor_rect tile_bt;
	struct sor_rect tile_out;
	struct sor_rect tile_mode;
	struct sor_rect tile_lock;
	struct sor_rect brightness_slider;
	struct sor_rect volume_readout;
	struct sor_rect footer_info;
};

const struct sor_opensky_home_layout  *sor_opensky_home(void);
const struct sor_opensky_np_layout    *sor_opensky_np(void);
const struct sor_opensky_list_layout  *sor_opensky_list(void);
const struct sor_opensky_eq_layout    *sor_opensky_eq(void);
const struct sor_opensky_lock_layout  *sor_opensky_lock(void);
const struct sor_opensky_shade_layout *sor_opensky_shade(void);

const char *sor_opensky_screen_name(enum sor_opensky_screen screen);
bool sor_rect_is_empty(struct sor_rect r);
bool sor_rect_overlaps(struct sor_rect a, struct sor_rect b);

/*
 * Returns the number of rectangles defined for the given screen and optionally
 * copies up to max_rects entries into out_rects.
 */
size_t sor_opensky_layout_rects(enum sor_opensky_screen screen,
				struct sor_rect *out_rects,
				size_t max_rects);

/*
 * Validates that every non-empty rectangle on `screen` fits inside the
 * 360x360 circular display with `margin_px` clearance from the bezel edge.
 * Rejects invalid screens and margins outside [SOR_OPENSKY_MIN_MARGIN_PX,
 * SOR_SCREEN_RADIUS - 1].
 */
bool sor_opensky_layout_validate(enum sor_opensky_screen screen, int margin_px);

#ifdef __cplusplus
}
#endif

#endif /* SORANE_OPENSKY_LAYOUT_H */
