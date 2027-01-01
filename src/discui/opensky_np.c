#include "ui.h"
#include "lang.h"
#include "mpdc.h"
#include "opensky_ab.h"
#include "opensky_meter.h"

#include <disc/settings.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void opensky_np_menu(lv_event_t *e);
void opensky_np_queue(lv_event_t *e);
void opensky_np_info(void);

struct sky_np {
	struct sky *sky;
	struct opensky_meter *meter;
	lv_obj_t *scr, *halo, *cover, *image, *note, *frame, *disc, *title, *artist, *play;
	lv_obj_t *pill, *elapsed, *elapsed_bold, *duration, *heart, *ab_label;
	lv_obj_t *fav_on, *fav_off, *order_icons[5];
	lv_obj_t *wings[2], *ctl[3];
	lv_timer_t *anim, *tap_timer, *heart_timer;
	int mode, angle, pill_y;
	int press_x, press_y;
	bool scrubbing, moved, held, orb_moved, disc_set;
	float last_angle, turn;
	unsigned start, target;
	int orb_song_id, scrub_song_id;
	unsigned orb_total;
	float orb_last, orb_fraction, orb_turn;
	uint32_t sky_text, pending_evs;
	lv_label_long_mode_t marquee_mode;
};

static struct sky_np *orb_capture;

static void wing_update(struct sky_np *n);
static void update_anim(struct sky_np *n);

static void cancel_tap(struct sky_np *n)
{
	if (n->tap_timer) {
		lv_timer_delete(n->tap_timer);
		n->tap_timer = NULL;
	}
}

static bool np_interactive(struct sky_np *n)
{
	return nav_top() == &scr_np && lv_screen_active() == n->scr && !ui_modal_active() &&
	       !shade_is_open() && !app.sys.locked && app.sys.screen_on;
}

static bool scrub_valid(struct sky_np *n, unsigned total)
{
	return total && np_interactive(n) && app.mpd.song_id == n->scrub_song_id &&
	       (app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE);
}

static void update_pill(struct sky_np *n)
{
	unsigned total = app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;
	unsigned elapsed = n->scrubbing ? n->target : mpd_elapsed_now();
	char a[16], b[16], right[24];
	lv_point_t left_size, right_size;
	const lv_font_t *font = app.font.s;

	opensky_ab_scrubbing(n->scrubbing);
	fmt_time(a, sizeof(a), elapsed);
	snprintf(right, sizeof(right), " / %s", total ? fmt_time(b, sizeof(b), total) : "--:--");
	lv_text_get_size(&left_size, a, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
	lv_text_get_size(&right_size, right, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
	lv_obj_set_size(n->pill, left_size.x + right_size.x + (n->scrubbing ? 32 : 24), n->scrubbing ? 32 : 24);
	lv_obj_align(n->pill, LV_ALIGN_TOP_MID, 0, n->pill_y - (n->scrubbing ? 8 : 0));
	lv_label_set_text(n->elapsed, a);
	lv_label_set_text(n->elapsed_bold, a);
	lv_label_set_text(n->duration, right);
	lv_obj_align(n->elapsed, LV_ALIGN_LEFT_MID, n->scrubbing ? 16 : 12, 0);
	lv_obj_align(n->elapsed_bold, LV_ALIGN_LEFT_MID, n->scrubbing ? 17 : 13, 0);
	lv_obj_align(n->duration, LV_ALIGN_LEFT_MID, (n->scrubbing ? 17 : 13) + left_size.x, 0);
}

bool opensky_np_orb_hit(int x, int y)
{
	struct sky_np *n;
	unsigned total;
	if (!ui_theme_is_opensky() || nav_top() != &scr_np || ui_modal_active() || shade_is_open() || app.sys.locked)
		return false;
	n = lv_obj_get_user_data(lv_screen_active());
	total = app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;
	return n && total && (app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE) &&
	       opensky_sky_player_orb_hit(n->sky, x, y);
}

bool opensky_np_orb_begin(int x, int y)
{
	struct sky_np *n;
	unsigned total;
	if (!opensky_np_orb_hit(x, y))
		return false;
	n = lv_obj_get_user_data(lv_screen_active());
	total = app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;
	orb_capture = n;
	cancel_tap(n);
	n->scrubbing = true;
	n->orb_moved = false;
	n->orb_song_id = app.mpd.song_id;
	n->orb_total = total;
	n->target = mpd_elapsed_now();
	n->orb_fraction = (float)n->target / total;
	n->orb_turn = 0;
	n->orb_last = atan2f(x - 180.0f, 180.0f - y);
	update_anim(n);
	update_pill(n);
	return true;
}

void opensky_np_orb_move(int x, int y, bool pressed)
{
	struct sky_np *n = orb_capture;
	unsigned total = app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;
	float angle, delta;
	if (!n) return;
	if (!total || !np_interactive(n) || app.mpd.song_id != n->orb_song_id ||
	    (app.mpd.state != PS_PLAY && app.mpd.state != PS_PAUSE)) {
		n->scrubbing = false;
		orb_capture = NULL;
		opensky_sky_player_progress(n->sky, mpd_elapsed_now(), total);
		update_pill(n);
		update_anim(n);
		return;
	}
	angle = atan2f(x - 180.0f, 180.0f - y);
	delta = angle - n->orb_last;
	if (delta > (float)M_PI) delta -= 2 * (float)M_PI;
	if (delta < -(float)M_PI) delta += 2 * (float)M_PI;
	n->orb_last = angle;
	n->orb_fraction += delta / (2 * (float)M_PI);
	if (n->orb_fraction < 0) n->orb_fraction = 0;
	if (n->orb_fraction > 1) n->orb_fraction = 1;
	n->orb_turn += fabsf(delta);
	if (n->orb_turn > 0.02f) n->orb_moved = true;
	n->target = (unsigned)(n->orb_fraction * n->orb_total);
	if (n->target >= n->orb_total) n->target = n->orb_total > 1000 ? n->orb_total - 1000 : 0;
	opensky_sky_player_progress(n->sky, n->target, n->orb_total);
	update_pill(n);
	if (!pressed) {
		if (n->orb_moved) mpdc_seek_ms(n->target);
		n->scrubbing = false;
		orb_capture = NULL;
		update_pill(n);
		update_anim(n);
	}
}

static void tap_play(lv_timer_t *timer)
{
	struct sky_np *n = lv_timer_get_user_data(timer);
	n->tap_timer = NULL;
	if (!np_interactive(n) || n->scrubbing || n->held || n->moved ||
	    lv_obj_has_state(n->cover, LV_STATE_PRESSED))
		return;
	mpdc_toggle();
}

static void heart_hide(lv_timer_t *timer)
{
	struct sky_np *n = lv_timer_get_user_data(timer);
	n->heart_timer = NULL;
	lv_obj_set_hidden(n->heart, true);
}

static bool animate(struct sky_np *n)
{
	char key[48];

	snprintf(key, sizeof(key), "power.%s.anim", app.sys.profile[0] ? app.sys.profile : "balanced");
	return !n->scrubbing && (n->mode == 2 || n->mode == 3) && app.mpd.state == PS_PLAY &&
	       app.sys.screen_on && lv_screen_active() == n->scr && !ui_modal_active() &&
	       !shade_is_open() && set_get_bool(key);
}

static void animate_cover(lv_timer_t *timer)
{
	struct sky_np *n = lv_timer_get_user_data(timer);
	int fps = set_get_int("ui.anim_fps");

	if (!animate(n)) {
		update_anim(n);
		return;
	}
	n->angle = (n->angle + (n->mode == 3 ? 2000 : 300) / (fps > 0 ? fps : 10)) % 3600;
	lv_image_set_rotation(n->image, n->angle);
}

static void update_anim(struct sky_np *n)
{
	int fps = set_get_int("ui.anim_fps");
	uint32_t period = 1000 / (fps > 0 ? fps : 10);

	if (animate(n)) {
		if (!n->anim)
			n->anim = lv_timer_create(animate_cover, period, n);
		else
			lv_timer_set_period(n->anim, period);
	} else if (n->anim) {
		lv_timer_delete(n->anim);
		n->anim = NULL;
	}
	if (n->mode != 2 && n->mode != 3 && n->angle) {
		n->angle = 0;
		lv_image_set_rotation(n->image, 0);
	}
}

static void cover_event(lv_event_t *e)
{
	struct sky_np *n = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *in = lv_indev_active();
	lv_point_t p;
	lv_area_t area;
	unsigned total = app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;
	float angle;

	if (!in)
		return;
	lv_indev_get_point(in, &p);
	if (code == LV_EVENT_PRESSED) {
		n->press_x = p.x;
		n->press_y = p.y;
		n->moved = n->held = false;
		return;
	}
	if (code == LV_EVENT_SHORT_CLICKED && !n->moved && !n->held) {
		if (n->tap_timer) {
			lv_timer_delete(n->tap_timer);
			n->tap_timer = NULL;
			if (app.mpd.cur.uri[0]) {
				bool before = favs_has(app.mpd.cur.uri);
				favs_toggle(app.mpd.cur.uri);
				wing_update(n);
				if (before != favs_has(app.mpd.cur.uri)) {
					lv_obj_set_hidden(n->heart, false);
					if (n->heart_timer) lv_timer_delete(n->heart_timer);
					n->heart_timer = lv_timer_create(heart_hide, 1000, n);
					lv_timer_set_repeat_count(n->heart_timer, 1);
				}
			}
		} else if (np_interactive(n)) {
			n->tap_timer = lv_timer_create(tap_play, 300, n);
			lv_timer_set_repeat_count(n->tap_timer, 1);
		}
		return;
	}
	if (code == LV_EVENT_LONG_PRESSED) {
		n->held = true;
		cancel_tap(n);
		if (total && (app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE)) {
			lv_obj_get_coords(n->cover, &area);
			angle = atan2f(p.y - (area.y1 + area.y2) / 2.0f, p.x - (area.x1 + area.x2) / 2.0f);
			n->scrubbing = true;
			n->scrub_song_id = app.mpd.song_id;
			n->last_angle = angle;
			n->turn = 0;
			n->start = n->target = mpd_elapsed_now();
			update_anim(n);
			update_pill(n);
		}
		return;
	}
	if (code == LV_EVENT_PRESSING) {
		if (!n->scrubbing) {
			if (abs(p.x - n->press_x) > 12 || abs(p.y - n->press_y) > 12)
				cancel_tap(n);
		} else if (!scrub_valid(n, total)) {
			n->scrubbing = false;
			update_pill(n);
			opensky_sky_player_progress(n->sky, mpd_elapsed_now(), total);
			update_anim(n);
		} else {
			float delta;
			int64_t target;
			lv_obj_get_coords(n->cover, &area);
			angle = atan2f(p.y - (area.y1 + area.y2) / 2.0f, p.x - (area.x1 + area.x2) / 2.0f);
			delta = angle - n->last_angle;
			if (delta > (float)M_PI) delta -= 2 * (float)M_PI;
			if (delta < -(float)M_PI) delta += 2 * (float)M_PI;
			n->last_angle = angle;
			n->turn += delta;
			target = (int64_t)n->start + (int64_t)(n->turn * 60000 / (2 * (float)M_PI));
			if (target < 0) target = 0;
			if (target > (int64_t)total - 1000) target = total > 1000 ? total - 1000 : 0;
			n->target = (unsigned)target;
			update_pill(n);
			opensky_sky_player_progress(n->sky, n->target, total);
		}
		return;
	}
	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		if (n->scrubbing) {
			bool commit = code == LV_EVENT_RELEASED && scrub_valid(n, total);
			if (commit)
				mpdc_seek_ms(n->target);
			n->scrubbing = false;
			update_pill(n);
			opensky_sky_player_progress(n->sky, commit ? n->target : mpd_elapsed_now(), total);
			update_anim(n);
			return;
		}
		if (code == LV_EVENT_PRESS_LOST) {
			cancel_tap(n);
			return;
		}
		if (!n->held) {
			int dx = p.x - n->press_x, dy = p.y - n->press_y;
			if (abs(dx) > 35 && abs(dx) > abs(dy)) {
				n->moved = true;
				cancel_tap(n);
				if (dx < 0) mpdc_next(); else mpdc_prev();
			} else if (dy < -35 && -dy > abs(dx)) {
				n->moved = true;
				cancel_tap(n);
				if (lyrics_current() || lyrics_pending()) coverview_open(1); else opensky_np_info();
			}
		}
	}
}

static void control(lv_event_t *e)
{
	struct sky_np *n = lv_obj_get_user_data(lv_obj_get_parent(lv_event_get_target_obj(e)));
	if (n) cancel_tap(n);
	switch ((int)(intptr_t)lv_event_get_user_data(e)) {
	case 0: mpdc_prev(); break;
	case 1: mpdc_toggle(); break;
	case 2: mpdc_next(); break;
	}
}

static void icon_piece(lv_obj_t *button, int x, int y, int w, int h, int radius)
{
	lv_obj_t *piece = lv_obj_create(button);

	lv_obj_remove_style_all(piece);
	lv_obj_set_size(piece, w, h);
	lv_obj_align(piece, LV_ALIGN_CENTER, x, y);
	lv_obj_set_style_radius(piece, radius, 0);
	lv_obj_set_style_bg_color(piece, ui_color_on_accent(), 0);
	lv_obj_set_style_bg_opa(piece, LV_OPA_COVER, 0);
	lv_obj_set_clickable(piece, false);
}

static void wing_piece(lv_obj_t *parent, int x, int y, int w, int h, int radius)
{
	lv_obj_t *piece = lv_obj_create(parent);
	lv_obj_remove_style_all(piece);
	lv_obj_set_size(piece, w, h);
	lv_obj_align(piece, LV_ALIGN_CENTER, x, y);
	lv_obj_set_style_radius(piece, radius, 0);
	lv_obj_set_style_bg_color(piece, ui_color_sky_ink(), 0);
	lv_obj_set_style_bg_opa(piece, LV_OPA_COVER, 0);
	lv_obj_set_clickable(piece, false);
}

static lv_obj_t *wing_heart(lv_obj_t *parent, bool filled)
{
	static const char *const solid[] = { ".##.##.", "#######", "#######", ".#####.", "..###..", "...#..." };
	static const lv_point_precise_t outline[] = { { 10, 18 }, { 2, 10 }, { 1, 7 }, { 1, 4 }, { 3, 2 }, { 6, 1 },
		{ 8, 2 }, { 10, 4 }, { 12, 2 }, { 14, 1 }, { 17, 2 }, { 19, 4 }, { 19, 7 }, { 18, 10 }, { 10, 18 } };
	lv_obj_t *icon = lv_obj_create(parent);
	lv_obj_remove_style_all(icon);
	lv_obj_set_size(icon, 30, 30);
	lv_obj_center(icon);
	lv_obj_set_clickable(icon, false);
	if (filled) {
		for (int y = 0; y < 6; y++)
			for (int x = 0; x < 7; x++)
				if (solid[y][x] == '#')
					wing_piece(icon, (x - 3) * 3, (y - 3) * 3, 3, 3, 0);
	} else {
		lv_obj_t *line = lv_line_create(icon);
		lv_line_set_points(line, outline, sizeof(outline) / sizeof(outline[0]));
		lv_obj_set_style_line_color(line, ui_color_sky_ink(), 0);
		lv_obj_set_style_line_width(line, 2, 0);
		lv_obj_set_style_line_rounded(line, true, 0);
		lv_obj_center(line);
		lv_obj_set_clickable(line, false);
	}
	return icon;
}

static void wing_favorite(lv_event_t *e)
{
	struct sky_np *n = lv_event_get_user_data(e);
	cancel_tap(n);
	if (app.mpd.cur.uri[0]) favs_toggle(app.mpd.cur.uri);
	wing_update(n);
}

static void wing_queue(lv_event_t *e)
{
	cancel_tap(lv_event_get_user_data(e));
	opensky_np_queue(e);
}

static void wing_menu(lv_event_t *e)
{
	cancel_tap(lv_event_get_user_data(e));
	opensky_np_menu(e);
}

static const char *const wing_orders[5] = { "seq", "random", "noloop", "single", "once" };

static lv_obj_t *wing_line(lv_obj_t *parent, const lv_point_precise_t *pts, size_t n)
{
	lv_obj_t *line = lv_line_create(parent);
	lv_obj_set_size(line, 26, 26);
	lv_obj_set_pos(line, 0, 0);
	lv_line_set_points(line, pts, (uint32_t)n);
	lv_obj_set_style_line_color(line, ui_color_sky_ink(), 0);
	lv_obj_set_style_line_width(line, 2, 0);
	lv_obj_set_style_line_rounded(line, true, 0);
	lv_obj_set_clickable(line, false);
	return line;
}

static lv_obj_t *wing_order_icon(lv_obj_t *parent, int mode)
{
	static const lv_point_precise_t seq_top[] = { { 4, 10 }, { 4, 7 }, { 6, 5 }, { 21, 5 } };
	static const lv_point_precise_t seq_top_h[] = { { 18, 2 }, { 21, 5 }, { 18, 8 } };
	static const lv_point_precise_t seq_bot[] = { { 21, 16 }, { 21, 19 }, { 19, 21 }, { 4, 21 } };
	static const lv_point_precise_t seq_bot_h[] = { { 7, 18 }, { 4, 21 }, { 7, 24 } };
	static const lv_point_precise_t rnd_a[] = { { 3, 7 }, { 8, 7 }, { 16, 19 }, { 21, 19 } };
	static const lv_point_precise_t rnd_b[] = { { 3, 19 }, { 8, 19 }, { 16, 7 }, { 21, 7 } };
	static const lv_point_precise_t rnd_top_h[] = { { 18, 4 }, { 21, 7 }, { 18, 10 } };
	static const lv_point_precise_t rnd_bot_h[] = { { 18, 16 }, { 21, 19 }, { 18, 22 } };
	static const lv_point_precise_t nl_top[] = { { 3, 8 }, { 21, 8 } };
	static const lv_point_precise_t nl_top_h[] = { { 17, 4 }, { 21, 8 }, { 17, 12 } };
	static const lv_point_precise_t nl_bot[] = { { 3, 18 }, { 21, 18 } };
	static const lv_point_precise_t nl_bot_h[] = { { 17, 14 }, { 21, 18 }, { 17, 22 } };
	static const lv_point_precise_t one_stem[] = { { 11, 11 }, { 13, 9 }, { 13, 17 } };
	static const lv_point_precise_t one_base[] = { { 11, 17 }, { 15, 17 } };
	static const lv_point_precise_t once_stem[] = { { 11, 10 }, { 13, 8 }, { 13, 17 } };
	lv_obj_t *icon = lv_obj_create(parent);

	lv_obj_remove_style_all(icon);
	lv_obj_set_size(icon, 26, 26);
	lv_obj_center(icon);
	lv_obj_set_clickable(icon, false);
	if (mode == 0 || mode == 3) {
		wing_line(icon, seq_top, 4);
		wing_line(icon, seq_top_h, 3);
		wing_line(icon, seq_bot, 4);
		wing_line(icon, seq_bot_h, 3);
		if (mode == 3) {
			wing_line(icon, one_stem, 3);
			wing_line(icon, one_base, 2);
		}
	} else if (mode == 1) {
		wing_line(icon, rnd_a, 4);
		wing_line(icon, rnd_b, 4);
		wing_line(icon, rnd_top_h, 3);
		wing_line(icon, rnd_bot_h, 3);
	} else if (mode == 2) {
		wing_line(icon, nl_top, 2);
		wing_line(icon, nl_top_h, 3);
		wing_line(icon, nl_bot, 2);
		wing_line(icon, nl_bot_h, 3);
	} else {
		lv_obj_t *ring = lv_obj_create(icon);
		lv_obj_remove_style_all(ring);
		lv_obj_set_size(ring, 22, 22);
		lv_obj_center(ring);
		lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
		lv_obj_set_style_border_width(ring, 2, 0);
		lv_obj_set_style_border_color(ring, ui_color_sky_ink(), 0);
		lv_obj_set_clickable(ring, false);
		wing_line(icon, once_stem, 3);
		wing_line(icon, one_base, 2);
	}
	return icon;
}

static void wing_order(lv_event_t *e)
{
	struct sky_np *n = lv_event_get_user_data(e);
	int i;
	cancel_tap(n);
	for (i = 0; i < 5; i++) if (!strcmp(wing_orders[i], mpdc_order())) break;
	mpdc_set_order(wing_orders[(i + 1) % 5]);
	wing_update(n);
}

static void wing_update(struct sky_np *n)
{
	const char *order = mpdc_order();
	bool favorite = app.mpd.cur.uri[0] && favs_has(app.mpd.cur.uri);
	if (!n->fav_on) return;
	lv_obj_set_hidden(n->fav_on, !favorite);
	lv_obj_set_hidden(n->fav_off, favorite);
	for (int i = 0; i < 5; i++)
		lv_obj_set_hidden(n->order_icons[i], strcmp(order, wing_orders[i]) != 0);
}

static lv_obj_t *wing_button(lv_obj_t *parent, int x, int y, lv_event_cb_t cb, void *ctx)
{
	lv_obj_t *b = lv_obj_create(parent);
	lv_obj_remove_style_all(b);
	lv_obj_set_size(b, 44, 44);
	lv_obj_set_pos(b, x - 22, y - 22);
	lv_obj_set_scrollable(b, false);
	lv_obj_set_clickable(b, true);
	lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ctx);
	return b;
}

static void wings_create(struct sky_np *n)
{
	lv_obj_t *arc, *b;
	for (int i = 0; i < 2; i++) {
		arc = lv_arc_create(n->scr);
		n->wings[i] = arc;
		lv_obj_set_size(arc, 314, 314);
		lv_obj_center(arc);
		lv_obj_set_style_pad_all(arc, 0, 0);
		lv_arc_set_rotation(arc, i ? 340 : 160);
		lv_arc_set_bg_angles(arc, 0, 40);
		lv_obj_set_style_arc_width(arc, 42, LV_PART_MAIN);
		lv_obj_set_style_arc_color(arc, ui_color_sky_frame(), LV_PART_MAIN);
		lv_obj_set_style_arc_opa(arc, LV_OPA_50, LV_PART_MAIN);
		lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
		lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_INDICATOR);
		lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, LV_PART_KNOB);
		lv_obj_set_clickable(arc, false);
	}
	b = wing_button(n->scr, 52, 133, wing_queue, n);

	{
		static const int widths[] = { 1, 2, 3, 4, 3, 2, 1 };
		for (int i = 0; i < 3; i++)
			wing_piece(b, 4, -7 + i * 7, 14, 2, 1);
		for (int i = 0; i < 7; i++)
			wing_piece(b, -10 + widths[i] / 2, -10 + i, widths[i], 1, 0);
	}
	b = wing_button(n->scr, 52, 227, wing_favorite, n);
	n->fav_off = wing_heart(b, false);
	n->fav_on = wing_heart(b, true);
	b = wing_button(n->scr, 308, 133, wing_menu, n);
	for (int y = -1; y <= 1; y += 2)
		for (int x = -1; x <= 1; x += 2)
			wing_piece(b, x * 6, y * 6, 8, 8, 2);
	b = wing_button(n->scr, 308, 227, wing_order, n);
	for (int i = 0; i < 5; i++)
		n->order_icons[i] = wing_order_icon(b, i);
	wing_update(n);
}

static void update(uint32_t evs, void *ctx)
{
	struct sky_np *n = ctx;

	if (!np_interactive(n))
		cancel_tap(n);
	if (n->scrubbing) {
		unsigned total = app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;
		if (orb_capture == n) {
			if (!total || !np_interactive(n) || app.mpd.song_id != n->orb_song_id ||
			    (app.mpd.state != PS_PLAY && app.mpd.state != PS_PAUSE)) {
				n->scrubbing = false;
				orb_capture = NULL;
			}
		} else if (!scrub_valid(n, total)) {
			n->scrubbing = false;
		}
	}
	opensky_ab_refresh(n->ab_label);
	opensky_ab_scrubbing(n->scrubbing);
	if (evs && (!app.sys.screen_on || lv_screen_active() != n->scr)) {
		update_anim(n);
		n->pending_evs |= evs & ~EV_SECOND;
		return;
	}
	if (evs) {
		evs |= n->pending_evs;
		n->pending_evs = 0;
	} else {
		n->pending_evs = 0;
	}

	const lv_image_dsc_t *cover = cover_current();
	uint32_t text_color = lv_color_to_u32(ui_color_sky_text());

	if (n->sky_text != text_color) {
		bool dark = ui_sky_is_dark();
		lv_color_t ctl_bg = dark ? ui_color_sky_frame() : app.accent;
		lv_color_t ctl_fg = dark ? ui_color_sky_ink() : ui_color_on_accent();
		n->sky_text = text_color;
		lv_obj_set_style_text_color(n->title, ui_color_sky_text(), 0);
		lv_obj_set_style_text_color(n->artist, ui_color_sky_text(), 0);
		lv_obj_set_style_text_color(n->note, ui_color_sky_text(), 0);
		for (int i = 0; i < 2; i++)
			lv_obj_set_style_arc_opa(n->wings[i], dark ? LV_OPA_60 : LV_OPA_50, LV_PART_MAIN);
		for (int i = 0; i < 3; i++) {
			lv_obj_set_style_bg_color(n->ctl[i], ctl_bg, 0);
			lv_obj_set_style_bg_opa(n->ctl[i], LV_OPA_COVER, 0);
			lv_obj_set_style_text_color(lv_obj_get_child(n->ctl[i], 0), ctl_fg, 0);
		}
	}
	if (evs & (EV_COVER | EV_SONG) || !evs)
		opensky_sky_player_cover(n->sky, cover);
	wing_update(n);
	update_pill(n);
	opensky_sky_player_progress(n->sky, n->scrubbing ? n->target : mpd_elapsed_now(),
		app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms);
	n->mode = set_get_enum("ui.cover_mode");
	int size = n->mode == 3 ? 80 : 180;
	lv_obj_set_size(n->cover, size, size);
	lv_obj_align(n->cover, LV_ALIGN_TOP_MID, 0, 52 + (180 - size) / 2);
	lv_obj_set_size(n->frame, size, size);
	lv_obj_center(n->frame);
	lv_obj_set_hidden(n->halo, n->mode == 0);
	lv_obj_set_style_bg_opa(n->cover, n->mode == 0 ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(n->cover, n->mode == 0 ? 0 : 2, 0);
	lv_obj_set_hidden(n->frame, n->mode == 0);
	lv_obj_set_hidden(n->disc, n->mode != 3);
	if (n->mode == 3 && !n->disc_set) {
		const lv_image_dsc_t *disc = vinyl_disc();
		lv_image_set_src(n->disc, disc);
		lv_image_set_scale(n->disc, 256 * 180 / (disc->header.w ? disc->header.w : 180));
		n->disc_set = true;
	}
	update_anim(n);
	if (n->mode != 0 && cover) {
		lv_image_set_src(n->image, cover);
		lv_image_set_pivot(n->image, cover->header.w / 2, cover->header.h / 2);
		lv_image_set_scale(n->image, 256 * (size - 4) / (cover->header.w ? cover->header.w : 360));
		lv_obj_center(n->image);
	}
	lv_obj_set_hidden(n->image, n->mode == 0 || !cover);
	lv_obj_set_hidden(n->note, n->mode == 0 || !!cover);
	lv_label_long_mode_t marquee = ui_marquee_mode(app.mpd.cur.uri[0] != 0);
	if (n->marquee_mode != marquee) {
		n->marquee_mode = marquee;
		lv_label_set_long_mode(n->title, marquee);
		lv_label_set_long_mode(n->artist, marquee);
	}
	const char *title = app.mpd.cur.uri[0] ? (app.mpd.cur.title[0] ? app.mpd.cur.title : app.mpd.cur.uri) : tr("Nothing playing");
	if (strcmp(lv_label_get_text(n->title), title)) lv_label_set_text(n->title, title);
	if (strcmp(lv_label_get_text(n->artist), app.mpd.cur.artist)) lv_label_set_text(n->artist, app.mpd.cur.artist);
	const char *play_sym = app.mpd.state == PS_PLAY ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY;
	if (strcmp(lv_label_get_text(n->play), play_sym)) lv_label_set_text(n->play, play_sym);
}

static void deleted(lv_event_t *e)
{
	struct sky_np *n = lv_event_get_user_data(e);
	if (orb_capture == n) orb_capture = NULL;
	opensky_ab_scrubbing(false);
	if (n->anim)
		lv_timer_delete(n->anim);
	if (n->tap_timer)
		lv_timer_delete(n->tap_timer);
	if (n->heart_timer)
		lv_timer_delete(n->heart_timer);
	free(n);
}

void opensky_np_refresh_fav(lv_obj_t *scr)
{
	struct sky_np *n = scr ? lv_obj_get_user_data(scr) : NULL;
	if (n)
		wing_update(n);
}

void opensky_np_shown(lv_obj_t *scr)
{
	struct sky_np *n = scr ? lv_obj_get_user_data(scr) : NULL;
	if (n) {
		update(0, n);
		opensky_meter_sync(n->meter);
	}
}

lv_obj_t *opensky_np_create(void)
{
	struct sky_np *n = calloc(1, sizeof(*n));
	lv_obj_t *b;
	int artist_y = 284 - lv_font_get_line_height(app.font.s);
	int title_y = artist_y - 4 - lv_font_get_line_height(app.font.m);

	n->pill_y = title_y - 28;
	n->sky_text = UINT32_MAX;

	n->scr = ui_screen("", NULL);
	lv_obj_set_user_data(n->scr, n);
	n->sky = opensky_sky_player_create(n->scr);
	wings_create(n);
	/* The side controls must paint above the translucent wing arcs. */
	opensky_ab_controls(n->scr, &n->ab_label);
	n->meter = opensky_meter_create(n->scr, true);
	n->halo = lv_obj_create(n->scr);
	lv_obj_remove_style_all(n->halo);
	lv_obj_set_size(n->halo, 196, 196);
	lv_obj_align(n->halo, LV_ALIGN_TOP_MID, 0, 44);
	lv_obj_set_style_radius(n->halo, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(n->halo, ui_color_sky_frame(), 0);
	lv_obj_set_style_bg_opa(n->halo, LV_OPA_30, 0);
	lv_obj_set_clickable(n->halo, false);
	lv_obj_set_scrollable(n->halo, false);
	n->disc = lv_image_create(n->scr);
	lv_obj_align(n->disc, LV_ALIGN_TOP_MID, 0, 52);
	lv_obj_set_clickable(n->disc, false);
	n->cover = lv_obj_create(n->scr);
	lv_obj_remove_style_all(n->cover);
	lv_obj_set_size(n->cover, 180, 180);
	lv_obj_align(n->cover, LV_ALIGN_TOP_MID, 0, 52);
	lv_obj_set_style_radius(n->cover, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_clip_corner(n->cover, true, 0);
	lv_obj_set_style_bg_color(n->cover, ui_color_surface(), 0);
	lv_obj_set_style_bg_opa(n->cover, LV_OPA_COVER, 0);
	lv_obj_set_style_border_color(n->cover, ui_color_text(), 0);
	lv_obj_set_style_border_width(n->cover, 2, 0);
	lv_obj_set_scrollable(n->cover, false);
	lv_obj_set_press_lock(n->cover, true);
	lv_obj_add_event_cb(n->cover, cover_event, LV_EVENT_ALL, n);
	n->image = lv_image_create(n->cover);
	lv_obj_set_clickable(n->image, false);
	n->note = ui_label(n->cover, app.font.icon_big, LV_SYMBOL_AUDIO);
	lv_obj_center(n->note);
	n->frame = lv_obj_create(n->cover);
	lv_obj_remove_style_all(n->frame);
	lv_obj_set_size(n->frame, 180, 180);
	lv_obj_center(n->frame);
	lv_obj_set_style_radius(n->frame, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_border_color(n->frame, ui_color_sky_frame(), 0);
	lv_obj_set_style_border_width(n->frame, 2, 0);
	lv_obj_set_clickable(n->frame, false);
	n->pill = lv_obj_create(n->scr);
	lv_obj_remove_style_all(n->pill);
	lv_obj_set_style_radius(n->pill, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(n->pill, ui_color_sky_frame(), 0);
	lv_obj_set_style_bg_opa(n->pill, LV_OPA_90, 0);
	lv_obj_set_style_border_color(n->pill, ui_color_sky_ink(), 0);
	lv_obj_set_style_border_opa(n->pill, LV_OPA_30, 0);
	lv_obj_set_style_border_width(n->pill, 1, 0);
	lv_obj_set_clickable(n->pill, false);
	lv_obj_set_scrollable(n->pill, false);
	n->elapsed = ui_label(n->pill, app.font.s, "");
	n->elapsed_bold = ui_label(n->pill, app.font.s, "");
	n->duration = ui_label(n->pill, app.font.s, "");
	lv_obj_set_style_text_color(n->elapsed, ui_color_sky_ink(), 0);
	lv_obj_set_style_text_color(n->elapsed_bold, ui_color_sky_ink(), 0);
	lv_obj_set_style_text_color(n->duration, ui_color_sky_ink(), 0);
	lv_obj_set_style_text_opa(n->duration, LV_OPA_70, 0);
	n->marquee_mode = LV_LABEL_LONG_MODE_DOTS;
	n->title = ui_label(n->scr, app.font.m, "");
	lv_obj_set_size(n->title, 200, lv_font_get_line_height(app.font.m));
	lv_obj_set_style_text_align(n->title, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(n->title, n->marquee_mode);
	lv_obj_align(n->title, LV_ALIGN_TOP_MID, 0, title_y);
	n->artist = ui_label(n->scr, app.font.s, "");
	lv_obj_set_size(n->artist, 200, lv_font_get_line_height(app.font.s));
	lv_obj_set_style_text_align(n->artist, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(n->artist, n->marquee_mode);
	lv_obj_align(n->artist, LV_ALIGN_TOP_MID, 0, artist_y);
	n->ctl[0] = b = ui_round_button(n->scr, LV_SYMBOL_PREV, 44, control, (void *)0);
	lv_obj_align(b, LV_ALIGN_TOP_MID, -51, 290);
	n->ctl[1] = b = ui_round_button(n->scr, LV_SYMBOL_PLAY, 48, control, (void *)1);
	lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 288);
	n->play = lv_obj_get_child(b, 0);
	n->ctl[2] = b = ui_round_button(n->scr, LV_SYMBOL_NEXT, 44, control, (void *)2);
	lv_obj_align(b, LV_ALIGN_TOP_MID, 51, 290);
	n->heart = lv_obj_create(n->scr);
	lv_obj_remove_style_all(n->heart);
	lv_obj_set_size(n->heart, 48, 48);
	lv_obj_set_style_radius(n->heart, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(n->heart, ui_color_accent(), 0);
	lv_obj_set_style_bg_opa(n->heart, LV_OPA_90, 0);
	lv_obj_set_clickable(n->heart, false);
	lv_obj_align(n->heart, LV_ALIGN_TOP_MID, 0, 112);
	icon_piece(n->heart, -6, -6, 12, 12, LV_RADIUS_CIRCLE);
	icon_piece(n->heart, 6, -6, 12, 12, LV_RADIUS_CIRCLE);
	for (int i = 0; i < 12; i++)
		icon_piece(n->heart, 0, i, 24 - i * 2, 1, 0);
	lv_obj_set_hidden(n->heart, true);
	app_listen(n->scr, EV_STATUS | EV_SONG | EV_COVER | EV_SECOND | EV_SETTINGS | EV_SYS | EV_VOLUME, update, n);
	lv_obj_add_event_cb(n->scr, deleted, LV_EVENT_DELETE, n);
	update(0, n);
	return n->scr;
}
