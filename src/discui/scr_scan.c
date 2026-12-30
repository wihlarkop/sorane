#include "cardio.h"
#include "lang.h"
#include "mpdc.h"
#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RING_CY 130
#define RING_SIZE 114
#define RING_W 7
#define RING_R 53
#define ORB_D 10
#define SUN_SIZE 64
#define SUN_DISC 18
#define SUN_RAY 5
#define SUN_R 20
#define BTN_W 132
#define BTN_H 48
#define BTN_Y 278
#define ANIM_MS 90
#define START_TIMEOUT_MS 8000
#define N_RAYS 8

enum scan_phase { SCAN_STARTING, SCAN_RUNNING, SCAN_DONE, SCAN_ERROR };

struct scan_scr {
	lv_obj_t *scr, *title, *ring, *orb, *sun, *rays[N_RAYS], *pct_lbl, *center_lbl;
	lv_obj_t *status_lbl, *detail_lbl, *btn, *btn_lbl;
	lv_timer_t *anim;
	enum scan_phase phase;
	bool rescan;
	bool songs_valid;
	unsigned songs_start, songs_now;
	int pct;
	int step;
	int64_t started_ms;
	char err_title[64], err_detail[160];
};

static struct scan_scr *active;
static bool pending_rescan, pending_err;
static char pending_title[64], pending_detail[160];

/* cos/sin in thousandths for 0..350 deg in 10-deg steps. */
static const int16_t cos_t[36] = {
	1000,  985,  940,  866,  766,  643,  500,  342,  174,
	   0, -174, -342, -500, -643, -766, -866, -940, -985,
       -1000, -985, -940, -866, -766, -643, -500, -342, -174,
	   0,  174,  342,  500,  643,  766,  866,  940,  985,
};

static const int16_t sin_t[36] = {
	   0,  174,  342,  500,  643,  766,  866,  940,  985,
	1000,  985,  940,  866,  766,  643,  500,  342,  174,
	   0, -174, -342, -500, -643, -766, -866, -940, -985,
       -1000, -985, -940, -866, -766, -643, -500, -342, -174,
};

static void pos_orb_deg(struct scan_scr *s, int deg)
{
	int i = ((deg % 360) + 360) % 360 / 10;

	lv_obj_set_pos(s->orb, SCR_W / 2 + (cos_t[i] * RING_R) / 1000 - ORB_D / 2,
		       RING_CY + (sin_t[i] * RING_R) / 1000 - ORB_D / 2);
}

static void pos_sun_deg(struct scan_scr *s, int deg)
{
	int cx = SUN_SIZE / 2, cy = SUN_SIZE / 2;

	for (int k = 0; k < N_RAYS; k++) {
		int a = (deg + k * 45) % 360;
		int i = ((a % 360) + 360) % 360 / 10;
		lv_obj_set_pos(s->rays[k], cx + (cos_t[i] * SUN_R) / 1000 - SUN_RAY / 2,
			       cy + (sin_t[i] * SUN_R) / 1000 - SUN_RAY / 2);
	}
}

static bool running(const struct scan_scr *s)
{
	return s->phase == SCAN_STARTING || s->phase == SCAN_RUNNING;
}

static void sync_anim(struct scan_scr *s)
{
	bool want = s && s->anim && running(s) && app.sys.screen_on && lv_screen_active() == s->scr;

	if (!s || !s->anim)
		return;
	if (want)
		lv_timer_resume(s->anim);
	else
		lv_timer_pause(s->anim);
}

static void poll_stats(struct scan_scr *s)
{
	unsigned songs = 0, albums = 0, artists = 0;
	unsigned long upd = 0, play = 0;

	if (!app.mpd.connected)
		return;
	if (mpdc_stats(&songs, &albums, &artists, &upd, &play)) {
		s->songs_now = songs;
		s->songs_valid = true;
	}
}

static void render_detail_running(struct scan_scr *s, char *out, size_t len)
{
	if (s->songs_valid && s->songs_now > 0) {
		if (s->songs_now > s->songs_start && s->songs_start > 0) {
			unsigned added = s->songs_now - s->songs_start;
			snprintf(out, len, tr("%u song%s (+%u new)"), s->songs_now, s->songs_now == 1 ? "" : "s", added);
		} else if (s->songs_start == 0) {
			snprintf(out, len, tr("%u song%s found"), s->songs_now, s->songs_now == 1 ? "" : "s");
		} else {
			snprintf(out, len, tr("%u song%s"), s->songs_now, s->songs_now == 1 ? "" : "s");
		}
		return;
	}
	snprintf(out, len, "%s", tr(s->rescan ? "Re-reading all music files" : "Checking SD card for changes"));
}

static void render_detail_done(struct scan_scr *s, char *out, size_t len)
{
	if (!s->songs_valid) {
		snprintf(out, len, "%s", tr("Library updated"));
		return;
	}
	if (!s->songs_now) {
		snprintf(out, len, "%s", tr("No songs found"));
		return;
	}
	if (s->songs_now > s->songs_start && s->songs_start > 0) {
		unsigned added = s->songs_now - s->songs_start;
		snprintf(out, len, tr("%u song%s total · +%u new"), s->songs_now, s->songs_now == 1 ? "" : "s", added);
	} else {
		snprintf(out, len, tr("%u song%s total"), s->songs_now, s->songs_now == 1 ? "" : "s");
	}
}

static void render(struct scan_scr *s)
{
	char detail[160];
	lv_color_t c;

	if (s->phase == SCAN_DONE) {
		c = ui_color_ok();
		lv_label_set_text(s->title, tr("Scan"));
		lv_obj_set_style_arc_color(s->ring, c, LV_PART_MAIN);
		lv_obj_set_style_arc_opa(s->ring, LV_OPA_30, LV_PART_MAIN);
		lv_obj_set_style_arc_color(s->ring, c, LV_PART_INDICATOR);
		lv_arc_set_rotation(s->ring, 270);
		lv_arc_set_value(s->ring, 100);
		lv_obj_set_hidden(s->orb, true);
		lv_obj_set_hidden(s->sun, true);
		lv_obj_set_hidden(s->pct_lbl, true);
		lv_obj_set_hidden(s->center_lbl, false);
		lv_label_set_text(s->center_lbl, LV_SYMBOL_OK);
		lv_obj_set_style_text_font(s->center_lbl, app.font.icon_big, 0);
		lv_obj_set_style_text_color(s->center_lbl, c, 0);
		lv_label_set_text(s->status_lbl, tr("Done"));
		lv_obj_set_style_text_color(s->status_lbl, c, 0);
		render_detail_done(s, detail, sizeof(detail));
		lv_label_set_text(s->detail_lbl, detail);
		lv_label_set_text(s->btn_lbl, tr("OK"));
	} else if (s->phase == SCAN_ERROR) {
		c = ui_color_danger();
		lv_label_set_text(s->title, tr("Scan"));
		lv_obj_set_style_arc_color(s->ring, c, LV_PART_MAIN);
		lv_obj_set_style_arc_opa(s->ring, LV_OPA_30, LV_PART_MAIN);
		lv_obj_set_style_arc_color(s->ring, c, LV_PART_INDICATOR);
		lv_arc_set_rotation(s->ring, 270);
		lv_arc_set_value(s->ring, 100);
		lv_obj_set_hidden(s->orb, true);
		lv_obj_set_hidden(s->sun, true);
		lv_obj_set_hidden(s->pct_lbl, true);
		lv_obj_set_hidden(s->center_lbl, false);
		lv_label_set_text(s->center_lbl, "!");
		lv_obj_set_style_text_font(s->center_lbl, app.font.big, 0);
		lv_obj_set_style_text_color(s->center_lbl, c, 0);
		lv_label_set_text(s->status_lbl, tr(s->err_title[0] ? s->err_title : "Scan failed"));
		lv_obj_set_style_text_color(s->status_lbl, c, 0);
		lv_label_set_text(s->detail_lbl, tr(s->err_detail[0] ? s->err_detail : "Could not start the scan."));
		lv_label_set_text(s->btn_lbl, tr("Close"));
	} else {
		bool show_pct = s->pct >= 0;
		c = ui_color_accent();
		lv_label_set_text(s->title, tr(s->rescan ? "Rescanning" : "Scanning"));
		lv_obj_set_style_arc_color(s->ring, c, LV_PART_MAIN);
		lv_obj_set_style_arc_opa(s->ring, LV_OPA_20, LV_PART_MAIN);
		lv_obj_set_style_arc_color(s->ring, c, LV_PART_INDICATOR);
		lv_obj_set_hidden(s->orb, false);
		lv_obj_set_hidden(s->center_lbl, true);
		lv_obj_set_hidden(s->pct_lbl, !show_pct);
		lv_obj_set_hidden(s->sun, show_pct);
		if (show_pct) {
			lv_arc_set_rotation(s->ring, 270);
			lv_arc_set_value(s->ring, s->pct);
			lv_label_set_text_fmt(s->pct_lbl, "%d%%", s->pct);
			pos_orb_deg(s, s->step * 10);
		} else {
			int rot = s->step * 10;
			lv_arc_set_rotation(s->ring, rot);
			lv_arc_set_value(s->ring, 26);
			pos_orb_deg(s, rot + 94);
			pos_sun_deg(s, rot);
		}
		lv_label_set_text(s->status_lbl, tr(s->rescan ? "Rescanning…" : "Scanning…"));
		lv_obj_set_style_text_color(s->status_lbl, ui_color_text(), 0);
		render_detail_running(s, detail, sizeof(detail));
		lv_label_set_text(s->detail_lbl, detail);
		lv_label_set_text(s->btn_lbl, tr("Hide"));
	}
	sync_anim(s);
}

static void fail(struct scan_scr *s, const char *title, const char *detail)
{
	s->phase = SCAN_ERROR;
	snprintf(s->err_title, sizeof(s->err_title), "%s", title);
	snprintf(s->err_detail, sizeof(s->err_detail), "%s", detail);
	render(s);
}

static void finish_done(struct scan_scr *s)
{
	poll_stats(s);
	s->phase = SCAN_DONE;
	s->pct = 100;
	render(s);
}

static void anim_tick(lv_timer_t *t)
{
	struct scan_scr *s = lv_timer_get_user_data(t);

	if (!running(s) || !app.sys.screen_on || lv_screen_active() != s->scr) {
		sync_anim(s);
		return;
	}
	s->step = (s->step + 1) % 36;
	if (s->pct >= 0) {
		pos_orb_deg(s, s->step * 10);
	} else {
		int rot = s->step * 10;
		lv_arc_set_rotation(s->ring, rot);
		pos_orb_deg(s, rot + 94);
		pos_sun_deg(s, rot);
	}
}

static void on_event(uint32_t evs, void *ctx)
{
	struct scan_scr *s = ctx;

	if (evs & EV_SYS)
		sync_anim(s);
	if (!running(s))
		return;
	if (!card_present()) {
		fail(s, "No SD card", "Insert an SD card to scan your music.");
		return;
	}
	if (!app.mpd.connected) {
		fail(s, "Scan failed", "Music service is not running.");
		return;
	}
	if (s->phase == SCAN_STARTING) {
		if (app.mpd.updating)
			s->phase = SCAN_RUNNING;
		else if (evs & (EV_UPDATE | EV_DB)) {
			finish_done(s);
			return;
		} else if (mono_ms() - s->started_ms > START_TIMEOUT_MS) {
			fail(s, "Scan failed", "Could not start the scan.");
			return;
		}
	} else if (s->phase == SCAN_RUNNING && !app.mpd.updating) {
		finish_done(s);
		return;
	}
	if (evs & (EV_SECOND | EV_UPDATE | EV_DB)) {
		if (s->phase == SCAN_RUNNING)
			s->pct = scan_percent();
		poll_stats(s);
		render(s);
	}
}

static void on_scr_life(lv_event_t *e)
{
	struct scan_scr *s = lv_event_get_user_data(e);

	if (lv_event_get_code(e) == LV_EVENT_SCREEN_UNLOADED) {
		if (s->anim)
			lv_timer_pause(s->anim);
	} else {
		sync_anim(s);
	}
}

static void on_btn(lv_event_t *e)
{
	(void)e;
	nav_back();
}

static void on_delete(lv_event_t *e)
{
	struct scan_scr *s = lv_event_get_user_data(e);

	if (active == s)
		active = NULL;
	if (s->anim)
		lv_timer_delete(s->anim);
	free(s);
}

static lv_obj_t *create(void *arg)
{
	struct scan_scr *s = calloc(1, sizeof(*s));
	lv_obj_t *disc;

	(void)arg;
	if (!s)
		return NULL;
	active = s;
	s->rescan = pending_rescan;
	s->pct = -1;
	s->started_ms = mono_ms();
	s->scr = ui_screen(tr(s->rescan ? "Rescanning" : "Scanning"), &s->title);
	lv_obj_align(s->title, LV_ALIGN_TOP_MID, 0, HEADER_Y + 8);
	lv_obj_set_user_data(s->scr, s);
	if (ui_theme_is_opensky())
		opensky_sky_create_no_orb(s->scr);

	s->ring = lv_arc_create(s->scr);
	lv_obj_set_size(s->ring, RING_SIZE, RING_SIZE);
	lv_obj_set_pos(s->ring, SCR_W / 2 - RING_SIZE / 2, RING_CY - RING_SIZE / 2);
	lv_arc_set_bg_angles(s->ring, 0, 360);
	lv_arc_set_range(s->ring, 0, 100);
	lv_obj_set_style_arc_width(s->ring, RING_W, LV_PART_MAIN);
	lv_obj_set_style_arc_width(s->ring, RING_W, LV_PART_INDICATOR);
	lv_obj_set_style_arc_rounded(s->ring, true, LV_PART_INDICATOR);
	lv_obj_remove_style(s->ring, NULL, LV_PART_KNOB);
	lv_obj_set_clickable(s->ring, false);

	s->orb = lv_obj_create(s->scr);
	lv_obj_remove_style_all(s->orb);
	lv_obj_set_size(s->orb, ORB_D, ORB_D);
	lv_obj_set_style_radius(s->orb, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(s->orb, ui_color_accent(), 0);
	lv_obj_set_style_bg_opa(s->orb, LV_OPA_COVER, 0);
	lv_obj_set_clickable(s->orb, false);

	s->sun = lv_obj_create(s->scr);
	lv_obj_remove_style_all(s->sun);
	lv_obj_set_size(s->sun, SUN_SIZE, SUN_SIZE);
	lv_obj_set_pos(s->sun, SCR_W / 2 - SUN_SIZE / 2, RING_CY - SUN_SIZE / 2);
	lv_obj_set_clickable(s->sun, false);
	lv_obj_set_scrollable(s->sun, false);
	disc = lv_obj_create(s->sun);
	lv_obj_remove_style_all(disc);
	lv_obj_set_size(disc, SUN_DISC, SUN_DISC);
	lv_obj_set_style_radius(disc, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(disc, ui_color_accent(), 0);
	lv_obj_set_style_bg_opa(disc, LV_OPA_COVER, 0);
	lv_obj_center(disc);
	for (int i = 0; i < N_RAYS; i++) {
		lv_obj_t *r = lv_obj_create(s->sun);
		lv_obj_remove_style_all(r);
		lv_obj_set_size(r, SUN_RAY, SUN_RAY);
		lv_obj_set_style_radius(r, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_color(r, ui_color_accent(), 0);
		lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
		s->rays[i] = r;
	}

	s->pct_lbl = ui_label(s->scr, &lv_font_montserrat_24, "");
	lv_obj_set_style_text_color(s->pct_lbl, ui_color_text(), 0);
	lv_obj_set_style_text_align(s->pct_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_width(s->pct_lbl, 84);
	lv_obj_align(s->pct_lbl, LV_ALIGN_TOP_MID, 0, RING_CY - lv_font_get_line_height(&lv_font_montserrat_24) / 2);

	s->center_lbl = ui_label(s->scr, app.font.icon_big, "");
	lv_obj_set_style_text_align(s->center_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_size(s->center_lbl, 72, 52);
	lv_obj_align(s->center_lbl, LV_ALIGN_TOP_MID, 0, RING_CY - 26);

	s->status_lbl = ui_label(s->scr, app.font.l, "");
	lv_obj_set_width(s->status_lbl, 260);
	lv_label_set_long_mode(s->status_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_align(s->status_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(s->status_lbl, ui_color_text(), 0);
	lv_obj_align(s->status_lbl, LV_ALIGN_TOP_MID, 0, 195);

	s->detail_lbl = ui_label(s->scr, app.font.s, "");
	lv_obj_set_width(s->detail_lbl, 236);
	lv_label_set_long_mode(s->detail_lbl, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_align(s->detail_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(s->detail_lbl, ui_color_muted(), 0);
	lv_obj_align(s->detail_lbl, LV_ALIGN_TOP_MID, 0, 225);

	s->btn = ui_text_button(s->scr, "Hide", on_btn, s);
	lv_obj_set_size(s->btn, BTN_W, BTN_H);
	lv_obj_set_style_radius(s->btn, BTN_H / 2, 0);
	lv_obj_set_style_bg_color(s->btn, ui_color_accent(), 0);
	lv_obj_set_style_text_color(lv_obj_get_child(s->btn, 0), ui_color_on_accent(), 0);
	lv_obj_align(s->btn, LV_ALIGN_TOP_MID, 0, BTN_Y);
	s->btn_lbl = lv_obj_get_child(s->btn, 0);

	s->anim = lv_timer_create(anim_tick, ANIM_MS, s);
	lv_timer_pause(s->anim);

	if (pending_err) {
		pending_err = false;
		s->phase = SCAN_ERROR;
		snprintf(s->err_title, sizeof(s->err_title), "%s", pending_title);
		snprintf(s->err_detail, sizeof(s->err_detail), "%s", pending_detail);
	} else {
		poll_stats(s);
		s->songs_start = s->songs_now;
		if (app.mpd.updating) {
			s->phase = SCAN_RUNNING;
			s->pct = scan_percent();
		} else {
			s->phase = SCAN_STARTING;
		}
	}

	render(s);
	app_listen(s->scr, EV_UPDATE | EV_DB | EV_STATUS | EV_MOUNT | EV_SECOND | EV_SYS, on_event, s);
	lv_obj_add_event_cb(s->scr, on_scr_life, LV_EVENT_SCREEN_LOADED, s);
	lv_obj_add_event_cb(s->scr, on_scr_life, LV_EVENT_SCREEN_UNLOADED, s);
	lv_obj_add_event_cb(s->scr, on_delete, LV_EVENT_DELETE, s);
	return s->scr;
}

static void shown(lv_obj_t *scr)
{
	struct scan_scr *s = lv_obj_get_user_data(scr);

	sync_anim(s);
}

static bool back(lv_obj_t *scr)
{
	struct scan_scr *s = lv_obj_get_user_data(scr);

	if (running(s))
		ui_toast("Scanning in background");
	return false;
}

const struct screen_ops scr_scan = { .name = "scan", .create = create, .back = back, .shown = shown };

void scan_open(bool rescan)
{
	if (nav_top() == &scr_scan)
		return;
	pending_rescan = rescan;
	pending_err = false;
	pending_title[0] = pending_detail[0] = 0;

	if (!card_present()) {
		pending_err = true;
		snprintf(pending_title, sizeof(pending_title), "No SD card");
		snprintf(pending_detail, sizeof(pending_detail), "Insert an SD card to scan your music.");
	} else if (!app.mpd.connected) {
		pending_err = true;
		snprintf(pending_title, sizeof(pending_title), "Scan failed");
		snprintf(pending_detail, sizeof(pending_detail), "Music service is not running.");
	} else if (!app.mpd.updating) {
		if (!app.sys.connected) {
			pending_err = true;
			snprintf(pending_title, sizeof(pending_title), "Scan failed");
			snprintf(pending_detail, sizeof(pending_detail), "System service is not running.");
		} else if (!sysc_send(rescan ? "library rescan" : "library scan")) {
			pending_err = true;
			snprintf(pending_title, sizeof(pending_title), "Scan failed");
			snprintf(pending_detail, sizeof(pending_detail), "System service is not running.");
		}
	}
	nav_push(&scr_scan, NULL);
}

bool scan_handle_error(const char *msg)
{
	if (!active || active->phase != SCAN_STARTING)
		return false;
	if (!card_present())
		fail(active, "No SD card", "Insert an SD card to scan your music.");
	else if (!app.mpd.connected)
		fail(active, "Scan failed", "Music service is not running.");
	else if (msg && strstr(msg, "music card"))
		fail(active, "No SD card", "Insert an SD card to scan your music.");
	else
		fail(active, "Scan failed", msg && msg[0] ? msg : "Could not start the scan.");
	return true;
}
