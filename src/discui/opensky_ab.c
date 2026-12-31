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

void opensky_ab_refresh(lv_obj_t *label)
{
	static const char *const titles[] = { "A–B", "A set", "A–B on" };

	opensky_ab_track(&loop, active_track(), app.mpd.song_id);
	const char *text = tr(titles[loop.mode]);
	if (strcmp(lv_label_get_text(label), text))
		lv_label_set_text(label, text);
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
			ui_toast(tr("Could not start A–B loop"));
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
		ui_toast(tr(opensky_bookmark_write(path, app.mpd.cur.uri, elapsed) ?
		            "Bookmark saved" : "Could not save bookmark"));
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

static lv_obj_t *pill(lv_obj_t *screen, int x, int width, const char *text)
{
	lv_obj_t *button = lv_button_create(screen);
	lv_obj_t *label = ui_label(button, app.font.s, text);

	lv_obj_set_size(button, width, 24);
	lv_obj_align(button, LV_ALIGN_TOP_MID, x, 27);
	discui_opensky_style_pill(button, false);
	lv_obj_set_style_pad_all(button, 0, 0);
	lv_obj_center(label);
	return button;
}

void opensky_ab_controls(lv_obj_t *screen, lv_obj_t **label)
{
	lv_obj_t *ab = pill(screen, -42, 70, tr("A–B"));
	lv_obj_t *mark = pill(screen, 39, 78, tr("Bookmark"));

	*label = lv_obj_get_child(ab, 0);
	lv_obj_add_event_cb(ab, toggle_loop, LV_EVENT_CLICKED, *label);
	lv_obj_add_event_cb(mark, bookmark_menu, LV_EVENT_CLICKED, NULL);
}
#endif
