/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "opensky_ab.h"

#include <disc/fs.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MIN_LOOP_MS 1000
#define LOOP_POLL_MS 100

void opensky_ab_track(struct opensky_ab *loop, bool active, int song_id)
{
	if (!active || (loop->mode != AB_OFF && loop->song_id != song_id))
		*loop = (struct opensky_ab){0};
}

bool opensky_ab_cycle(struct opensky_ab *loop, int song_id, unsigned elapsed, unsigned total)
{
	opensky_ab_track(loop, song_id >= 0, song_id);
	if (loop->mode == AB_LOOPING) {
		*loop = (struct opensky_ab){0};
		return true;
	}
	if (song_id < 0 || elapsed >= total || total - elapsed < LOOP_POLL_MS * 2)
		return false;
	if (loop->mode == AB_OFF) {
		if (total - elapsed < MIN_LOOP_MS + LOOP_POLL_MS * 2)
			return false;
		*loop = (struct opensky_ab){ .mode = AB_A_SET, .song_id = song_id, .a_ms = elapsed };
		return true;
	}
	if (elapsed < loop->a_ms || elapsed - loop->a_ms < MIN_LOOP_MS)
		return false;
	loop->mode = AB_LOOPING;
	loop->b_ms = elapsed;
	return true;
}

bool opensky_ab_target(const struct opensky_ab *loop, unsigned elapsed, unsigned *target)
{
	if (loop->mode != AB_LOOPING || elapsed < loop->b_ms)
		return false;
	*target = loop->a_ms;
	return true;
}

bool opensky_bookmark_read(const char *path, struct opensky_bookmark *mark)
{
	struct opensky_bookmark loaded = {0};
	FILE *f = fopen(path, "rb");
	char stamp[24], *end;
	size_t len;
	uintmax_t position;
	bool ok = false;

	if (!f)
		return false;
	if (!fgets(stamp, sizeof(stamp), f) || stamp[0] < '0' || stamp[0] > '9')
		goto done;
	errno = 0;
	position = strtoumax(stamp, &end, 10);
	if (errno || position > UINT_MAX || *end != '\n')
		goto done;
	len = fread(loaded.uri, 1, sizeof(loaded.uri), f);
	if (ferror(f) || !len || len >= sizeof(loaded.uri) || memchr(loaded.uri, 0, len))
		goto done;
	loaded.uri[len] = 0;
	loaded.position_ms = (unsigned)position;
	*mark = loaded;
	ok = true;
done:
	fclose(f);
	return ok;
}

bool opensky_bookmark_write(const char *path, const char *uri, unsigned position_ms)
{
	char text[sizeof(((struct opensky_bookmark *)0)->uri) + 24];
	size_t len = uri ? strnlen(uri, sizeof(((struct opensky_bookmark *)0)->uri)) : 0;

	if (!len || len >= sizeof(((struct opensky_bookmark *)0)->uri))
		return false;
	snprintf(text, sizeof(text), "%u\n%s", position_ms, uri);
	return disc_write_atomic(path, text);
}

#ifndef OPENSKY_V12_HOST_TEST
#include "lang.h"
#include "mpdc.h"
#include "ui.h"
#include <disc/paths.h>

static struct opensky_ab loop;
static lv_timer_t *timer;
static bool scrubbing;

static unsigned duration(void)
{
	return app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;
}

static bool active_track(void)
{
	return ui_theme_is_opensky() && app.mpd.connected && app.mpd.song_id >= 0 &&
	       app.mpd.cur.uri[0] && (app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE);
}

static void poll_loop(lv_timer_t *t)
{
	unsigned target;

	opensky_ab_track(&loop, active_track(), app.mpd.song_id);
	if (loop.mode == AB_OFF) {
		timer = NULL;
		lv_timer_delete(t);
		return;
	}
	if (!scrubbing && app.mpd.state == PS_PLAY && opensky_ab_target(&loop, mpd_elapsed_now(), &target)) {
		/* Disarm on an unsuccessful seek so an unknown outcome cannot cause repeated requests. */
		if (!mpdc_seek_ms(target))
			loop = (struct opensky_ab){0};
	}
}

void opensky_ab_scrubbing(bool active)
{
	scrubbing = active;
}

static bool bookmark_cached;
static bool bookmark_matches;
static lv_obj_t *bookmark_button;
static char bookmark_uri[sizeof(((struct opensky_bookmark *)0)->uri)];

static lv_obj_t *shape(lv_obj_t *parent, int x, int y, int w, int h, int radius, lv_color_t color)
{
	lv_obj_t *o = lv_obj_create(parent);
	lv_obj_remove_style_all(o);
	lv_obj_set_size(o, w, h);
	lv_obj_align(o, LV_ALIGN_CENTER, x, y);
	lv_obj_set_style_radius(o, radius, 0);
	lv_obj_set_style_bg_color(o, color, 0);
	lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
	lv_obj_set_clickable(o, false);
	return o;
}

void opensky_ab_refresh(lv_obj_t *button)
{
	lv_obj_t *state = lv_obj_get_child(button, 0);
	opensky_ab_track(&loop, active_track(), app.mpd.song_id);
	bool active = loop.mode != AB_OFF;
	lv_color_t ink = active ? ui_color_sky_ink() : lv_color_white();
	lv_obj_set_style_bg_color(button, active ? lv_color_white() : ui_color_sky_frame(), 0);
	lv_obj_set_style_bg_opa(button, active ? LV_OPA_COVER : LV_OPA_70, 0);
	lv_label_set_text(state, loop.mode == AB_A_SET ? "A-" : "A-B");
	lv_obj_set_style_text_color(state, ink, 0);
	if (!active_track() || strcmp(bookmark_uri, app.mpd.cur.uri)) {
		bookmark_matches = false; bookmark_uri[0] = 0;
		if (active_track()) {
			struct opensky_bookmark mark;
			snprintf(bookmark_uri, sizeof(bookmark_uri), "%s", app.mpd.cur.uri);
			bookmark_matches = opensky_bookmark_read(disc_data_path("track.bookmark"), &mark) && !strcmp(mark.uri, bookmark_uri);
		}
	}
	if (bookmark_button) {
		bool saved = bookmark_matches;
		lv_obj_set_style_bg_color(bookmark_button, saved ? lv_color_white() : ui_color_sky_frame(), 0);
		lv_obj_set_style_bg_opa(bookmark_button, saved ? LV_OPA_COVER : LV_OPA_70, 0);
		lv_obj_t *glyph = lv_obj_get_child(bookmark_button, 0);
		lv_color_t mark_ink = saved ? ui_color_sky_ink() : lv_color_white();
		lv_obj_set_style_bg_color(glyph, mark_ink, 0);
		lv_obj_set_style_bg_color(lv_obj_get_child(glyph, 0), mark_ink, 0);
	}
}

static void toggle_loop(lv_event_t *e)
{
	lv_obj_t *label = lv_event_get_user_data(e);

	if (!active_track() || scrubbing)
		return;
	if (!opensky_ab_cycle(&loop, app.mpd.song_id, mpd_elapsed_now(), duration())) {
		ui_toast(tr(loop.mode == AB_A_SET ? "Set B at least 1 second after A and before the end" :
		                                  "Choose a point earlier in the track"));
		return;
	}
	if (loop.mode != AB_OFF && !timer) {
		timer = lv_timer_create(poll_loop, LOOP_POLL_MS, NULL);
		if (!timer) {
			loop = (struct opensky_ab){0};
			ui_toast(tr("Could not start Aâ€“B loop"));
		}
	}
	opensky_ab_refresh(label);
}

static void bookmark_picked(int picked, void *ctx)
{
	(void)ctx;
	struct opensky_bookmark mark;
	const char *path;
	unsigned total = duration(), elapsed = mpd_elapsed_now();

	if (!active_track())
		return;
	path = disc_data_path("track.bookmark");
	if (picked == 0) {
		if (total && elapsed >= total) elapsed = total - 1;
		bool saved = opensky_bookmark_write(path, app.mpd.cur.uri, elapsed);
		if (saved) { snprintf(bookmark_uri, sizeof(bookmark_uri), "%s", app.mpd.cur.uri); bookmark_matches = true; }
		ui_toast(tr(saved ? "Bookmark saved" : "Could not save bookmark"));
	} else if (picked == 1) {
		if (!opensky_bookmark_read(path, &mark)) {
			ui_toast(tr("No track bookmark saved"));
		} else if (strcmp(mark.uri, app.mpd.cur.uri)) {
			ui_toast(tr("Play the bookmarked track first"));
		} else if (total && mark.position_ms >= total) {
			ui_toast(tr("Bookmark is past the end of the track"));
		} else {
			loop = (struct opensky_ab){0};
			mpdc_seek_ms(mark.position_ms);
		}
	}
}

static void bookmark_menu(lv_event_t *e)
{
	(void)e;
	const char *items[] = { tr("Save current position"), tr("Jump to saved position") };

	if (active_track())
		ui_menu(tr("Track bookmark"), items, 2, bookmark_picked, NULL);
}

static lv_obj_t *pill(lv_obj_t *screen, int x, bool bookmark)
{
	lv_obj_t *button = lv_button_create(screen);
	lv_obj_set_size(button, 34, 34);
	lv_obj_align(button, LV_ALIGN_TOP_MID, x, 40);
	discui_opensky_style_pill(button, false);
	lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_pad_all(button, 0, 0);
	lv_obj_set_ext_click_area(button, 10);
	if (bookmark) {
		lv_obj_t *glyph = lv_obj_create(button);
		lv_obj_remove_style_all(glyph);
		lv_obj_set_size(glyph, 14, 20);
		lv_obj_center(glyph);
		lv_obj_set_style_bg_color(glyph, lv_color_white(), 0);
		lv_obj_set_style_bg_opa(glyph, LV_OPA_COVER, 0);
		lv_obj_set_style_radius(glyph, 3, 0);
		lv_obj_set_clickable(glyph, false);
	} else {
		lv_obj_t *label = ui_label(button, app.font.s, "A-B");
		lv_obj_center(label);
	}
	return button;
}

void opensky_ab_controls(lv_obj_t *screen, lv_obj_t **label)
{
	lv_obj_t *ab = pill(screen, -82, false);
	lv_obj_t *mark = pill(screen, 82, true);
	bookmark_button = mark;
	*label = ab;
	lv_obj_add_event_cb(ab, toggle_loop, LV_EVENT_CLICKED, ab);
	lv_obj_add_event_cb(mark, bookmark_menu, LV_EVENT_CLICKED, NULL);
}

#endif
