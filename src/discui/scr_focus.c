/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "scr_focus.h"
#include "lang.h"
#include "mpdc.h"
#include "ui.h"

#include <stdio.h>
#include <stdlib.h>

#define RING_SIZE 258
#define RING_CY 172
#define RING_W 8

#define FADE_STEPS 5
#define FADE_STEP_MS 150

enum focus_phase {
	FOCUS_IDLE = 0,
	FOCUS_WORK,
	FOCUS_BREAK,
	FOCUS_DONE,
};

struct focus_preset {
	int work_min;
	int break_min;
	const char *label;
};

static const struct focus_preset presets[] = {
	{ 25,  5, "25/5" },
	{ 50, 10, "50/10" },
	{ 15,  3, "15/3" },
};
#define N_PRESETS (int)(sizeof(presets) / sizeof(presets[0]))

struct focus_ui {
	lv_obj_t *scr;
	lv_obj_t *ring;
	lv_obj_t *phase_lbl;
	lv_obj_t *time_lbl;
	lv_obj_t *sub_lbl;
	lv_obj_t *play_btn;
	lv_obj_t *play_lbl;
	lv_obj_t *reset_btn;
	lv_obj_t *skip_btn;
	lv_obj_t *preset_btn;
	lv_obj_t *preset_lbl;
	lv_obj_t *music_btn;
	lv_obj_t *music_lbl;
};

static struct {
	bool prefs_loaded;
	bool bg_listening;
	enum focus_phase phase;
	bool paused;
	int preset_idx;
	bool auto_pause;
	int sessions;
	int64_t end_ms;
	int64_t rem_ms;
	int64_t total_ms;
	lv_timer_t *fade_timer;
	int fade_step;
	int saved_vol;
	bool vol_saved;
	bool paused_by_focus;
} fstate;

static void ui_sync(struct focus_ui *u);

static void prefs_ensure(void)
{
	int p;

	if (fstate.prefs_loaded)
		return;
	fstate.prefs_loaded = true;
	p = state_get_int("focus.preset", 0);
	if (p < 0 || p >= N_PRESETS)
		p = 0;
	fstate.preset_idx = p;
	fstate.auto_pause = state_get_int("focus.autopause", 0) != 0;
	fstate.total_ms = (int64_t)presets[p].work_min * 60 * 1000;
	fstate.rem_ms = fstate.total_ms;
}

static int64_t current_rem_ms(void)
{
	int64_t r;

	prefs_ensure();
	if (fstate.phase == FOCUS_IDLE)
		return (int64_t)presets[fstate.preset_idx].work_min * 60 * 1000;
	if (fstate.phase == FOCUS_DONE)
		return 0;
	if (fstate.paused)
		return fstate.rem_ms > 0 ? fstate.rem_ms : 0;
	r = fstate.end_ms - mono_ms();
	return r > 0 ? r : 0;
}

static void fade_abort_restore(void)
{
	if (fstate.fade_timer) {
		lv_timer_delete(fstate.fade_timer);
		fstate.fade_timer = NULL;
	}
	if (fstate.vol_saved) {
		sysc_send("vol %d", fstate.saved_vol);
		fstate.vol_saved = false;
	}
	fstate.fade_step = 0;
}

static void fade_tick(lv_timer_t *t)
{
	(void)t;
	if (fstate.fade_step < FADE_STEPS && app.mpd.state != PS_PLAY) {
		fade_abort_restore();
		return;
	}
	fstate.fade_step++;
	if (fstate.fade_step < FADE_STEPS) {
		int v = fstate.saved_vol * (FADE_STEPS - fstate.fade_step) / FADE_STEPS;
		sysc_send("vol %d", v);
	} else if (fstate.fade_step == FADE_STEPS) {
		sysc_send("vol 0");
		if (app.mpd.state == PS_PLAY) {
			mpdc_toggle();
			fstate.paused_by_focus = true;
		}
	} else {
		fade_abort_restore();
	}
}

static void fade_start(void)
{
	fade_abort_restore();
	if (!fstate.auto_pause || app.mpd.state != PS_PLAY)
		return;
	fstate.saved_vol = app.sys.volume;
	if (fstate.saved_vol < 0)
		fstate.saved_vol = 0;
	else if (fstate.saved_vol > 100)
		fstate.saved_vol = 100;
	if (fstate.saved_vol <= 5) {
		mpdc_toggle();
		fstate.paused_by_focus = true;
		return;
	}
	fstate.vol_saved = true;
	fstate.fade_step = 0;
	fstate.fade_timer = lv_timer_create(fade_tick, FADE_STEP_MS, NULL);
}

static void maybe_resume_music(void)
{
	fade_abort_restore();
	if (fstate.auto_pause && fstate.paused_by_focus) {
		if (app.mpd.state == PS_PAUSE)
			mpdc_toggle();
		fstate.paused_by_focus = false;
	}
}

static void focus_advance(void)
{
	int64_t now, brk_ms;

	if ((fstate.phase != FOCUS_WORK && fstate.phase != FOCUS_BREAK) || fstate.paused)
		return;
	now = mono_ms();
	if (now < fstate.end_ms)
		return;
	if (fstate.phase == FOCUS_WORK) {
		brk_ms = (int64_t)presets[fstate.preset_idx].break_min * 60 * 1000;
		fstate.sessions++;
		if (now < fstate.end_ms + brk_ms) {
			fstate.phase = FOCUS_BREAK;
			fstate.total_ms = brk_ms;
			fstate.end_ms += brk_ms;
			fstate.rem_ms = fstate.end_ms - now;
			fade_start();
			ui_toast(tr("Focus complete — Break"));
		} else {
			fstate.phase = FOCUS_DONE;
			fstate.total_ms = (int64_t)presets[fstate.preset_idx].work_min * 60 * 1000;
			fstate.rem_ms = 0;
			fstate.end_ms = 0;
			fstate.paused = false;
			fade_start();
			ui_toast(tr("Break complete"));
		}
	} else {
		fstate.phase = FOCUS_DONE;
		fstate.total_ms = (int64_t)presets[fstate.preset_idx].work_min * 60 * 1000;
		fstate.rem_ms = 0;
		fstate.end_ms = 0;
		fstate.paused = false;
		ui_toast(tr("Break complete"));
	}
}

static void bg_event(uint32_t evs, void *ctx)
{
	(void)ctx;
	if ((evs & EV_STATUS) && app.mpd.state == PS_PLAY)
		fstate.paused_by_focus = false;
	if (evs & (EV_SECOND | EV_SYS))
		focus_advance();
}

static void bg_listen_ensure(void)
{
	if (fstate.bg_listening)
		return;
	fstate.bg_listening = true;
	app_listen(lv_layer_top(), EV_SECOND | EV_SYS | EV_STATUS, bg_event, NULL);
}

static const char *phase_label(void)
{
	if (fstate.paused && (fstate.phase == FOCUS_WORK || fstate.phase == FOCUS_BREAK))
		return tr("PAUSED");
	switch (fstate.phase) {
	case FOCUS_WORK:  return tr("FOCUS");
	case FOCUS_BREAK: return tr("BREAK");
	case FOCUS_DONE:  return tr("DONE");
	default:          return tr("READY");
	}
}

static void style_secondary_round(lv_obj_t *b)
{
	lv_obj_t *l = lv_obj_get_child(b, 0);

	lv_obj_set_style_bg_color(b, ui_color_or(0x282828, ui_color_surface()), 0);
	lv_obj_set_style_bg_opa(b, ui_theme_is_opensky() ? LV_OPA_90 : LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(b, 1, 0);
	lv_obj_set_style_border_color(b, ui_color_or(0x404040, ui_color_border()), 0);
	lv_obj_set_style_border_opa(b, LV_OPA_60, 0);
	lv_obj_set_style_text_color(l, ui_color_text(), 0);
}

static void style_pill(lv_obj_t *b, bool active)
{
	lv_obj_t *l = lv_obj_get_child(b, 0);

	if (ui_theme_is_opensky()) {
		discui_opensky_style_pill(b, active);
		lv_obj_set_style_pad_hor(b, 6, 0);
		lv_obj_set_style_pad_ver(b, 0, 0);
		return;
	}
	lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_shadow_width(b, 0, 0);
	lv_obj_set_style_pad_hor(b, 6, 0);
	lv_obj_set_style_pad_ver(b, 0, 0);
	lv_obj_set_style_bg_color(b, active ? app.accent : ui_color_or(0x282828, ui_color_surface()), 0);
	lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(b, active ? 0 : 1, 0);
	lv_obj_set_style_border_color(b, ui_color_or(0x404040, ui_color_border()), 0);
	lv_obj_set_style_text_color(l, active ? ui_color_on_accent() : ui_color_text(), 0);
}

static void ui_sync(struct focus_ui *u)
{
	int64_t rem;
	unsigned sec;
	int val;
	lv_color_t ring_col;
	bool running;
	char tbuf[16], sbuf[48], mbuf[32];

	if (!u || !u->scr)
		return;
	prefs_ensure();
	rem = current_rem_ms();
	sec = (unsigned)((rem + 999) / 1000);
	snprintf(tbuf, sizeof(tbuf), "%02u:%02u", sec / 60, sec % 60);
	lv_label_set_text(u->time_lbl, tbuf);
	lv_label_set_text(u->phase_lbl, phase_label());

	snprintf(sbuf, sizeof(sbuf), "%s %d  ·  %s", tr("Sessions"), fstate.sessions, presets[fstate.preset_idx].label);
	lv_label_set_text(u->sub_lbl, sbuf);

	if (fstate.phase == FOCUS_IDLE) {
		val = 1000;
	} else if (fstate.phase == FOCUS_DONE || fstate.total_ms <= 0) {
		val = 0;
	} else {
		val = (int)(rem * 1000 / fstate.total_ms);
		if (val < 0)
			val = 0;
		else if (val > 1000)
			val = 1000;
	}
	lv_arc_set_value(u->ring, val);

	if (fstate.paused && (fstate.phase == FOCUS_WORK || fstate.phase == FOCUS_BREAK))
		ring_col = ui_color_or(0xffa726, ui_color_warning());
	else if (fstate.phase == FOCUS_BREAK || fstate.phase == FOCUS_DONE)
		ring_col = ui_color_or(0x4caf50, ui_color_ok());
	else
		ring_col = ui_color_accent();

	lv_obj_set_style_arc_color(u->ring, ring_col, LV_PART_INDICATOR);
	lv_obj_set_style_text_color(u->phase_lbl, ring_col, 0);

	running = (fstate.phase == FOCUS_WORK || fstate.phase == FOCUS_BREAK) && !fstate.paused;
	lv_label_set_text(u->play_lbl, running ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
	lv_obj_align(u->play_lbl, LV_ALIGN_CENTER, running ? 0 : 2, 0);

	lv_label_set_text(u->preset_lbl, presets[fstate.preset_idx].label);
	snprintf(mbuf, sizeof(mbuf), "%s %s", LV_SYMBOL_AUDIO, fstate.auto_pause ? tr("Auto") : tr("Keep"));
	lv_label_set_text(u->music_lbl, mbuf);
	style_pill(u->music_btn, fstate.auto_pause);
}

static void on_play(lv_event_t *e)
{
	struct focus_ui *u = lv_event_get_user_data(e);

	prefs_ensure();
	if (fstate.phase == FOCUS_IDLE || fstate.phase == FOCUS_DONE) {
		fstate.total_ms = (int64_t)presets[fstate.preset_idx].work_min * 60 * 1000;
		fstate.rem_ms = fstate.total_ms;
		fstate.end_ms = mono_ms() + fstate.total_ms;
		fstate.phase = FOCUS_WORK;
		fstate.paused = false;
		maybe_resume_music();
	} else if (!fstate.paused) {
		fstate.rem_ms = fstate.end_ms - mono_ms();
		if (fstate.rem_ms < 0)
			fstate.rem_ms = 0;
		fstate.paused = true;
	} else {
		fstate.end_ms = mono_ms() + fstate.rem_ms;
		fstate.paused = false;
	}
	ui_sync(u);
}

static void on_reset(lv_event_t *e)
{
	struct focus_ui *u = lv_event_get_user_data(e);

	prefs_ensure();
	fade_abort_restore();
	fstate.paused_by_focus = false;
	fstate.phase = FOCUS_IDLE;
	fstate.paused = false;
	fstate.total_ms = (int64_t)presets[fstate.preset_idx].work_min * 60 * 1000;
	fstate.rem_ms = fstate.total_ms;
	fstate.end_ms = 0;
	ui_sync(u);
}

static void on_skip(lv_event_t *e)
{
	struct focus_ui *u = lv_event_get_user_data(e);

	prefs_ensure();
	fade_abort_restore();
	if (fstate.phase == FOCUS_WORK) {
		fstate.phase = FOCUS_BREAK;
		fstate.total_ms = (int64_t)presets[fstate.preset_idx].break_min * 60 * 1000;
		fstate.rem_ms = fstate.total_ms;
		fstate.end_ms = mono_ms() + fstate.total_ms;
		fstate.paused = false;
	} else if (fstate.phase == FOCUS_BREAK) {
		fstate.phase = FOCUS_DONE;
		fstate.total_ms = (int64_t)presets[fstate.preset_idx].work_min * 60 * 1000;
		fstate.rem_ms = 0;
		fstate.end_ms = 0;
		fstate.paused = false;
	} else if (fstate.phase == FOCUS_DONE) {
		fstate.phase = FOCUS_IDLE;
		fstate.total_ms = (int64_t)presets[fstate.preset_idx].work_min * 60 * 1000;
		fstate.rem_ms = fstate.total_ms;
		fstate.end_ms = 0;
		fstate.paused = false;
	}
	ui_sync(u);
}

static void on_preset(lv_event_t *e)
{
	struct focus_ui *u = lv_event_get_user_data(e);
	char msg[32];

	prefs_ensure();
	fstate.preset_idx = (fstate.preset_idx + 1) % N_PRESETS;
	state_set_int("focus.preset", fstate.preset_idx);
	if (fstate.phase == FOCUS_IDLE || fstate.phase == FOCUS_DONE) {
		fstate.phase = FOCUS_IDLE;
		fstate.total_ms = (int64_t)presets[fstate.preset_idx].work_min * 60 * 1000;
		fstate.rem_ms = fstate.total_ms;
	} else {
		snprintf(msg, sizeof(msg), "%s: %s", tr("Next"), presets[fstate.preset_idx].label);
		ui_toast(msg);
	}
	ui_sync(u);
}

static void on_music(lv_event_t *e)
{
	struct focus_ui *u = lv_event_get_user_data(e);

	prefs_ensure();
	fstate.auto_pause = !fstate.auto_pause;
	state_set_int("focus.autopause", fstate.auto_pause ? 1 : 0);
	if (!fstate.auto_pause) {
		fade_abort_restore();
		fstate.paused_by_focus = false;
	}
	ui_toast(tr(fstate.auto_pause ? "Pause music on break" : "Keep music playing"));
	ui_sync(u);
}

static void on_event(uint32_t evs, void *ctx)
{
	struct focus_ui *u = ctx;

	if (evs && (!app.sys.screen_on || lv_screen_active() != u->scr))
		return;
	focus_advance();
	ui_sync(u);
}

static void on_delete(lv_event_t *e)
{
	struct focus_ui *u = lv_event_get_user_data(e);

	free(u);
}

static lv_obj_t *create(void *arg)
{
	struct focus_ui *u = calloc(1, sizeof(*u));

	(void)arg;
	prefs_ensure();
	bg_listen_ensure();
	u->scr = ui_screen("", NULL);
	lv_obj_set_user_data(u->scr, u);
	if (ui_theme_is_opensky())
		opensky_sky_create_no_orb(u->scr);

	u->ring = lv_arc_create(u->scr);
	lv_obj_set_size(u->ring, RING_SIZE, RING_SIZE);
	lv_obj_set_pos(u->ring, SCR_W / 2 - RING_SIZE / 2, RING_CY - RING_SIZE / 2);
	lv_arc_set_rotation(u->ring, 270);
	lv_arc_set_bg_angles(u->ring, 0, 360);
	lv_arc_set_range(u->ring, 0, 1000);
	lv_obj_set_style_arc_width(u->ring, RING_W, LV_PART_MAIN);
	lv_obj_set_style_arc_width(u->ring, RING_W, LV_PART_INDICATOR);
	lv_obj_set_style_arc_rounded(u->ring, true, LV_PART_INDICATOR);
	lv_obj_set_style_arc_color(u->ring, ui_color_or(0x2a2a2a, ui_color_border()), LV_PART_MAIN);
	if (ui_theme_is_opensky()) {
		lv_obj_set_style_arc_color(u->ring, ui_color_muted(), LV_PART_MAIN);
		lv_obj_set_style_arc_opa(u->ring, LV_OPA_40, LV_PART_MAIN);
	}
	lv_obj_remove_style(u->ring, NULL, LV_PART_KNOB);
	lv_obj_set_clickable(u->ring, false);

	u->phase_lbl = ui_label(u->scr, app.font.s, "");
	lv_obj_set_style_text_align(u->phase_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_align(u->phase_lbl, LV_ALIGN_TOP_MID, 0, 72);

	u->time_lbl = ui_label(u->scr, app.font.clock, "");
	lv_obj_set_style_text_align(u->time_lbl, LV_TEXT_ALIGN_CENTER, 0);
	if (!ui_theme_is_default())
		lv_obj_set_style_text_color(u->time_lbl, ui_color_text(), 0);
	lv_obj_align(u->time_lbl, LV_ALIGN_TOP_MID, 0, 98);

	u->sub_lbl = ui_label(u->scr, app.font.s, "");
	lv_obj_set_style_text_align(u->sub_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(u->sub_lbl, ui_color_or(0x8a8a8a, ui_color_muted()), 0);
	lv_obj_align(u->sub_lbl, LV_ALIGN_TOP_MID, 0, 176);

	u->reset_btn = ui_round_button(u->scr, LV_SYMBOL_REFRESH, 38, on_reset, u);
	style_secondary_round(u->reset_btn);
	lv_obj_align(u->reset_btn, LV_ALIGN_TOP_MID, -54, 213);

	u->play_btn = ui_round_button(u->scr, LV_SYMBOL_PLAY, 48, on_play, u);
	u->play_lbl = lv_obj_get_child(u->play_btn, 0);
	lv_obj_align(u->play_btn, LV_ALIGN_TOP_MID, 0, 208);

	u->skip_btn = ui_round_button(u->scr, LV_SYMBOL_NEXT, 38, on_skip, u);
	style_secondary_round(u->skip_btn);
	lv_obj_align(u->skip_btn, LV_ALIGN_TOP_MID, 54, 213);

	u->preset_btn = lv_button_create(u->scr);
	lv_obj_set_size(u->preset_btn, 74, 28);
	lv_obj_align(u->preset_btn, LV_ALIGN_TOP_MID, -41, 306);
	u->preset_lbl = ui_label(u->preset_btn, app.font.s, "");
	lv_obj_center(u->preset_lbl);
	style_pill(u->preset_btn, false);
	lv_obj_add_event_cb(u->preset_btn, on_preset, LV_EVENT_CLICKED, u);

	u->music_btn = lv_button_create(u->scr);
	lv_obj_set_size(u->music_btn, 74, 28);
	lv_obj_align(u->music_btn, LV_ALIGN_TOP_MID, 41, 306);
	u->music_lbl = ui_label(u->music_btn, app.font.s, "");
	lv_obj_center(u->music_lbl);
	style_pill(u->music_btn, false);
	lv_obj_add_event_cb(u->music_btn, on_music, LV_EVENT_CLICKED, u);

	app_listen(u->scr, EV_SECOND | EV_SYS | EV_SETTINGS, on_event, u);
	lv_obj_add_event_cb(u->scr, on_delete, LV_EVENT_DELETE, u);
	ui_sync(u);
	return u->scr;
}

static void shown(lv_obj_t *scr)
{
	struct focus_ui *u = scr ? lv_obj_get_user_data(scr) : NULL;

	if (!u)
		return;
	focus_advance();
	ui_sync(u);
}

const char *focus_status_summary(char *buf, size_t len)
{
	int64_t rem;
	unsigned sec;

	prefs_ensure();
	focus_advance();
	if (fstate.phase == FOCUS_IDLE) {
		snprintf(buf, len, "%s", presets[fstate.preset_idx].label);
		return buf;
	}
	if (fstate.phase == FOCUS_DONE) {
		snprintf(buf, len, "%s", tr("Done"));
		return buf;
	}
	rem = current_rem_ms();
	sec = (unsigned)((rem + 999) / 1000);
	snprintf(buf, len, "%02u:%02u · %s", sec / 60, sec % 60, phase_label());
	return buf;
}

const struct screen_ops scr_focus = {
	.name = "focus",
	.create = create,
	.shown = shown,
};
