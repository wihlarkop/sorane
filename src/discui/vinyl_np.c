/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "vinyl_deck.h"
#include "ui.h"
#include "lang.h"
#include "mpdc.h"

#include <disc/lyrics.h>
#include <disc/settings.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LABEL_PX 132
#define LABEL_R (LABEL_PX / 2)
#define CX (SCR_W / 2)
#define CY (SCR_H / 2)
#define PIVOT_X 269
#define PIVOT_Y 91
#define ARM_PX 124
#define ARM_START 74
#define ARM_END 102
#define ARM_X 229
#define ARM_Y 82
#define ARM_W 92
#define ARM_H 147
#define BRAKE_MS 330
#define CHANGE_MS 220
#define PLATTER_SPEED 2000 /* Tenths of a degree per second at 33 1/3 rpm. */

enum seek_mode { SEEK_NONE, SEEK_ARM, SEEK_RECORD };

struct deck {
	lv_obj_t *scr, *label_slot, *label, *arm, *arm_shadow, *head, *title, *artist, *time, *play, *favorite;
	lv_obj_t *fav_on, *fav_off;
	lv_timer_t *motion, *tap;
	lv_image_dsc_t label_src;
	uint32_t *label_pixels;
	lv_point_precise_t arm_points[2], shadow_points[2];
	lv_point_t press, tip;
	int label_angle, arm_angle, song_id, seek_song;
	unsigned elapsed_target;
	int64_t seek_origin;
	float seek_angle, seek_turn;
	bool lifted, running, braking, changing, cover_dirty, tracking, moved, held;
	uint32_t brake_tick, change_tick, frame_tick;
	enum seek_mode seek;
};

static unsigned duration(void)
{
	return app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;
}

static bool has_track(void)
{
	return app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE;
}

static bool visible(const struct deck *d)
{
	return lv_screen_active() == d->scr && app.sys.screen_on && !app.sys.locked &&
	       !app.sys.shutting_down && !ui_modal_active() && !shade_is_open() && !opensky_saver_active();
}

static bool animations_enabled(void)
{
	char key[48];

	snprintf(key, sizeof(key), "power.%s.anim", app.sys.profile[0] ? app.sys.profile : "balanced");
	return set_get_bool(key);
}

static void changed_text(lv_obj_t *label, const char *text)
{
	if (strcmp(lv_label_get_text(label), text))
		lv_label_set_text(label, text);
}

static lv_obj_t *heart_icon(lv_obj_t *parent, bool filled)
{
	static const char *const solid[] = { ".##.##.", "#######", "#######", ".#####.", "..###..", "...#..." };
	static const lv_point_precise_t outline[] = { { 10, 18 }, { 2, 10 }, { 1, 7 }, { 1, 4 }, { 3, 2 }, { 6, 1 },
		{ 8, 2 }, { 10, 4 }, { 12, 2 }, { 14, 1 }, { 17, 2 }, { 19, 4 }, { 19, 7 }, { 18, 10 }, { 10, 18 } };
	lv_obj_t *icon = lv_obj_create(parent);

	lv_obj_remove_style_all(icon);
	lv_obj_set_size(icon, 24, 24);
	lv_obj_center(icon);
	lv_obj_set_clickable(icon, false);
	if (filled) {
		for (int y = 0; y < 6; y++) {
			for (int x = 0; x < 7; x++) {
				if (solid[y][x] != '#')
					continue;
				lv_obj_t *px = lv_obj_create(icon);
				lv_obj_remove_style_all(px);
				lv_obj_set_size(px, 3, 3);
				lv_obj_align(px, LV_ALIGN_CENTER, (x - 3) * 3, (y - 3) * 3 + 1);
				lv_obj_set_style_bg_color(px, ui_color_accent(), 0);
				lv_obj_set_style_bg_opa(px, LV_OPA_COVER, 0);
				lv_obj_set_clickable(px, false);
			}
		}
	} else {
		lv_obj_t *line = lv_line_create(icon);
		lv_line_set_points(line, outline, sizeof(outline) / sizeof(outline[0]));
		lv_obj_set_style_line_color(line, ui_color_text(), 0);
		lv_obj_set_style_line_width(line, 2, 0);
		lv_obj_set_style_line_rounded(line, true, 0);
		lv_obj_center(line);
		lv_obj_set_clickable(line, false);
	}
	return icon;
}

void vinyl_player_favorite_changed(lv_obj_t *scr)
{
	struct deck *d = lv_obj_get_user_data(scr);
	bool on = app.mpd.cur.uri[0] && favs_has(app.mpd.cur.uri);

	lv_obj_set_hidden(d->favorite, !app.mpd.cur.uri[0]);
	lv_obj_set_hidden(d->fav_on, !on);
	lv_obj_set_hidden(d->fav_off, on);
	if (on) {
		lv_color_t c = ui_color_accent();
		uint32_t n = lv_obj_get_child_count(d->fav_on);
		for (uint32_t i = 0; i < n; i++)
			lv_obj_set_style_bg_color(lv_obj_get_child(d->fav_on, (int32_t)i), c, 0);
	} else {
		lv_obj_set_style_line_color(lv_obj_get_child(d->fav_off, 0), ui_color_text(), 0);
	}
}

static void set_label_art(struct deck *d)
{
	const lv_image_dsc_t *cover = cover_current();
	int span = cover ? LV_MIN(cover->header.w, cover->header.h) : 0;
	int left = cover ? (cover->header.w - span) / 2 : 0;
	int top = cover ? (cover->header.h - span) / 2 : 0;

	if (!d->label_pixels)
		return;
	for (int y = 0; y < LABEL_PX; ++y) {
		for (int x = 0; x < LABEL_PX; ++x) {
			int dx = x * 2 + 1 - LABEL_PX, dy = y * 2 + 1 - LABEL_PX;
			int r2 = dx * dx + dy * dy;
			uint32_t rgb;

			if (r2 >= LABEL_PX * LABEL_PX)
				rgb = 0;
			else if (r2 >= (LABEL_PX - 4) * (LABEL_PX - 4))
				rgb = 0xFFBA8A5C;
			else if (span && cover->header.cf == LV_COLOR_FORMAT_ARGB8888) {
				const uint8_t *p = cover->data + (top + y * span / LABEL_PX) * cover->header.stride +
					(left + x * span / LABEL_PX) * 4;
				rgb = 0xFF000000 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0];
			} else if ((dy < -24 && dy > -40) || (dy > 20 && dy < 30))
				rgb = 0xFFBC8C5A;
			else
				rgb = 0xFF6E4E35;
			d->label_pixels[y * LABEL_PX + x] = rgb;
		}
	}
	d->cover_dirty = false;
#if defined(LV_CACHE_DEF_SIZE) && LV_CACHE_DEF_SIZE > 0
	lv_image_cache_drop(&d->label_src);
#endif
	lv_obj_invalidate(d->label);
}

static void label_attach(struct deck *d)
{
	if (d->label)
		return;
	d->label_pixels = malloc(LABEL_PX * LABEL_PX * sizeof(*d->label_pixels));
	if (!d->label_pixels)
		return;
	d->label_src = (lv_image_dsc_t) {
		.header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,
			.w = LABEL_PX, .h = LABEL_PX, .stride = LABEL_PX * 4 },
		.data_size = LABEL_PX * LABEL_PX * 4,
		.data = (const uint8_t *)d->label_pixels,
	};
	d->label = lv_image_create(d->label_slot);
	lv_obj_set_clickable(d->label, false);
	lv_image_set_src(d->label, &d->label_src);
	lv_image_set_pivot(d->label, LABEL_R, LABEL_R);
	lv_image_set_rotation(d->label, d->label_angle);
	lv_obj_set_hidden(d->label, d->changing);
	set_label_art(d);
}

static void label_detach(struct deck *d)
{
	if (!d->label)
		return;
	lv_obj_delete(d->label);
	d->label = NULL;
#if defined(LV_CACHE_DEF_SIZE) && LV_CACHE_DEF_SIZE > 0
	lv_image_cache_drop(&d->label_src);
#endif
	free(d->label_pixels);
	d->label_pixels = NULL;
}

static void set_arm(struct deck *d, unsigned progress, unsigned total, bool lifted)
{
	int angle = ARM_START + (total ? (int)((uint64_t)progress * (ARM_END - ARM_START) / total) : 0);
	int lift = lifted ? 5 : 0;
	double radians;

	if (angle == d->arm_angle && lifted == d->lifted)
		return;
	d->arm_angle = angle;
	d->lifted = lifted;
	radians = angle * M_PI / 180.0;
	d->tip.x = PIVOT_X + (int)lround(cos(radians) * ARM_PX);
	d->tip.y = PIVOT_Y + (int)lround(sin(radians) * ARM_PX) - lift;
	d->arm_points[0] = (lv_point_precise_t){ PIVOT_X - ARM_X, PIVOT_Y - ARM_Y };
	d->arm_points[1] = (lv_point_precise_t){ d->tip.x - ARM_X, d->tip.y - ARM_Y };
	for (int i = 0; i < 2; ++i)
		d->shadow_points[i] = (lv_point_precise_t){ d->arm_points[i].x + 2, d->arm_points[i].y + lift + 2 };
	lv_obj_invalidate(d->arm_shadow);
	lv_obj_invalidate(d->arm);
	lv_obj_set_pos(d->head, d->tip.x - 6, d->tip.y - 9);
}

static void update_progress(struct deck *d)
{
	char left[16], right[16], text[64];
	unsigned total = has_track() ? duration() : 0;
	unsigned elapsed = d->seek != SEEK_NONE ? d->elapsed_target : has_track() ? mpd_elapsed_now() : 0;

	elapsed = total ? LV_MIN(elapsed, total) : 0;
	if (!has_track() && !app.mpd.cur.uri[0] && d->seek == SEEK_NONE)
		text[0] = 0;
	else if (d->seek == SEEK_NONE)
		snprintf(text, sizeof(text), "%s / %s", fmt_time(left, sizeof(left), elapsed),
			 total ? fmt_time(right, sizeof(right), total) : "--:--");
	else
		snprintf(text, sizeof(text), "%s %s", LV_SYMBOL_RIGHT, fmt_time(left, sizeof(left), elapsed));
	changed_text(d->time, text);
	set_arm(d, elapsed, total, app.mpd.state != PS_PLAY || d->changing || d->seek != SEEK_NONE);
}

static void stop_motion(struct deck *d)
{
	if (d->motion) {
		lv_timer_delete(d->motion);
		d->motion = NULL;
	}
	d->running = d->braking = false;
}

static void cancel_tap(struct deck *d)
{
	if (d->tap) {
		lv_timer_delete(d->tap);
		d->tap = NULL;
	}
}

static void refresh_motion(struct deck *d);

static void frame(lv_timer_t *timer)
{
	struct deck *d = lv_timer_get_user_data(timer);
	uint32_t step = LV_MIN(lv_tick_elaps(d->frame_tick), 150U);
	unsigned speed = d->running ? PLATTER_SPEED : 0;

	refresh_motion(d);
	if (!d->motion)
		return;
	if (d->braking)
		speed = PLATTER_SPEED * (BRAKE_MS - lv_tick_elaps(d->brake_tick)) / BRAKE_MS;
	else if (!d->running)
		speed = 0;
	d->frame_tick = lv_tick_get();
	if (speed && d->label) {
		d->label_angle = (d->label_angle + (int)(speed * step / 1000U)) % 3600;
		lv_image_set_rotation(d->label, d->label_angle);
	}
	update_progress(d);
}

static void refresh_motion(struct deck *d)
{
	int fps = LV_CLAMP(4, set_get_int("ui.anim_fps"), 12);

	if (!visible(d) || !animations_enabled() || d->seek != SEEK_NONE) {
		d->changing = false;
		if (d->label)
			lv_obj_set_hidden(d->label, false);
		stop_motion(d);
		return;
	}
	if (d->changing && lv_tick_elaps(d->change_tick) >= CHANGE_MS) {
		d->changing = false;
		d->label_angle = 0;
		if (d->label) {
			lv_image_set_rotation(d->label, 0);
			lv_obj_set_hidden(d->label, false);
		}
	}
	bool running = app.mpd.state == PS_PLAY && !d->changing;

	if (d->running && !running && app.mpd.state == PS_PAUSE && !d->changing) {
		d->braking = true;
		d->brake_tick = lv_tick_get();
	}
	d->running = running;
	if (running || app.mpd.state != PS_PAUSE || lv_tick_elaps(d->brake_tick) >= BRAKE_MS)
		d->braking = false;
	if (d->cover_dirty && !d->changing)
		set_label_art(d);
	if (!d->running && !d->braking && !d->changing) {
		stop_motion(d);
		return;
	}
	if (d->motion)
		lv_timer_set_period(d->motion, 1000 / fps);
	else {
		d->frame_tick = lv_tick_get();
		d->motion = lv_timer_create(frame, 1000 / fps, d);
	}
}

static bool seek_valid(struct deck *d)
{
	return visible(d) && has_track() && duration() && d->seek_song == app.mpd.song_id;
}

static void update(uint32_t evs, void *ctx)
{
	struct deck *d = ctx;
	bool ready = visible(d);

	if (evs & (EV_COVER | EV_SONG))
		d->cover_dirty = true;
	if (d->song_id != app.mpd.song_id) {
		d->changing = ready && d->song_id >= 0 && app.mpd.song_id >= 0 && animations_enabled();
		d->change_tick = lv_tick_get();
		d->song_id = app.mpd.song_id;
		d->seek = SEEK_NONE;
		d->tracking = false;
		d->cover_dirty = true;
		if (!d->changing) {
			d->label_angle = 0;
			if (d->label)
				lv_image_set_rotation(d->label, 0);
		}
		if (d->label)
			lv_obj_set_hidden(d->label, d->changing);
		cancel_tap(d);
	}
	if (!ready) {
		d->seek = SEEK_NONE;
		d->tracking = false;
		cancel_tap(d);
		refresh_motion(d);
		return;
	}
	if (d->seek != SEEK_NONE && !seek_valid(d))
		d->seek = SEEK_NONE;
	refresh_motion(d);
	if (d->cover_dirty && !d->changing)
		set_label_art(d);
	if (!evs || evs & (EV_SONG | EV_STATUS | EV_SETTINGS)) {
		const struct song *s = &app.mpd.cur;
		lv_label_long_mode_t marquee = ui_marquee_mode(s->uri[0] != 0);

		if (lv_label_get_long_mode(d->title) != marquee) {
			lv_label_set_long_mode(d->title, marquee);
			lv_label_set_long_mode(d->artist, marquee);
		}
		changed_text(d->title, s->uri[0] ? (s->title[0] ? s->title : s->uri)
						 : tr(app.mpd.connected ? "Nothing playing" : "Music service starting…"));
		changed_text(d->artist, s->uri[0] ? s->artist : "");
		changed_text(d->play, app.mpd.state == PS_PLAY ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
		vinyl_player_favorite_changed(d->scr);
	}
	update_progress(d);
}

static bool on_record_label(lv_point_t p)
{
	int x = p.x - CX, y = p.y - CY;

	return x * x + y * y <= LABEL_R * LABEL_R;
}

static bool on_record_disc(lv_point_t p)
{
	int x = p.x - CX, y = p.y - CY;

	return x * x + y * y <= 135 * 135;
}

static bool on_arm(struct deck *d, lv_point_t p)
{
	int ax = d->tip.x - PIVOT_X, ay = d->tip.y - PIVOT_Y;
	int x = p.x - PIVOT_X, y = p.y - PIVOT_Y;
	int dot = x * ax + y * ay, cross = y * ax - x * ay;

	return dot >= ARM_PX * 20 && dot <= ARM_PX * (ARM_PX + 22) && abs(cross) <= ARM_PX * 24;
}

static float angle_at(lv_point_t p, int x, int y)
{
	return atan2f(p.y - y, p.x - x);
}

static void start_seek(struct deck *d, enum seek_mode mode)
{
	d->seek = mode;
	d->seek_song = app.mpd.song_id;
	d->elapsed_target = LV_MIN(mpd_elapsed_now(), duration());
	d->seek_origin = d->elapsed_target;
	d->seek_angle = mode == SEEK_ARM ? angle_at(d->press, PIVOT_X, PIVOT_Y) : angle_at(d->press, CX, CY);
	d->seek_turn = 0;
	cancel_tap(d);
	refresh_motion(d);
	update_progress(d);
}

static void move_seek(struct deck *d, lv_point_t point)
{
	unsigned total = duration();
	bool arm = d->seek == SEEK_ARM;
	float angle = arm ? angle_at(point, PIVOT_X, PIVOT_Y) : angle_at(point, CX, CY);
	float delta = angle - d->seek_angle;
	int64_t cap = total > 1000 ? total - 1000 : 0;
	int64_t candidate;

	if (delta > (float)M_PI)
		delta -= 2 * (float)M_PI;
	if (delta < -(float)M_PI)
		delta += 2 * (float)M_PI;
	d->seek_angle = angle;
	d->seek_turn += delta;
	if (!arm && d->label) {
		d->label_angle = ((d->label_angle + (int)lroundf(delta * 1800.0f / (float)M_PI)) % 3600 + 3600) % 3600;
		lv_image_set_rotation(d->label, d->label_angle);
	}
	candidate = d->seek_origin + (int64_t)(d->seek_turn *
		(arm ? total / ((ARM_END - ARM_START) * (float)M_PI / 180) : 60000 / (2 * (float)M_PI)));
	d->elapsed_target = (unsigned)LV_CLAMP(0, candidate, cap);
	/* Rebase at either end so reversing direction responds immediately. */
	if (candidate < 0 || candidate > cap) {
		d->seek_origin = d->elapsed_target;
		d->seek_turn = 0;
	}
	update_progress(d);
}

static void favorite_click(lv_event_t *e)
{
	struct deck *d = lv_event_get_user_data(e);

	cancel_tap(d);
	if (app.mpd.cur.uri[0])
		favs_toggle(app.mpd.cur.uri);
	vinyl_player_favorite_changed(d->scr);
}

static void tap_expired(lv_timer_t *timer)
{
	struct deck *d = lv_timer_get_user_data(timer);

	d->tap = NULL;
	if (visible(d))
		mpdc_toggle();
}

static void touch(lv_event_t *e)
{
	struct deck *d = lv_event_get_user_data(e);
	lv_indev_t *input = lv_indev_active();
	lv_event_code_t code = lv_event_get_code(e);
	lv_point_t p;
	int dx, dy;

	if (!input || !visible(d))
		return;
	lv_indev_get_point(input, &p);
	dx = p.x - d->press.x;
	dy = p.y - d->press.y;
	switch (code) {
	case LV_EVENT_PRESSED:
		d->press = p;
		d->tracking = true;
		d->held = d->moved = false;
		if (has_track() && duration() && on_arm(d, p))
			start_seek(d, SEEK_ARM);
		break;
	case LV_EVENT_LONG_PRESSED:
		if (d->tracking && !d->moved && d->seek == SEEK_NONE && on_record_disc(d->press) &&
		    has_track() && duration()) {
			d->held = true;
			start_seek(d, SEEK_RECORD);
		}
		break;
	case LV_EVENT_PRESSING:
		if (!d->tracking)
			break;
		d->moved |= abs(dx) > 5 || abs(dy) > 5;
		if (d->moved && d->seek != SEEK_NONE && seek_valid(d))
			move_seek(d, p);
		break;
	case LV_EVENT_RELEASED:
	case LV_EVENT_PRESS_LOST:
		if (!d->tracking)
			break;
		d->tracking = false;
		if (d->seek != SEEK_NONE) {
			if (code == LV_EVENT_RELEASED && d->moved && seek_valid(d)) {
				move_seek(d, p);
				d->seek = SEEK_NONE;
				mpdc_seek_ms(d->elapsed_target);
			} else {
				d->seek = SEEK_NONE;
			}
			update(0, d);
		} else if (code == LV_EVENT_RELEASED && !d->held) {
			if (abs(dx) > 35 && abs(dx) > abs(dy)) {
				cancel_tap(d);
				if (dx < 0)
					mpdc_next();
				else
					mpdc_prev();
			} else if (dy < -35 && -dy > abs(dx)) {
				cancel_tap(d);
				coverview_open(lyrics_current() || lyrics_pending() ? 1 : 0);
			} else if (!d->moved && on_record_label(d->press)) {
				if (d->tap) {
					cancel_tap(d);
					if (app.mpd.cur.uri[0])
						favs_toggle(app.mpd.cur.uri);
					vinyl_player_favorite_changed(d->scr);
				} else {
					d->tap = lv_timer_create(tap_expired, 280, d);
					lv_timer_set_repeat_count(d->tap, 1);
				}
			}
		}
		break;
	default:
		break;
	}
}

static void lifecycle(lv_event_t *e)
{
	struct deck *d = lv_event_get_user_data(e);

	stop_motion(d);
	cancel_tap(d);
	d->seek = SEEK_NONE;
	d->changing = d->tracking = false;
	label_detach(d);
	if (lv_event_get_code(e) == LV_EVENT_DELETE)
		free(d);
}

static lv_obj_t *piece(lv_obj_t *parent, int x, int y, int w, int h, int radius, uint32_t color)
{
	lv_obj_t *o = lv_obj_create(parent);

	lv_obj_remove_style_all(o);
	lv_obj_set_pos(o, x, y);
	lv_obj_set_size(o, w, h);
	lv_obj_set_scrollable(o, false);
	lv_obj_set_clickable(o, false);
	lv_obj_set_style_radius(o, radius, 0);
	lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
	lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
	return o;
}

static lv_obj_t *arm_line(lv_obj_t *parent, lv_point_precise_t *points, int width, uint32_t color)
{
	lv_obj_t *line = lv_line_create(parent);

	lv_obj_remove_style_all(line);
	lv_obj_set_pos(line, ARM_X, ARM_Y);
	lv_obj_set_size(line, ARM_W, ARM_H);
	lv_obj_set_clickable(line, false);
	lv_obj_set_style_line_color(line, lv_color_hex(color), 0);
	lv_obj_set_style_line_width(line, width, 0);
	lv_obj_set_style_line_rounded(line, true, 0);
	lv_line_set_points(line, points, 2);
	return line;
}

static lv_obj_t *text_line(lv_obj_t *scr, const lv_font_t *font, int width, int y, lv_color_t color)
{
	lv_obj_t *label = ui_label(scr, font, "");

	lv_obj_set_size(label, width, lv_font_get_line_height(font));
	lv_obj_align(label, LV_ALIGN_TOP_MID, 0, y);
	lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(label, color, 0);
	return label;
}

static void control(lv_event_t *e)
{
	struct deck *d = lv_obj_get_user_data(lv_obj_get_parent(lv_event_get_target_obj(e)));
	int command = (int)(intptr_t)lv_event_get_user_data(e);

	cancel_tap(d);
	switch (command) {
	case 0: mpdc_prev(); break;
	case 1: mpdc_toggle(); break;
	case 2: mpdc_next(); break;
	case 3: nav_push(&scr_queue, NULL); break;
	case 4: vinyl_player_menu(e); break;
	}
}

static lv_obj_t *button(lv_obj_t *parent, int x, int y, int size, const char *glyph, bool primary,
			lv_event_cb_t cb, void *ctx)
{
	lv_obj_t *b = ui_round_button(parent, glyph, size, cb, ctx);
	lv_obj_t *label = lv_obj_get_child(b, 0);

	lv_obj_set_pos(b, x - size / 2, y - size / 2);
	lv_obj_set_style_border_width(b, 1, 0);
	lv_obj_set_style_border_color(b, ui_color_border(), 0);
	lv_obj_set_style_bg_color(b, primary ? ui_color_accent() : ui_color_surface(), 0);
	lv_obj_set_style_bg_color(b, primary ? ui_color_accent() : ui_color_raised(), LV_STATE_PRESSED);
	lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);
	lv_obj_set_style_text_color(label, primary ? ui_color_on_accent() : ui_color_text(), 0);
	return b;
}

lv_obj_t *vinyl_np_create(void)
{
	struct deck *d = calloc(1, sizeof(*d));

	if (!d)
		return NULL;
	d->song_id = -1;
	d->arm_angle = -1;
	d->cover_dirty = true;
	d->scr = ui_screen("", NULL);
	lv_obj_set_user_data(d->scr, d);
	lv_obj_set_clickable(d->scr, true);
	lv_obj_set_press_lock(d->scr, true);
	vinyl_record_create(d->scr);
	d->label_slot = piece(d->scr, CX - LABEL_R, CY - LABEL_R, LABEL_PX, LABEL_PX, LV_RADIUS_CIRCLE, 0x6E4E35);
	piece(d->scr, CX - 7, CY - 7, 14, 14, LV_RADIUS_CIRCLE, 0x211A15);
	piece(d->scr, CX - 4, CY - 4, 8, 8, LV_RADIUS_CIRCLE, 0xD5C0A5);

	d->arm_shadow = arm_line(d->scr, d->shadow_points, 9, 0x090807);
	d->arm = arm_line(d->scr, d->arm_points, 6, 0xC2AE94);
	piece(d->scr, PIVOT_X - 15, PIVOT_Y - 15, 30, 30, LV_RADIUS_CIRCLE, 0x5E4B3B);
	piece(d->scr, PIVOT_X - 10, PIVOT_Y - 10, 20, 20, LV_RADIUS_CIRCLE, 0xAE947A);
	piece(d->scr, PIVOT_X - 5, PIVOT_Y - 5, 10, 10, LV_RADIUS_CIRCLE, 0x6B5643);
	d->head = piece(d->scr, 0, 0, 12, 18, 4, 0x9D734A);

	d->title = text_line(d->scr, app.font.title, 192, 40, ui_color_text());
	d->artist = text_line(d->scr, app.font.s, 144, 69, ui_color_muted());
	d->time = text_line(d->scr, app.font.s, 140, 92, ui_color_accent());
	button(d->scr, 82, 174, 48, LV_SYMBOL_LIST, false, control, (void *)(intptr_t)3);
	button(d->scr, 82, 229, 48, LV_SYMBOL_BARS, false, control, (void *)(intptr_t)4);
	d->favorite = button(d->scr, 272, 252, 48, "", false, favorite_click, d);
	d->fav_on = heart_icon(d->favorite, true);
	d->fav_off = heart_icon(d->favorite, false);
	lv_obj_set_hidden(d->fav_on, true);
	button(d->scr, 121, 302, 48, LV_SYMBOL_PREV, false, control, (void *)(intptr_t)0);
	d->play = lv_obj_get_child(button(d->scr, 180, 308, 54, LV_SYMBOL_PLAY, true, control, (void *)(intptr_t)1), 0);
	button(d->scr, 239, 302, 48, LV_SYMBOL_NEXT, false, control, (void *)(intptr_t)2);

	lv_obj_add_event_cb(d->scr, touch, LV_EVENT_PRESSED, d);
	lv_obj_add_event_cb(d->scr, touch, LV_EVENT_LONG_PRESSED, d);
	lv_obj_add_event_cb(d->scr, touch, LV_EVENT_PRESSING, d);
	lv_obj_add_event_cb(d->scr, touch, LV_EVENT_RELEASED, d);
	lv_obj_add_event_cb(d->scr, touch, LV_EVENT_PRESS_LOST, d);
	lv_obj_add_event_cb(d->scr, lifecycle, LV_EVENT_SCREEN_UNLOADED, d);
	lv_obj_add_event_cb(d->scr, lifecycle, LV_EVENT_DELETE, d);
	app_listen(d->scr, EV_STATUS | EV_SONG | EV_COVER | EV_SECOND | EV_SETTINGS | EV_SYS, update, d);
	return d->scr;
}

void vinyl_np_shown(lv_obj_t *scr)
{
	struct deck *d = lv_obj_get_user_data(scr);

	d->song_id = app.mpd.song_id;
	label_attach(d);
	update(0, d);
}
