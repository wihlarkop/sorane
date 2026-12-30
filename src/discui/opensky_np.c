#include "ui.h"
#include "lang.h"
#include "mpdc.h"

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
	lv_obj_t *scr, *cover, *image, *note, *frame, *disc, *title, *artist, *play;
	lv_obj_t *seek, *heart;
	lv_timer_t *anim, *tap_timer, *heart_timer;
	int mode, angle;
	int press_x, press_y;
	bool scrubbing, moved, held;
	float last_angle, turn;
	unsigned start, target;
};

static void tap_play(lv_timer_t *timer)
{
	struct sky_np *n = lv_timer_get_user_data(timer);
	n->tap_timer = NULL;
	mpdc_toggle();
}

static void heart_hide(lv_timer_t *timer)
{
	struct sky_np *n = lv_timer_get_user_data(timer);
	n->heart_timer = NULL;
	lv_obj_set_hidden(n->heart, true);
}

static void animate_cover(lv_timer_t *timer)
{
	struct sky_np *n = lv_timer_get_user_data(timer);
	int fps = set_get_int("ui.anim_fps");
	char key[48];

	snprintf(key, sizeof(key), "power.%s.anim", app.sys.profile[0] ? app.sys.profile : "balanced");
	if (n->scrubbing || app.mpd.state != PS_PLAY || !app.sys.screen_on || lv_screen_active() != n->scr || ui_modal_active() || !set_get_bool(key))
		return;
	n->angle = (n->angle + (n->mode == 3 ? 2000 : 300) / (fps > 0 ? fps : 10)) % 3600;
	lv_image_set_rotation(n->image, n->angle);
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
	char buf[16];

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
				favs_toggle(app.mpd.cur.uri);
				lv_obj_set_hidden(n->heart, false);
				if (n->heart_timer) lv_timer_delete(n->heart_timer);
				n->heart_timer = lv_timer_create(heart_hide, 1000, n);
				lv_timer_set_repeat_count(n->heart_timer, 1);
			}
		} else {
			n->tap_timer = lv_timer_create(tap_play, 300, n);
			lv_timer_set_repeat_count(n->tap_timer, 1);
		}
		return;
	}
	if (code == LV_EVENT_RELEASED && !n->held) {
		int dx = p.x - n->press_x, dy = p.y - n->press_y;
		if (abs(dx) > 35 && abs(dx) > abs(dy)) {
			n->moved = true;
			if (dx < 0) mpdc_next(); else mpdc_prev();
		} else if (dy < -35 && -dy > abs(dx)) {
			n->moved = true;
			if (lyrics_current() || lyrics_pending()) coverview_open(1); else opensky_np_info();
		}
	}
	if (!total)
		return;
	lv_obj_get_coords(n->cover, &area);
	angle = atan2f(p.y - (area.y1 + area.y2) / 2.0f, p.x - (area.x1 + area.x2) / 2.0f);
	if (code == LV_EVENT_LONG_PRESSED && app.mpd.state != PS_STOP && app.mpd.state != PS_UNKNOWN) {
		n->held = true;
		n->scrubbing = true;
		n->last_angle = angle;
		n->turn = 0;
		n->start = n->target = mpd_elapsed_now();
		lv_label_set_text(n->seek, fmt_time(buf, sizeof(buf), n->target));
		lv_obj_set_hidden(n->seek, false);
	} else if (code == LV_EVENT_PRESSING && n->scrubbing) {
		float delta = angle - n->last_angle;
		int64_t target;
		if (delta > (float)M_PI) delta -= 2 * (float)M_PI;
		if (delta < -(float)M_PI) delta += 2 * (float)M_PI;
		n->last_angle = angle;
		n->turn += delta;
		target = (int64_t)n->start + (int64_t)(n->turn * 60000 / (2 * (float)M_PI));
		if (target < 0) target = 0;
		if (target > (int64_t)total - 1000) target = total > 1000 ? total - 1000 : 0;
		n->target = (unsigned)target;
		lv_label_set_text(n->seek, fmt_time(buf, sizeof(buf), n->target));
		opensky_sky_player_progress(n->sky, n->target, total);
	} else if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && n->scrubbing) {
		if (code == LV_EVENT_RELEASED) mpdc_seek_ms(n->target);
		n->scrubbing = false;
		lv_obj_set_hidden(n->seek, true);
	}
}

static void control(lv_event_t *e)
{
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

static lv_obj_t *side_button(lv_obj_t *parent, bool queue, lv_event_cb_t cb)
{
	lv_obj_t *b = ui_round_button(parent, "", 40, cb, NULL);

	lv_obj_set_style_pad_all(b, 0, 0);
	lv_obj_set_ext_click_area(b, 2);
	if (queue) {
		static const int widths[] = { 1, 2, 3, 4, 3, 2, 1 };
		for (int i = 0; i < 3; i++)
			icon_piece(b, 4, -7 + i * 7, 14, 2, 1);
		for (int i = 0; i < 7; i++)
			icon_piece(b, -10 + widths[i] / 2, -10 + i, widths[i], 1, 0);
	} else {
		for (int y = -1; y <= 1; y += 2)
			for (int x = -1; x <= 1; x += 2)
				icon_piece(b, x * 6, y * 6, 8, 8, 2);
	}
	return b;
}

static void update(uint32_t evs, void *ctx)
{
	struct sky_np *n = ctx;
	const lv_image_dsc_t *cover = cover_current();

	(void)evs;
	opensky_sky_player_progress(n->sky, n->scrubbing ? n->target : mpd_elapsed_now(),
		app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms);
	n->mode = set_get_enum("ui.cover_mode");
	int size = n->mode == 3 ? 80 : 176;
	lv_obj_set_size(n->cover, size, size);
	lv_obj_align(n->cover, LV_ALIGN_TOP_MID, 0, 48 + (176 - size) / 2);
	lv_obj_set_size(n->frame, size, size);
	lv_obj_center(n->frame);
	lv_obj_set_hidden(n->cover, n->mode == 0);
	lv_obj_set_hidden(n->disc, n->mode != 3);
	if (n->mode == 2 || n->mode == 3) {
		if (!n->anim) {
			int fps = set_get_int("ui.anim_fps");
			n->anim = lv_timer_create(animate_cover, 1000 / (fps > 0 ? fps : 10), n);
		}
	} else if (n->anim) {
		lv_timer_delete(n->anim);
		n->anim = NULL;
		n->angle = 0;
		lv_image_set_rotation(n->image, 0);
	}
	if (cover) {
		lv_image_set_src(n->image, cover);
		lv_image_set_pivot(n->image, cover->header.w / 2, cover->header.h / 2);
		lv_image_set_scale(n->image, 256 * (size - 4) / (cover->header.w ? cover->header.w : 360));
		lv_obj_center(n->image);
	}
	lv_obj_set_hidden(n->image, !cover);
	lv_obj_set_hidden(n->note, !!cover);
	const char *title = app.mpd.cur.uri[0] ? (app.mpd.cur.title[0] ? app.mpd.cur.title : app.mpd.cur.uri) : tr("Nothing playing");
	if (strcmp(lv_label_get_text(n->title), title)) lv_label_set_text(n->title, title);
	if (strcmp(lv_label_get_text(n->artist), app.mpd.cur.artist)) lv_label_set_text(n->artist, app.mpd.cur.artist);
	lv_label_set_text(n->play, app.mpd.state == PS_PLAY ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
}

static void deleted(lv_event_t *e)
{
	struct sky_np *n = lv_event_get_user_data(e);
	if (n->anim)
		lv_timer_delete(n->anim);
	if (n->tap_timer)
		lv_timer_delete(n->tap_timer);
	if (n->heart_timer)
		lv_timer_delete(n->heart_timer);
	free(n);
}

lv_obj_t *opensky_np_create(void)
{
	struct sky_np *n = calloc(1, sizeof(*n));
	lv_obj_t *b;

	n->scr = ui_screen("", NULL);
	n->sky = opensky_sky_player_create(n->scr);
	n->disc = lv_image_create(n->scr);
	lv_image_set_src(n->disc, vinyl_disc());
	lv_image_set_scale(n->disc, 256 * 176 / vinyl_disc()->header.w);
	lv_obj_align(n->disc, LV_ALIGN_TOP_MID, 0, 48);
	lv_obj_set_clickable(n->disc, false);
	n->cover = lv_obj_create(n->scr);
	lv_obj_remove_style_all(n->cover);
	lv_obj_set_size(n->cover, 176, 176);
	lv_obj_align(n->cover, LV_ALIGN_TOP_MID, 0, 48);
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
	lv_obj_set_size(n->frame, 176, 176);
	lv_obj_center(n->frame);
	lv_obj_set_style_radius(n->frame, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_border_color(n->frame, ui_color_sky_frame(), 0);
	lv_obj_set_style_border_width(n->frame, 2, 0);
	lv_obj_set_clickable(n->frame, false);
	n->title = ui_label(n->scr, app.font.l, "");
	lv_obj_set_size(n->title, 230, lv_font_get_line_height(app.font.l));
	lv_obj_set_style_text_align(n->title, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(n->title, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
	lv_obj_align(n->title, LV_ALIGN_TOP_MID, 0, 231);
	n->artist = ui_label(n->scr, app.font.s, "");
	lv_obj_set_size(n->artist, 220, lv_font_get_line_height(app.font.s));
	lv_obj_set_style_text_align(n->artist, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(n->artist, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
	lv_obj_align(n->artist, LV_ALIGN_TOP_MID, 0, 261);
	b = side_button(n->scr, true, opensky_np_queue);
	lv_obj_align(b, LV_ALIGN_CENTER, -125, -30);
	b = side_button(n->scr, false, opensky_np_menu);
	lv_obj_align(b, LV_ALIGN_CENTER, 125, -30);
	b = ui_round_button(n->scr, LV_SYMBOL_PREV, 44, control, (void *)0);
	lv_obj_align(b, LV_ALIGN_TOP_MID, -55, 286);
	b = ui_round_button(n->scr, LV_SYMBOL_PLAY, 48, control, (void *)1);
	lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 284);
	n->play = lv_obj_get_child(b, 0);
	b = ui_round_button(n->scr, LV_SYMBOL_NEXT, 44, control, (void *)2);
	lv_obj_align(b, LV_ALIGN_TOP_MID, 55, 286);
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
	n->seek = ui_label(n->scr, app.font.big, "");
	lv_obj_set_style_bg_color(n->seek, ui_color_bg(), 0);
	lv_obj_set_style_bg_opa(n->seek, LV_OPA_80, 0);
	lv_obj_center(n->seek);
	lv_obj_set_hidden(n->seek, true);
	app_listen(n->scr, EV_STATUS | EV_SONG | EV_COVER | EV_SECOND | EV_SETTINGS | EV_SYS | EV_VOLUME, update, n);
	lv_obj_add_event_cb(n->scr, deleted, LV_EVENT_DELETE, n);
	update(0, n);
	return n->scr;
}
