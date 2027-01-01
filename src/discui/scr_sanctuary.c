#include "ambient_synth.h"
#include "dtsguard.h"
#include "lang.h"
#include "mpdc.h"
#include "scr_sanctuary.h"
#include "ui.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FADE_MS 30000
#define TICK_MS 500

static const struct {
	const char *name;
	unsigned levels[AMBIENT_LAYERS];
} presets[] = {
	{ "Rainfall", { 72, 18, 12, 0, 0, 0 } },
	{ "Shore", { 0, 12, 24, 76, 0, 0 } },
	{ "Hearth", { 0, 0, 14, 0, 76, 19 } },
};
static const char *const layers[] = { "Rain", "Pink Noise", "Brown Noise", "Ocean Waves", "Campfire", "Vinyl Crackle" };
static const char *const times[] = { "15 min", "30 min", "45 min", "60 min" };
static const int minutes[] = { 15, 30, 45, 60 };

static struct {
	lv_obj_t *scr, *play, *status;
	lv_obj_t *slider[AMBIENT_LAYERS], *value[AMBIENT_LAYERS];
	lv_obj_t *preset[3], *time[4];
	unsigned levels[AMBIENT_LAYERS];
	int selected_preset, selected_time, seconds;
	char percentages[AMBIENT_LAYERS][6], countdown[32];
} view;

static struct {
	lv_timer_t *timer;
	int id, gain;
	int64_t end;
	bool active, queued, options, hold;
	bool repeat, random;
	enum mpd_single_state single;
	enum mpd_consume_state consume;
	unsigned crossfade;
} session;

static const char *const pending = "Sanctuary stop could not be confirmed";

static void update_controls(void)
{
	bool busy = session.active || session.queued || session.options;

	if (!view.scr)
		return;
	for (unsigned i = 0; i < AMBIENT_LAYERS; i++)
		lv_obj_set_state(view.slider[i], LV_STATE_DISABLED, busy);
	for (unsigned i = 0; i < sizeof(presets) / sizeof(*presets); i++) {
		lv_obj_set_state(view.preset[i], LV_STATE_DISABLED, busy);
		lv_obj_set_state(view.preset[i], LV_STATE_CHECKED, (int)i == view.selected_preset);
	}
	for (unsigned i = 0; i < sizeof(times) / sizeof(*times); i++) {
		lv_obj_set_state(view.time[i], LV_STATE_DISABLED, busy);
		lv_obj_set_state(view.time[i], LV_STATE_CHECKED, (int)i == view.selected_time);
	}
	lv_label_set_text_static(lv_obj_get_child(view.play, 0), tr(busy ? "Stop" : "Play"));
}

static bool find_ambient(struct mpd_connection *c, int *id)
{
	if (!mpd_send_command(c, "playlistfind", "(file == '" AMBIENT_PATH "')", "window", "0:1", NULL))
		return false;
	struct mpd_song *song = mpd_recv_song(c);

	*id = song ? (int)mpd_song_get_id(song) : -1;
	if (song)
		mpd_song_free(song);
	return mpd_response_finish(c);
}

static bool cleanup(void)
{
	struct mpd_connection *c = mpdc();
	struct mpd_status *s;
	int id = -1;

	if (!c || (session.queued && !find_ambient(c, &id)) || !(s = mpd_run_status(c))) {
		mpdc_check("sanctuary status");
		return false;
	}
	if (session.queued) {
		/* Reconcile by URI even if addid lost its reply or MPD reused IDs. */
		if (id >= 0 && ((id == mpd_status_get_song_id(s) && mpd_status_get_state(s) != MPD_STATE_STOP &&
				!mpd_run_stop(c)) || !mpd_run_delete_id(c, (unsigned)id)))
			goto error;
		session.queued = false;
	}
	if (session.options &&
	    ((mpd_status_get_repeat(s) && !session.repeat && !mpd_run_repeat(c, false)) ||
	     (!mpd_status_get_random(s) && session.random && !mpd_run_random(c, true)) ||
	     (mpd_status_get_single_state(s) == MPD_SINGLE_ON && session.single != MPD_SINGLE_ON &&
	      !mpd_run_single_state(c, session.single)) ||
	     (mpd_status_get_consume_state(s) == MPD_CONSUME_OFF && session.consume != MPD_CONSUME_OFF &&
	      !mpd_run_consume_state(c, session.consume)) ||
	     (!mpd_status_get_crossfade(s) && session.crossfade && !mpd_run_crossfade(c, session.crossfade))))
		goto error;
	session.options = false;
	mpd_status_free(s);
	return true;

error:
	mpd_status_free(s);
	mpdc_check("sanctuary cleanup");
	return false;
}

static bool stop(void)
{
	session.active = false;
	bool done = (!session.queued && !session.options) || cleanup();

	if (session.gain != 100) {
		if (app.sys.connected)
			sysc_send("volfade 100");
		session.gain = 100;
	}
	if (session.hold) {
		if (app.sys.connected)
			sysc_send("screen release");
		session.hold = false;
	}
	ambient_remove();
	if (view.scr) {
		lv_label_set_text_static(view.status, done ? "" : tr("Stop unconfirmed"));
		update_controls();
	}
	if (done)
		lv_timer_pause(session.timer);
	return done;
}

void sanctuary_pause(void)
{
	if (session.active)
		stop();
}

static void sanctuary_exit(void)
{
	if (session.active || session.queued || session.options)
		stop();
}

static void tick(lv_timer_t *timer)
{
	(void)timer;
	if (!session.active) {
		stop();
		return;
	}
	if (!app.sys.connected || !app.sys.screen_on || app.sys.locked) {
		stop();
		return;
	}
	struct mpd_connection *c = mpdc();
	struct mpd_status *s = c ? mpd_run_status(c) : NULL;
	if (!s) {
		mpdc_check("sanctuary status");
		if (stop())
			ui_toast("Sanctuary playback was interrupted");
		return;
	}
	bool playing = mpd_status_get_song_id(s) == session.id && mpd_status_get_state(s) == MPD_STATE_PLAY &&
		mpd_status_get_repeat(s) && mpd_status_get_single_state(s) == MPD_SINGLE_ON &&
		!mpd_status_get_random(s) && mpd_status_get_consume_state(s) == MPD_CONSUME_OFF &&
		!mpd_status_get_crossfade(s) && !mpd_status_get_error(s);
	mpd_status_free(s);
	int64_t remaining = session.end - mono_ms();
	if (!playing || remaining <= 0) {
		if (stop() && !playing)
			ui_toast("Sanctuary playback was interrupted");
		return;
	}
	if (remaining <= FADE_MS) {
		/* Quadratic taper at the existing output's volume resolution. */
		int gain = (int)(100 * remaining * remaining / (FADE_MS * (int64_t)FADE_MS));
		if (gain != session.gain && sysc_send("volfade %d", gain))
			session.gain = gain;
	}
	int seconds = (int)((remaining + 999) / 1000);
	if (seconds != view.seconds) {
		view.seconds = seconds;
		snprintf(view.countdown, sizeof(view.countdown), "%d:%02d", seconds / 60, seconds % 60);
		lv_label_set_text_static(view.status, view.countdown);
	}
}

static const char *start(void)
{
	unsigned total = 0;

	for (unsigned i = 0; i < AMBIENT_LAYERS; i++)
		total += view.levels[i];
	if (!total)
		return "Raise at least one sound level";
	if (!app.sys.connected)
		return "System service not running";

	struct mpd_connection *c = mpdc();
	struct mpd_status *s = c ? mpd_run_status(c) : NULL;

	if (!s) {
		mpdc_check("sanctuary status");
		return "Sanctuary could not read MPD status";
	}
	session.repeat = mpd_status_get_repeat(s);
	session.random = mpd_status_get_random(s);
	session.single = mpd_status_get_single_state(s);
	session.consume = mpd_status_get_consume_state(s);
	session.crossfade = mpd_status_get_crossfade(s);
	mpd_status_free(s);
	if (session.single == MPD_SINGLE_UNKNOWN || session.consume == MPD_CONSUME_UNKNOWN)
		return "Sanctuary could not read MPD status";
	/* Collect a leftover entry after an earlier unclean UI exit. */
	session.queued = true;
	if (!cleanup())
		return pending;
	c = mpdc();
	if (!c)
		return "Sanctuary could not read MPD status";
	sysc_alive();
	switch (ambient_write(view.levels)) {
	case AMBIENT_UNAVAILABLE:
		return "Sanctuary needs RAM storage under /run";
	case AMBIENT_FAILED:
		return "Could not create the Sanctuary loop";
	case AMBIENT_DONE:
		break;
	}
	session.queued = true;
	session.id = mpd_run_add_id(c, AMBIENT_PATH);
	if (session.id < 0) {
		bool rejected = mpd_connection_get_error(c) == MPD_ERROR_SERVER;
		mpdc_check("sanctuary addid");
		session.queued = !rejected;
		return rejected ? "MPD rejected the Sanctuary WAV under /run/discfw/ambient" : "Sanctuary playback result is unknown";
	}
	dtsguard_cancel(); /* The private file contains only our signed PCM samples. */
	session.options = true;
	if (!mpd_command_list_begin(c, false) || !mpd_send_consume(c, false) || !mpd_send_random(c, false) ||
	    !mpd_send_single(c, true) || !mpd_send_repeat(c, true) || !mpd_send_crossfade(c, 0) ||
	    !mpd_send_play_id(c, (unsigned)session.id) || !mpd_command_list_end(c) || !mpd_response_finish(c)) {
		bool rejected = mpd_connection_get_error(c) == MPD_ERROR_SERVER;
		mpdc_check("sanctuary playid");
		return rejected ? "MPD could not start the Sanctuary loop" : "Sanctuary playback result is unknown";
	}
	session.gain = 100;
	session.active = true;
	session.hold = sysc_send("screen hold");
	session.end = mono_ms() + 60000LL * minutes[view.selected_time];
	view.seconds = -1;
	update_controls();
	lv_timer_resume(session.timer);
	lv_timer_ready(session.timer);
	return NULL;
}

static void play_clicked(lv_event_t *e)
{
	(void)e;
	if (session.active || session.queued || session.options) {
		stop();
		return;
	}
	const char *error = start();
	if (error) {
		if (!stop())
			lv_timer_resume(session.timer);
		ui_toast(error);
	}
}

static void set_level(unsigned i)
{
	snprintf(view.percentages[i], sizeof(view.percentages[i]), "%u%%", view.levels[i]);
	lv_label_set_text_static(view.value[i], view.percentages[i]);
}

static void level_changed(lv_event_t *e)
{
	unsigned i = (uintptr_t)lv_event_get_user_data(e);
	view.levels[i] = lv_slider_get_value(view.slider[i]);
	view.selected_preset = -1;
	set_level(i);
	for (unsigned p = 0; p < sizeof(presets) / sizeof(*presets); p++)
		lv_obj_remove_state(view.preset[p], LV_STATE_CHECKED);
}

static void preset_clicked(lv_event_t *e)
{
	unsigned p = (uintptr_t)lv_event_get_user_data(e);

	memcpy(view.levels, presets[p].levels, sizeof(view.levels));
	for (unsigned i = 0; i < AMBIENT_LAYERS; i++) {
		lv_slider_set_value(view.slider[i], view.levels[i], LV_ANIM_OFF);
		set_level(i);
	}
	view.selected_preset = (int)p;
	update_controls();
}

static void time_clicked(lv_event_t *e)
{
	view.selected_time = (uintptr_t)lv_event_get_user_data(e);
	update_controls();
}

static lv_obj_t *chip(const char *text, int dx, int y, int w, lv_event_cb_t click, unsigned i)
{
	lv_obj_t *b = ui_text_button(view.scr, text, click, (void *)(uintptr_t)i);
	lv_obj_t *label = lv_obj_get_child(b, 0);

	lv_obj_set_size(b, w, 29);
	lv_obj_align(b, LV_ALIGN_TOP_MID, dx, y);
	lv_obj_set_style_bg_color(b, ui_color_raised(), 0);
	lv_obj_set_style_bg_color(b, ui_color_accent_soft(), LV_STATE_CHECKED);
	lv_obj_set_style_bg_color(b, ui_color_accent_soft(), LV_STATE_PRESSED);
	lv_obj_set_style_border_width(b, 1, 0);
	lv_obj_set_style_border_color(b, ui_color_border(), 0);
	lv_obj_set_style_border_color(b, ui_color_accent(), LV_STATE_CHECKED);
	lv_obj_set_style_text_color(label, ui_color_text(), 0);
	lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
	lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_CLIP);
	return b;
}

static void screen_event(lv_event_t *e)
{
	if (lv_event_get_code(e) == LV_EVENT_SCREEN_UNLOAD_START)
		sanctuary_pause();
	else
		view.scr = NULL;
}

static lv_obj_t *create(void *arg)
{
	(void)arg;
	if (!session.timer) {
		session.timer = lv_timer_create(tick, TICK_MS, NULL);
		if (!session.timer)
			return NULL;
		lv_timer_pause(session.timer);
		session.gain = 100;
		if (atexit(sanctuary_exit) != 0) {
			lv_timer_delete(session.timer);
			session.timer = NULL;
			return NULL;
		}
	}
	view.scr = ui_screen(tr("Sleep Sanctuary"), NULL);
	view.selected_preset = 0;
	view.selected_time = 1;
	memcpy(view.levels, presets[0].levels, sizeof(view.levels));
	for (unsigned i = 0; i < sizeof(presets) / sizeof(*presets); i++)
		view.preset[i] = chip(presets[i].name, ((int)i - 1) * 79, 65, 73, preset_clicked, i);
	for (unsigned i = 0; i < AMBIENT_LAYERS; i++) {
		int y = 102 + 26 * (int)i;
		lv_obj_t *label = ui_label(view.scr, &lv_font_montserrat_14, tr(layers[i]));
		lv_obj_set_pos(label, 45, y);
		lv_obj_set_style_text_color(label, ui_color_text(), 0);
		view.slider[i] = lv_slider_create(view.scr);
		lv_obj_set_pos(view.slider[i], 160, y + 6);
		lv_obj_set_size(view.slider[i], 104, 5);
		lv_obj_set_ext_click_area(view.slider[i], 8);
		lv_obj_set_style_bg_color(view.slider[i], ui_color_border(), LV_PART_MAIN);
		lv_obj_set_style_bg_color(view.slider[i], ui_color_accent(), LV_PART_INDICATOR);
		lv_obj_set_style_bg_color(view.slider[i], ui_color_accent(), LV_PART_KNOB);
		lv_obj_set_style_pad_all(view.slider[i], 4, LV_PART_KNOB);
		lv_slider_set_range(view.slider[i], 0, 100);
		lv_slider_set_value(view.slider[i], view.levels[i], LV_ANIM_OFF);
		lv_obj_add_event_cb(view.slider[i], level_changed, LV_EVENT_VALUE_CHANGED, (void *)(uintptr_t)i);
		view.value[i] = ui_label(view.scr, &lv_font_montserrat_14, "");
		lv_obj_set_width(view.value[i], 42);
		lv_obj_set_pos(view.value[i], 273, y);
		lv_obj_set_style_text_align(view.value[i], LV_TEXT_ALIGN_RIGHT, 0);
		lv_obj_set_style_text_color(view.value[i], ui_color_muted(), 0);
		set_level(i);
	}
	for (unsigned i = 0; i < sizeof(times) / sizeof(*times); i++)
		view.time[i] = chip(times[i], 65 * (int)i - 98, 257, 61, time_clicked, i);
	view.play = ui_text_button(view.scr, "Play", play_clicked, NULL);
	lv_obj_set_size(view.play, 96, 33);
	lv_obj_align(view.play, LV_ALIGN_TOP_MID, 0, 292);
	view.status = ui_label(view.scr, &lv_font_montserrat_14, "");
	lv_obj_set_width(view.status, 164);
	lv_label_set_long_mode(view.status, LV_LABEL_LONG_MODE_CLIP);
	lv_obj_set_style_text_align(view.status, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(view.status, ui_color_muted(), 0);
	lv_obj_align(view.status, LV_ALIGN_TOP_MID, 0, 328);
	lv_obj_add_event_cb(view.scr, screen_event, LV_EVENT_SCREEN_UNLOAD_START, NULL);
	lv_obj_add_event_cb(view.scr, screen_event, LV_EVENT_DELETE, NULL);
	update_controls();
	return view.scr;
}

const struct screen_ops scr_sanctuary = { .name = "sanctuary", .create = create };
