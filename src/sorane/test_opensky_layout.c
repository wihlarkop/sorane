/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Standalone unit tests for Open Sky 360x360 round-screen layout geometry.
 * Pure ISO C11, zero LVGL dependencies.
 */
#include <sorane/opensky_layout.h>

#include <assert.h>
#include <stdio.h>

static void assert_no_pairwise_overlap(const struct sor_rect *rects, size_t n,
				       const char *label)
{
	for (size_t i = 0; i < n; i++) {
		for (size_t j = i + 1; j < n; j++) {
			if (sor_rect_overlaps(rects[i], rects[j])) {
				fprintf(stderr, "OVERLAP on %s: rect[%zu] (%d,%d,%d,%d) vs rect[%zu] (%d,%d,%d,%d)\n",
					label,
					i, rects[i].x, rects[i].y, rects[i].w, rects[i].h,
					j, rects[j].x, rects[j].y, rects[j].w, rects[j].h);
				assert(0);
			}
		}
	}
}

static void test_all_screens_round_safe(void)
{
	assert(!sor_opensky_layout_validate(SOR_OPENSKY_SCREEN_COUNT, 4));
	assert(!sor_opensky_layout_validate(SOR_OPENSKY_HOME, 3));
	assert(!sor_opensky_layout_validate(SOR_OPENSKY_HOME, 180));

	for (int s = 0; s < SOR_OPENSKY_SCREEN_COUNT; s++) {
		enum sor_opensky_screen scr = (enum sor_opensky_screen)s;
		struct sor_rect rects[16];
		size_t n = sor_opensky_layout_rects(scr, rects, sizeof(rects) / sizeof(rects[0]));
		double worst_dist = 0.0;

		assert(n > 0 && n <= sizeof(rects) / sizeof(rects[0]));
		assert(sor_opensky_layout_validate(scr, SOR_OPENSKY_MIN_MARGIN_PX));

		for (size_t i = 0; i < n; i++) {
			double d = sor_rect_max_corner_dist(
				rects[i].x, rects[i].y,
				rects[i].w, rects[i].h,
				SOR_SCREEN_CX, SOR_SCREEN_CY);
			assert(d > 0.0);
			assert(sor_rect_in_round_screen(
				rects[i].x, rects[i].y,
				rects[i].w, rects[i].h,
				SOR_SCREEN_RADIUS, SOR_OPENSKY_MIN_MARGIN_PX));
			if (d > worst_dist)
				worst_dist = d;
		}
		printf("  %-12s: %2zu rects, max_corner_dist=%.2f px (margin=%.2f px)\n",
		       sor_opensky_screen_name(scr), n, worst_dist,
		       (double)SOR_SCREEN_RADIUS - worst_dist);
	}
}

static void test_no_overlaps_and_eq_safety(void)
{
	const struct sor_opensky_home_layout  *home  = sor_opensky_home();
	const struct sor_opensky_np_layout    *np    = sor_opensky_np();
	const struct sor_opensky_eq_layout    *eq    = sor_opensky_eq();
	const struct sor_opensky_lock_layout  *lock  = sor_opensky_lock();
	const struct sor_opensky_shade_layout *shade = sor_opensky_shade();

	struct sor_rect home_zones[] = {
		home->header, home->status, home->carousel_card,
		home->nav_prev, home->nav_next, home->footer_pill,
	};
	struct sor_rect np_zones[] = {
		np->top_meta, np->art_box, np->side_left, np->side_right,
		np->progress_bar, np->title, np->artist, np->format,
		np->btn_prev, np->btn_play, np->btn_next, np->bottom_actions,
	};
	struct sor_rect eq_zones[] = {
		eq->header, eq->output_bar, eq->chart_box,
		eq->band_summary, eq->manage_pill,
	};
	struct sor_rect lock_zones[] = {
		lock->status, lock->clock, lock->art_slot,
		lock->track_summary, lock->unlock_hint,
	};
	struct sor_rect shade_zones[] = {
		shade->grabber, shade->tile_wifi, shade->tile_bt, shade->tile_out,
		shade->tile_mode, shade->tile_lock, shade->brightness_slider,
		shade->volume_readout, shade->footer_info,
	};

	assert_no_pairwise_overlap(home_zones,  sizeof(home_zones)  / sizeof(home_zones[0]),  "home");
	assert_no_pairwise_overlap(np_zones,    sizeof(np_zones)    / sizeof(np_zones[0]),    "now_playing");
	assert_no_pairwise_overlap(eq_zones,    sizeof(eq_zones)    / sizeof(eq_zones[0]),    "eq");
	assert_no_pairwise_overlap(lock_zones,  sizeof(lock_zones)  / sizeof(lock_zones[0]),  "lock");
	assert_no_pairwise_overlap(shade_zones, sizeof(shade_zones) / sizeof(shade_zones[0]), "shade");

	/* Touch target minimums for primary interactive controls. */
	assert(home->nav_prev.w >= SOR_MIN_TOUCH_PX && home->nav_prev.h >= SOR_MIN_TOUCH_PX);
	assert(home->nav_next.w >= SOR_MIN_TOUCH_PX && home->nav_next.h >= SOR_MIN_TOUCH_PX);
	assert(np->btn_prev.w >= SOR_MIN_TOUCH_PX && np->btn_prev.h >= SOR_MIN_TOUCH_PX);
	assert(np->btn_play.w >= SOR_MIN_TOUCH_PX && np->btn_play.h >= SOR_MIN_TOUCH_PX);
	assert(np->btn_next.w >= SOR_MIN_TOUCH_PX && np->btn_next.h >= SOR_MIN_TOUCH_PX);
	assert(np->side_left.w >= SOR_MIN_TOUCH_PX && np->side_left.h >= SOR_MIN_TOUCH_PX);
	assert(np->side_right.w >= SOR_MIN_TOUCH_PX && np->side_right.h >= SOR_MIN_TOUCH_PX);
	assert(eq->output_bar.h >= SOR_MIN_TOUCH_PX);
	assert(eq->manage_pill.w >= SOR_MIN_TOUCH_PX && eq->manage_pill.h >= SOR_MIN_TOUCH_PX);
	assert(shade->tile_wifi.w >= SOR_MIN_TOUCH_PX && shade->tile_wifi.h >= SOR_MIN_TOUCH_PX);
	assert(shade->tile_bt.w >= SOR_MIN_TOUCH_PX && shade->tile_bt.h >= SOR_MIN_TOUCH_PX);
	assert(shade->tile_out.w >= SOR_MIN_TOUCH_PX && shade->tile_out.h >= SOR_MIN_TOUCH_PX);

	/* Explicit PR #74 regression contrast: EQ Manage pill is safe (margin >= 10 px),
	 * while the old (263, 47, 70, 34) button clipped outside r=180. */
	assert(!sor_rect_in_round_screen(263, 47, 70, 34, SOR_SCREEN_RADIUS, 0));
	assert(sor_rect_in_round_screen(eq->manage_pill.x, eq->manage_pill.y,
					eq->manage_pill.w, eq->manage_pill.h,
					SOR_SCREEN_RADIUS, 10));
}

int main(void)
{
	test_all_screens_round_safe();
	test_no_overlaps_and_eq_safety();
	puts("test_opensky_layout: ok");
	return 0;
}
