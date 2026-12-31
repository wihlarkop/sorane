/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * "Sorane Wrapped" offline listening recap screen for the 360x360 round display.
 *
 * Works on Open Sky (frosted glass carousel + sky backdrop) and discfw-dark
 * without regressing existing screens.
 */
#include "scr_wrapped.h"
#include "cardio.h"
#include "lang.h"
#include "wrapped.h"

#include <disc/settings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WRAP_SLIDES      5
#define WRAP_CARD_W      264
#define WRAP_CARD_H      188
#define WRAP_CARD_X      ((SCR_W - WRAP_CARD_W) / 2)
#define WRAP_CARD_Y      92
#define WRAP_INNER_W     240
#define WRAP_SWIPE_MIN   32

struct rank_row {
	lv_obj_t *name;
	lv_obj_t *count;
	lv_obj_t *bar;
};

struct wrapped_ui {
	lv_obj_t *scr;
	lv_obj_t *period_btn[3];
	lv_obj_t *period_lbl[3];
	lv_obj_t *card;
	lv_obj_t *slides[WRAP_SLIDES];
	lv_obj_t *empty_box;
	lv_obj_t *empty_icon;
	lv_obj_t *empty_title;
	lv_obj_t *empty_sub;
	lv_obj_t *dots[WRAP_SLIDES];
	lv_obj_t *nav_bar;
	lv_obj_t *btn_prev;
	lv_obj_t *btn_next;
	lv_obj_t *btn_export;

	/* Slide 0: Overview */
	lv_obj_t *ov_period;
	lv_obj_t *ov_time;
	lv_obj_t *ov_plays;
	lv_obj_t *ov_streak;
	lv_obj_t *ov_hour;

	/* Slides 1..3: Top 5 Artists, Albums, Tracks */
	struct rank_row rows[3][WRAPPED_TOP_MAX];
	lv_obj_t *cat_empty[3];

	/* Slide 4: Archetype & Export */
	lv_obj_t *vibe_badge;
	lv_obj_t *vibe_badge_lbl;
	lv_obj_t *vibe_desc;
	lv_obj_t *vibe_detail;
	lv_obj_t *vibe_export_note;

	enum wrapped_period period;
	int slide;
	int press_x;
	int press_y;
	bool has_export_msg;
	char export_msg[128];
	struct wrapped_summary summary;
};

static const char *const period_titles[3] = { "Month", "Year", "All" };

static const char *period_token(enum wrapped_period p)
{
	switch (p) {
	case WRAPPED_MONTH: return "Month";
	case WRAPPED_YEAR:  return "Year";
	default:            return "All";
	}
}

static lv_obj_t *make_box(lv_obj_t *parent, int x, int y, int w, int h)
{
	lv_obj_t *o = lv_obj_create(parent);

	lv_obj_remove_style_all(o);
	lv_obj_set_pos(o, x, y);
	lv_obj_set_size(o, w, h);
	lv_obj_set_clickable(o, false);
	lv_obj_set_scrollable(o, false);
	return o;
}

static void style_card_container(lv_obj_t *card)
{
	if (ui_theme_is_opensky()) {
		discui_opensky_style_glass_card(card, 22);
		return;
	}
	lv_obj_set_style_bg_color(card, ui_color_or(0x1b1b1b, ui_color_surface()), 0);
	lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(card, 18, 0);
	lv_obj_set_style_border_width(card, 1, 0);
	lv_obj_set_style_border_color(card, ui_color_or(0x363636, ui_color_border()), 0);
	lv_obj_set_style_border_opa(card, LV_OPA_COVER, 0);
	lv_obj_set_style_shadow_width(card, 0, 0);
}

static void style_period_pill(lv_obj_t *btn, lv_obj_t *lbl, bool active)
{
	if (ui_theme_is_opensky()) {
		discui_opensky_style_pill(btn, active);
		lv_obj_set_style_pad_hor(btn, 0, 0);
		lv_obj_set_style_pad_ver(btn, 0, 0);
		if (lbl)
			lv_obj_set_style_text_color(lbl,
						    active ? ui_color_on_accent() : ui_color_text(), 0);
		return;
	}
	lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_shadow_width(btn, 0, 0);
	lv_obj_set_style_bg_color(btn, active ? app.accent : ui_color_or(0x262626, ui_color_raised()), 0);
	lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(btn, active ? 0 : 1, 0);
	lv_obj_set_style_border_color(btn, ui_color_or(0x3c3c3c, ui_color_border()), 0);
	if (lbl)
		lv_obj_set_style_text_color(lbl,
					    active ? ui_color_on_accent() : ui_color_text(), 0);
}

static void style_nav_btn(lv_obj_t *btn, bool primary)
{
	lv_obj_t *lbl = lv_obj_get_child_count(btn) > 0 ? lv_obj_get_child(btn, 0) : NULL;

	if (ui_theme_is_opensky()) {
		discui_opensky_style_dialog_btn(btn, primary);
		return;
	}
	lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_shadow_width(btn, 0, 0);
	lv_obj_set_style_bg_color(btn, primary ? app.accent : ui_color_or(0x262626, ui_color_raised()), 0);
	lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(btn, primary ? 0 : 1, 0);
	lv_obj_set_style_border_color(btn, ui_color_or(0x404040, ui_color_border()), 0);
	if (lbl)
		lv_obj_set_style_text_color(lbl,
					    primary ? ui_color_on_accent() : ui_color_text(), 0);
}

static void fmt_hour_label(uint8_t hour, char *buf, size_t len)
{
	if (set_get_bool("time.24h")) {
		snprintf(buf, len, "%02u:00", (unsigned)hour);
	} else {
		unsigned h12 = hour % 12u;
		if (h12 == 0u)
			h12 = 12u;
		snprintf(buf, len, "%u %s", h12, hour < 12u ? "AM" : "PM");
	}
}

static void update_dots(struct wrapped_ui *u)
{
	int x = (SCR_W - (WRAP_SLIDES * 6 + 8 + (WRAP_SLIDES - 1) * 6)) / 2;
	bool show_dots = !u->summary.clock_unset && u->summary.has_data;

	for (int i = 0; i < WRAP_SLIDES; i++) {
		bool active = (i == u->slide);
		int w = active ? 14 : 6;

		lv_obj_set_hidden(u->dots[i], !show_dots);
		if (!show_dots)
			continue;
		lv_obj_set_pos(u->dots[i], x, 286);
		lv_obj_set_size(u->dots[i], w, 6);
		lv_obj_set_style_bg_color(u->dots[i],
					  active ? app.accent : ui_color_or(0x585858, ui_color_muted()), 0);
		lv_obj_set_style_bg_opa(u->dots[i], active ? LV_OPA_COVER : LV_OPA_60, 0);
		x += w + 6;
	}
}

static void populate_rank_slide(struct rank_row *rows, lv_obj_t *empty_lbl,
				const struct wrapped_item *items, int n,
				const char *empty_msg)
{
	uint32_t max_plays = (n > 0 && items[0].plays > 0u) ? items[0].plays : 1u;

	lv_obj_set_hidden(empty_lbl, n > 0);
	if (n == 0)
		lv_label_set_text(empty_lbl, tr(empty_msg));

	for (int i = 0; i < WRAPPED_TOP_MAX; i++) {
		bool vis = (i < n);
		lv_obj_set_hidden(rows[i].name, !vis);
		lv_obj_set_hidden(rows[i].count, !vis);
		lv_obj_set_hidden(rows[i].bar, !vis);
		if (!vis)
			continue;
		lv_label_set_text_fmt(rows[i].name, "%d. %s", i + 1, items[i].name);
		lv_label_set_text_fmt(rows[i].count, "%u", items[i].plays);
		lv_bar_set_range(rows[i].bar, 0, (int32_t)max_plays);
		lv_bar_set_value(rows[i].bar, (int32_t)items[i].plays, LV_ANIM_OFF);
	}
}

static void render(struct wrapped_ui *u)
{
	const struct wrapped_summary *s = &u->summary;
	bool ready = !s->clock_unset && s->has_data;
	char dur[32], hour_buf[16];

	for (int i = 0; i < 3; i++)
		style_period_pill(u->period_btn[i], u->period_lbl[i], (int)u->period == i);

	lv_obj_set_hidden(u->empty_box, ready);
	lv_obj_set_hidden(u->btn_prev, !ready);
	lv_obj_set_hidden(u->btn_next, !ready);
	lv_obj_set_hidden(u->btn_export, !ready);

	if (!ready) {
		for (int i = 0; i < WRAP_SLIDES; i++)
			lv_obj_set_hidden(u->slides[i], true);
		if (s->clock_unset) {
			lv_label_set_text(u->empty_icon, LV_SYMBOL_BELL);
			lv_label_set_text(u->empty_title, tr("Clock not set"));
			lv_label_set_text(u->empty_sub,
					  tr("Set date & time, or switch to All"));
		} else {
			lv_label_set_text(u->empty_icon, LV_SYMBOL_AUDIO);
			lv_label_set_text(u->empty_title, tr("No listening history yet"));
			lv_label_set_text(u->empty_sub,
					  tr("Play tracks for 30s+ to build your recap"));
		}
		update_dots(u);
		return;
	}

	for (int i = 0; i < WRAP_SLIDES; i++)
		lv_obj_set_hidden(u->slides[i], i != u->slide);

	/* Slide 0: Overview */
	lv_label_set_text(u->ov_period,
			  s->period == WRAPPED_ALL ? tr("All Time") : s->period_label);
	wrapped_fmt_duration(s->total_seconds, dur, sizeof(dur));
	lv_label_set_text(u->ov_time, dur);
	lv_label_set_text_fmt(u->ov_plays, "%u", s->total_plays);
	if (s->longest_streak_days == 1u)
		lv_label_set_text(u->ov_streak, tr("1 day"));
	else
		lv_label_set_text_fmt(u->ov_streak, tr("%u days"), s->longest_streak_days);
	if (s->has_busiest_hour) {
		fmt_hour_label(s->busiest_hour, hour_buf, sizeof(hour_buf));
		lv_label_set_text(u->ov_hour, hour_buf);
	} else {
		lv_label_set_text(u->ov_hour, "—");
	}

	/* Slides 1..3 */
	populate_rank_slide(u->rows[0], u->cat_empty[0], s->top_artists, s->n_artists,
			    "No artist tags yet");
	populate_rank_slide(u->rows[1], u->cat_empty[1], s->top_albums, s->n_albums,
			    "No album tags yet");
	populate_rank_slide(u->rows[2], u->cat_empty[2], s->top_tracks, s->n_tracks,
			    "No track tags yet");

	/* Slide 4: Vibe & Export */
	lv_label_set_text(u->vibe_badge_lbl, tr(s->archetype));
	lv_label_set_text(u->vibe_desc, tr(s->archetype_desc));
	if (s->n_artists > 0) {
		lv_label_set_text_fmt(u->vibe_detail, tr("Top artist: %s"),
				      s->top_artists[0].name);
	} else if (s->total_plays > 0u) {
		char avg[32];
		wrapped_fmt_duration(s->total_seconds / s->total_plays, avg, sizeof(avg));
		lv_label_set_text_fmt(u->vibe_detail, tr("Avg track: %s"), avg);
	} else {
		lv_label_set_text(u->vibe_detail, "");
	}
	lv_label_set_text(u->vibe_export_note,
			  u->has_export_msg ? u->export_msg
					    : tr("Saves JSON & SVG to .discfw/wrapped/"));

	update_dots(u);
}

static void load_period(struct wrapped_ui *u, enum wrapped_period p)
{
	u->period = p;
	u->has_export_msg = false;
	u->export_msg[0] = '\0';
	wrapped_aggregate(p, 0, &u->summary);
	render(u);
}

static void on_period(lv_event_t *e)
{
	struct wrapped_ui *u = lv_event_get_user_data(e);
	lv_obj_t *btn = lv_event_get_target_obj(e);

	for (int i = 0; i < 3; i++) {
		if (u->period_btn[i] == btn) {
			load_period(u, (enum wrapped_period)i);
			return;
		}
	}
}

static void step_slide(struct wrapped_ui *u, int delta)
{
	if (!u->summary.has_data || u->summary.clock_unset)
		return;
	u->slide = (u->slide + delta + WRAP_SLIDES) % WRAP_SLIDES;
	render(u);
}

static void on_prev(lv_event_t *e)
{
	step_slide(lv_event_get_user_data(e), -1);
}

static void on_next(lv_event_t *e)
{
	step_slide(lv_event_get_user_data(e), +1);
}

static void on_export(lv_event_t *e)
{
	struct wrapped_ui *u = lv_event_get_user_data(e);
	struct wrapped_export_result res;
	const char *msg;

	if (!u->summary.has_data || u->summary.clock_unset) {
		ui_toast("Nothing to export yet");
		return;
	}
	if (!card_present()) {
		snprintf(u->export_msg, sizeof(u->export_msg), "%s", tr("No SD card"));
		u->has_export_msg = true;
		ui_toast("No SD card");
		render(u);
		return;
	}

	ui_busy("Exporting…");
	sysc_alive();
	res = wrapped_export_sd(&u->summary);
	if (res.status == SOR_DONE) {
		snprintf(u->export_msg, sizeof(u->export_msg), "%s",
			 tr("Exported to .discfw/wrapped/"));
		u->has_export_msg = true;
		ui_toast("Exported to .discfw/wrapped/");
	} else {
		msg = res.err_no ? card_write_error(res.err_no) : "Export failed";
		snprintf(u->export_msg, sizeof(u->export_msg), "%s", tr(msg));
		u->has_export_msg = true;
		ui_toast(msg);
	}
	render(u);
}

static void on_touch(lv_event_t *e)
{
	struct wrapped_ui *u = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *in = lv_indev_active();
	lv_point_t p;

	if (!u || !in)
		return;
	lv_indev_get_point(in, &p);
	if (code == LV_EVENT_PRESSED) {
		u->press_x = p.x;
		u->press_y = p.y;
	} else if (code == LV_EVENT_RELEASED) {
		int dx = p.x - u->press_x;
		int dy = p.y - u->press_y;
		if (abs(dx) >= WRAP_SWIPE_MIN && abs(dx) > abs(dy))
			step_slide(u, dx < 0 ? +1 : -1);
	}
}

static void on_delete(lv_event_t *e)
{
	free(lv_event_get_user_data(e));
}

static void build_overview_slide(struct wrapped_ui *u, lv_obj_t *slide)
{
	static const char *const labels[3] = { "Counted plays", "Longest streak", "Peak hour" };
	lv_obj_t *sub, *stat_val[3];
	const lv_font_t *fs = app.font.s ? app.font.s : &lv_font_montserrat_14;
	const lv_font_t *fl = app.font.l ? app.font.l : &lv_font_montserrat_20;

	u->ov_period = ui_label(slide, fs, "");
	lv_obj_set_width(u->ov_period, WRAP_INNER_W);
	lv_obj_set_style_text_color(u->ov_period, app.accent, 0);
	lv_obj_set_style_text_align(u->ov_period, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_pos(u->ov_period, 0, 0);

	u->ov_time = ui_label(slide, fl, "0m");
	lv_obj_set_width(u->ov_time, WRAP_INNER_W);
	lv_obj_set_style_text_color(u->ov_time, ui_color_text(), 0);
	lv_obj_set_style_text_align(u->ov_time, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_pos(u->ov_time, 0, 22);

	sub = ui_label(slide, fs, tr("listening time"));
	lv_obj_set_width(sub, WRAP_INNER_W);
	lv_obj_set_style_text_color(sub, ui_color_or(0xa0a0a0, ui_color_muted()), 0);
	lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_pos(sub, 0, 48);

	for (int i = 0; i < 3; i++) {
		int y = 76 + i * 28;
		lv_obj_t *k = ui_label(slide, fs, tr(labels[i]));
		lv_obj_set_pos(k, 4, y);
		lv_obj_set_style_text_color(k, ui_color_or(0xa8a8a8, ui_color_muted()), 0);

		stat_val[i] = ui_label(slide, fs, "");
		lv_obj_set_width(stat_val[i], 106);
		lv_obj_set_pos(stat_val[i], WRAP_INNER_W - 110, y);
		lv_obj_set_style_text_align(stat_val[i], LV_TEXT_ALIGN_RIGHT, 0);
		lv_obj_set_style_text_color(stat_val[i], ui_color_text(), 0);
	}
	u->ov_plays = stat_val[0];
	u->ov_streak = stat_val[1];
	u->ov_hour = stat_val[2];
}

static void build_rank_slide(struct wrapped_ui *u, int cat_idx, lv_obj_t *slide,
			     const char *heading)
{
	const lv_font_t *fs = app.font.s ? app.font.s : &lv_font_montserrat_14;
	lv_obj_t *hdr = ui_label(slide, fs, tr(heading));
	lv_obj_t *empty;

	lv_obj_set_width(hdr, WRAP_INNER_W);
	lv_obj_set_style_text_color(hdr, app.accent, 0);
	lv_obj_set_style_text_align(hdr, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_pos(hdr, 0, 0);

	empty = ui_label(slide, fs, "");
	lv_obj_set_width(empty, WRAP_INNER_W - 16);
	lv_label_set_long_mode(empty, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(empty, ui_color_or(0xa0a0a0, ui_color_muted()), 0);
	lv_obj_align(empty, LV_ALIGN_CENTER, 0, 8);
	u->cat_empty[cat_idx] = empty;

	for (int i = 0; i < WRAPPED_TOP_MAX; i++) {
		int y = 24 + i * 28;
		struct rank_row *r = &u->rows[cat_idx][i];

		r->name = ui_label(slide, fs, "");
		lv_obj_set_width(r->name, 186);
		lv_label_set_long_mode(r->name, LV_LABEL_LONG_MODE_DOTS);
		lv_obj_set_style_text_color(r->name, ui_color_text(), 0);
		lv_obj_set_pos(r->name, 0, y);

		r->count = ui_label(slide, fs, "");
		lv_obj_set_width(r->count, 50);
		lv_obj_set_style_text_align(r->count, LV_TEXT_ALIGN_RIGHT, 0);
		lv_obj_set_style_text_color(r->count, ui_color_or(0xa8a8a8, ui_color_muted()), 0);
		lv_obj_set_pos(r->count, WRAP_INNER_W - 50, y);

		r->bar = lv_bar_create(slide);
		lv_obj_set_size(r->bar, WRAP_INNER_W, 3);
		lv_obj_set_pos(r->bar, 0, y + 20);
		lv_obj_set_clickable(r->bar, false);
		lv_obj_set_style_radius(r->bar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
		lv_obj_set_style_bg_color(r->bar, ui_color_or(0x323232, ui_color_border()), LV_PART_MAIN);
		lv_obj_set_style_bg_opa(r->bar, LV_OPA_40, LV_PART_MAIN);
		lv_obj_set_style_radius(r->bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
		lv_obj_set_style_bg_color(r->bar, app.accent, LV_PART_INDICATOR);
		lv_obj_set_style_bg_opa(r->bar, LV_OPA_COVER, LV_PART_INDICATOR);
	}
}

static void build_vibe_slide(struct wrapped_ui *u, lv_obj_t *slide)
{
	const lv_font_t *fs = app.font.s ? app.font.s : &lv_font_montserrat_14;
	const lv_font_t *fm = app.font.m ? app.font.m : &lv_font_montserrat_16;
	lv_obj_t *hdr = ui_label(slide, fs, tr("Your Vibe"));

	lv_obj_set_width(hdr, WRAP_INNER_W);
	lv_obj_set_style_text_color(hdr, app.accent, 0);
	lv_obj_set_style_text_align(hdr, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_pos(hdr, 0, 0);

	u->vibe_badge = make_box(slide, (WRAP_INNER_W - 176) / 2, 26, 176, 30);
	lv_obj_set_style_radius(u->vibe_badge, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(u->vibe_badge, app.accent, 0);
	lv_obj_set_style_bg_opa(u->vibe_badge, LV_OPA_COVER, 0);
	u->vibe_badge_lbl = ui_label(u->vibe_badge, fm, "");
	lv_obj_set_style_text_color(u->vibe_badge_lbl, ui_color_on_accent(), 0);
	lv_obj_center(u->vibe_badge_lbl);

	u->vibe_desc = ui_label(slide, fs, "");
	lv_obj_set_width(u->vibe_desc, WRAP_INNER_W - 8);
	lv_label_set_long_mode(u->vibe_desc, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_align(u->vibe_desc, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(u->vibe_desc, ui_color_text(), 0);
	lv_obj_set_pos(u->vibe_desc, 4, 66);

	u->vibe_detail = ui_label(slide, fs, "");
	lv_obj_set_width(u->vibe_detail, WRAP_INNER_W - 8);
	lv_label_set_long_mode(u->vibe_detail, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_align(u->vibe_detail, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(u->vibe_detail, ui_color_or(0xa8a8a8, ui_color_muted()), 0);
	lv_obj_set_pos(u->vibe_detail, 4, 106);

	u->vibe_export_note = ui_label(slide, fs, "");
	lv_obj_set_width(u->vibe_export_note, WRAP_INNER_W - 8);
	lv_label_set_long_mode(u->vibe_export_note, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_align(u->vibe_export_note, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(u->vibe_export_note, app.accent, 0);
	lv_obj_set_pos(u->vibe_export_note, 4, 130);
}

static lv_obj_t *create(void *arg)
{
	struct wrapped_ui *u = calloc(1, sizeof(*u));
	const lv_font_t *fs = app.font.s ? app.font.s : &lv_font_montserrat_14;
	const lv_font_t *fm = app.font.m ? app.font.m : &lv_font_montserrat_16;
	lv_obj_t *pill_row, *prev_lbl, *next_lbl, *exp_lbl;
	enum wrapped_period initial = WRAPPED_MONTH;

	(void)arg;
	if (!u)
		return NULL;

	u->scr = ui_screen(tr("Wrapped"), NULL);
	lv_obj_set_user_data(u->scr, u);
	if (ui_theme_is_opensky())
		opensky_sky_create_no_orb(u->scr);
	lv_obj_add_event_cb(u->scr, on_touch, LV_EVENT_PRESSED, u);
	lv_obj_add_event_cb(u->scr, on_touch, LV_EVENT_RELEASED, u);
	lv_obj_add_event_cb(u->scr, on_delete, LV_EVENT_DELETE, u);

	/* Period toggle row: Month | Year | All (216x26 centered at y=58) */
	pill_row = make_box(u->scr, (SCR_W - 216) / 2, 58, 216, 26);
	for (int i = 0; i < 3; i++) {
		lv_obj_t *b = lv_button_create(pill_row);
		lv_obj_t *l = ui_label(b, fs, tr(period_titles[i]));

		lv_obj_set_pos(b, i * 74, 0);
		lv_obj_set_size(b, 68, 26);
		lv_obj_set_ext_click_area(b, 4);
		lv_obj_set_style_pad_all(b, 0, 0);
		lv_obj_center(l);
		lv_obj_add_event_cb(b, on_period, LV_EVENT_CLICKED, u);
		u->period_btn[i] = b;
		u->period_lbl[i] = l;
	}

	/* Centered glass recap card (264x188 at y=92) */
	u->card = make_box(u->scr, WRAP_CARD_X, WRAP_CARD_Y, WRAP_CARD_W, WRAP_CARD_H);
	style_card_container(u->card);

	for (int i = 0; i < WRAP_SLIDES; i++)
		u->slides[i] = make_box(u->card, 12, 12, WRAP_INNER_W, WRAP_CARD_H - 24);

	build_overview_slide(u, u->slides[0]);
	build_rank_slide(u, 0, u->slides[1], "Top Artists");
	build_rank_slide(u, 1, u->slides[2], "Top Albums");
	build_rank_slide(u, 2, u->slides[3], "Top Tracks");
	build_vibe_slide(u, u->slides[4]);

	/* Graceful empty / unset-clock state inside card */
	u->empty_box = make_box(u->card, 12, 12, WRAP_INNER_W, WRAP_CARD_H - 24);
	u->empty_icon = ui_label(u->empty_box, app.font.icon ? app.font.icon : &lv_font_montserrat_28, LV_SYMBOL_AUDIO);
	lv_obj_set_style_text_color(u->empty_icon, app.accent, 0);
	lv_obj_align(u->empty_icon, LV_ALIGN_TOP_MID, 0, 18);

	u->empty_title = ui_label(u->empty_box, fm, "");
	lv_obj_set_width(u->empty_title, WRAP_INNER_W - 12);
	lv_label_set_long_mode(u->empty_title, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_align(u->empty_title, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(u->empty_title, ui_color_text(), 0);
	lv_obj_align(u->empty_title, LV_ALIGN_TOP_MID, 0, 62);

	u->empty_sub = ui_label(u->empty_box, fs, "");
	lv_obj_set_width(u->empty_sub, WRAP_INNER_W - 16);
	lv_label_set_long_mode(u->empty_sub, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_align(u->empty_sub, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(u->empty_sub, ui_color_or(0xa0a0a0, ui_color_muted()), 0);
	lv_obj_align(u->empty_sub, LV_ALIGN_TOP_MID, 0, 96);

	/* Progress dots */
	for (int i = 0; i < WRAP_SLIDES; i++) {
		u->dots[i] = make_box(u->scr, SCR_R, 286, 6, 6);
		lv_obj_set_style_radius(u->dots[i], LV_RADIUS_CIRCLE, 0);
	}

	/* Bottom controls: [<] [Export] [>] (152x34 at y=298) */
	u->nav_bar = make_box(u->scr, (SCR_W - 152) / 2, 298, 152, 34);

	u->btn_prev = lv_button_create(u->nav_bar);
	lv_obj_set_pos(u->btn_prev, 0, 0);
	lv_obj_set_size(u->btn_prev, 34, 34);
	lv_obj_set_ext_click_area(u->btn_prev, 6);
	lv_obj_set_style_pad_all(u->btn_prev, 0, 0);
	prev_lbl = ui_label(u->btn_prev, fs, LV_SYMBOL_LEFT);
	lv_obj_center(prev_lbl);
	style_nav_btn(u->btn_prev, false);
	lv_obj_add_event_cb(u->btn_prev, on_prev, LV_EVENT_CLICKED, u);

	u->btn_export = lv_button_create(u->nav_bar);
	lv_obj_set_pos(u->btn_export, 38, 0);
	lv_obj_set_size(u->btn_export, 76, 34);
	lv_obj_set_ext_click_area(u->btn_export, 4);
	lv_obj_set_style_pad_all(u->btn_export, 0, 0);
	exp_lbl = ui_label(u->btn_export, fs, tr("Export"));
	lv_obj_center(exp_lbl);
	style_nav_btn(u->btn_export, true);
	lv_obj_add_event_cb(u->btn_export, on_export, LV_EVENT_CLICKED, u);

	u->btn_next = lv_button_create(u->nav_bar);
	lv_obj_set_pos(u->btn_next, 118, 0);
	lv_obj_set_size(u->btn_next, 34, 34);
	lv_obj_set_ext_click_area(u->btn_next, 6);
	lv_obj_set_style_pad_all(u->btn_next, 0, 0);
	next_lbl = ui_label(u->btn_next, fs, LV_SYMBOL_RIGHT);
	lv_obj_center(next_lbl);
	style_nav_btn(u->btn_next, false);
	lv_obj_add_event_cb(u->btn_next, on_next, LV_EVENT_CLICKED, u);

	/* If device clock is unset, fall back gracefully to All Time on open. */
	wrapped_aggregate(initial, 0, &u->summary);
	if (u->summary.clock_unset)
		load_period(u, WRAPPED_ALL);
	else
		u->period = initial;
	render(u);
	return u->scr;
}

static void shown(lv_obj_t *scr)
{
	struct wrapped_ui *u = scr ? lv_obj_get_user_data(scr) : NULL;

	if (!u)
		return;
	wrapped_aggregate(u->period, 0, &u->summary);
	render(u);
}

static const char *describe(lv_obj_t *scr, int *level)
{
	struct wrapped_ui *u = scr ? lv_obj_get_user_data(scr) : NULL;

	*level = u ? u->slide + 1 : 0;
	return u ? period_token(u->period) : "";
}

const struct screen_ops scr_wrapped = {
	.name = "wrapped",
	.create = create,
	.shown = shown,
	.describe = describe,
};
