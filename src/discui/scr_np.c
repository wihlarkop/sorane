#include "mpdc.h"
#include "ui.h"
#include "lang.h"
#include "chrono_minimal.h"
#include "vinyl_deck.h"

#include <disc/lyrics.h>
#include <disc/settings.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void opensky_np_refresh_fav(lv_obj_t *scr);

#define RING 350
#define COVER 172
#define VINYL 180
#define LABEL 86
#define SRC 360
#define SCRUB_MS_PER_TURN 60000

struct np {
	lv_obj_t *scr, *ring, *time, *fmt, *box, *img, *disc, *title, *artist, *play_lbl, *seek_lbl, *heart, *heart_lbl;
	lv_timer_t *anim;
	int angle, mode;
	bool scrub;
	unsigned scrub_start, scrub_target;
	float scrub_last, scrub_acc;
};

enum { CM_NONE, CM_STATIC, CM_ROTATING, CM_VINYL };

static unsigned total_ms(void)
{
	return app.mpd.total_ms ? app.mpd.total_ms : app.mpd.cur.duration_ms;
}

static void update_time(struct np *n)
{
	char a[16], b[16];
	unsigned e = mpd_elapsed_now(), t = total_ms();

	if (n->scrub)
		return;
	if (app.mpd.state == PS_STOP || app.mpd.state == PS_UNKNOWN) {
		lv_label_set_text(n->time, "");
		lv_arc_set_value(n->ring, 0);
		return;
	}
	lv_label_set_text_fmt(n->time, "%s / %s", fmt_time(a, sizeof(a), e), t ? fmt_time(b, sizeof(b), t) : "--:--");
	lv_arc_set_value(n->ring, t ? (int)((uint64_t)e * 1000 / t) : 0);
}

static const char *rate_bits(char *buf, size_t len)
{
	unsigned b = app.mpd.bits;
	int n = snprintf(buf, len, "%u.%u kHz", app.mpd.rate / 1000, app.mpd.rate % 1000 / 100);

	if (b == MPD_SAMPLE_FORMAT_FLOAT)
		snprintf(buf + n, len - n, " / float");
	else if (b && b <= 32)
		snprintf(buf + n, len - n, " / %u bit", b);
	return buf;
}

static void update_format(struct np *n)
{
	const char *uri = app.mpd.cur.uri, *dot = strrchr(uri, '.');
	char ext[8] = "", rb[48];

	if (dot && strlen(dot) < sizeof(ext))
		for (int i = 0; dot[i + 1]; i++)
			ext[i] = (char)(dot[i + 1] >= 'a' && dot[i + 1] <= 'z' ? dot[i + 1] - 32 : dot[i + 1]), ext[i + 1] = 0;
	if (!app.mpd.rate) {
		lv_label_set_text(n->fmt, ext);
		return;
	}
	lv_label_set_text_fmt(n->fmt, "%s  %s  %s", ext, rate_bits(rb, sizeof(rb)), ui_out_symbol());
}

static bool animate(struct np *n)
{
	char key[48];

	snprintf(key, sizeof(key), "power.%s.anim", app.sys.profile[0] ? app.sys.profile : "balanced");
	return !n->scrub && (n->mode == CM_ROTATING || n->mode == CM_VINYL) && app.mpd.state == PS_PLAY && app.sys.screen_on &&
	       lv_screen_active() == n->scr && !ui_modal_active() && set_get_bool(key);
}

static void anim_cb(lv_timer_t *t)
{
	struct np *n = lv_timer_get_user_data(t);
	int fps = set_get_int("ui.anim_fps");
	int per_s = n->mode == CM_VINYL ? 2000 : 300;

	if (!animate(n))
		return;
	n->angle = (n->angle + per_s / (fps > 0 ? fps : 10)) % 3600;
	lv_image_set_rotation(n->img, n->angle);
}

static void update_anim(struct np *n)
{
	int fps = set_get_int("ui.anim_fps");

	if (animate(n)) {
		if (!n->anim)
			n->anim = lv_timer_create(anim_cb, 1000 / (fps > 0 ? fps : 10), n);
	} else if (n->anim) {
		lv_timer_delete(n->anim);
		n->anim = NULL;
	}
}

static void update_cover(struct np *n)
{
	const lv_image_dsc_t *c = cover_current();
	int size = n->mode == CM_VINYL ? LABEL : COVER;

	if (n->mode == CM_NONE)
		return;
	if (!c)
		c = n->mode == CM_VINYL ? vinyl_label() : cover_placeholder();
	lv_image_set_src(n->img, c);
	lv_image_set_pivot(n->img, c->header.w / 2, c->header.h / 2);
	lv_image_set_scale(n->img, 256 * size / (c->header.w ? c->header.w : SRC));
	lv_obj_center(n->img);
}

static void layout_mode(struct np *n)
{
	n->mode = set_get_enum("ui.cover_mode");
	lv_obj_set_hidden(n->box, n->mode == CM_NONE);
	lv_obj_set_hidden(n->disc, n->mode != CM_VINYL);
	if (n->mode == CM_VINYL) {
		lv_obj_set_size(n->box, LABEL, LABEL);
		lv_obj_set_style_radius(n->box, LV_RADIUS_CIRCLE, 0);
		lv_image_set_src(n->disc, vinyl_disc());
		lv_image_set_scale(n->disc, 256 * VINYL / vinyl_disc()->header.w);
	} else {
		lv_obj_set_size(n->box, COVER, COVER);
		lv_obj_set_style_radius(n->box, n->mode == CM_STATIC ? 14 : LV_RADIUS_CIRCLE, 0);
	}
	lv_obj_align(n->box, LV_ALIGN_CENTER, 0, -22);
	lv_obj_align(n->disc, LV_ALIGN_CENTER, 0, -22);
	lv_obj_set_width(n->title, n->mode == CM_NONE ? 200 : 250);
	lv_obj_set_width(n->artist, n->mode == CM_NONE ? 200 : 240);
	lv_obj_align(n->title, LV_ALIGN_CENTER, 0, n->mode == CM_NONE ? -30 : 72);
	lv_obj_align(n->artist, LV_ALIGN_CENTER, 0, n->mode == CM_NONE ? 4 : 98);
	n->angle = 0;
	lv_image_set_rotation(n->img, 0);
	update_cover(n);
}

static void update_heart(struct np *n)
{
	const char *uri = app.mpd.cur.uri;
	bool on = uri[0] && favs_has(uri);

	lv_obj_set_hidden(n->heart, !uri[0]);
	lv_label_set_text(n->heart_lbl, on ? "♥" : "♡");
	lv_obj_set_style_text_color(n->heart_lbl, on ? app.accent : ui_color_or(0x8a8a8a, ui_color_muted()), 0);
}

static void heart_click(lv_event_t *e)
{
	if (app.mpd.cur.uri[0])
		favs_toggle(app.mpd.cur.uri);
	update_heart(lv_event_get_user_data(e));
}

static void update_marquee(struct np *n)
{
	lv_label_long_mode_t marquee = ui_marquee_mode(app.mpd.cur.uri[0] != 0);

	if (lv_label_get_long_mode(n->title) != marquee) {
		lv_label_set_long_mode(n->title, marquee);
		lv_label_set_long_mode(n->artist, marquee);
	}
}

static void update_song(struct np *n)
{
	char line[600];
	const struct song *s = &app.mpd.cur;

	update_heart(n);
	update_marquee(n);
	if (!s->uri[0]) {
		lv_label_set_text(n->title, tr(app.mpd.connected ? "Nothing playing" : "Music service starting…"));
		lv_label_set_text(n->artist, "");
		return;
	}
	if (strcmp(lv_label_get_text(n->title), s->title))
		lv_label_set_text(n->title, s->title);
	snprintf(line, sizeof(line), "%s%s%s", s->artist, s->artist[0] && s->album[0] ? " — " : "", s->album);
	lv_label_set_text(n->artist, line);
}

static void update_state(struct np *n)
{
	lv_label_set_text(n->play_lbl, app.mpd.state == PS_PLAY ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
	update_marquee(n);
	update_time(n);
	update_format(n);
	update_anim(n);
}

static void scrub_end(struct np *n, bool commit)
{
	if (!n->scrub)
		return;
	n->scrub = false;
	if (commit)
		mpdc_seek_ms(n->scrub_target);
	lv_image_set_rotation(n->img, n->angle);
	lv_obj_set_hidden(n->seek_lbl, true);
	update_state(n);
}

static void on_event(uint32_t evs, void *ctx)
{
	struct np *n = ctx;

	if (evs & EV_SETTINGS)
		layout_mode(n);
	if (evs & EV_SONG) {
		scrub_end(n, false);
		update_song(n);
	}
	if (evs & EV_COVER)
		update_cover(n);
	if (evs & (EV_STATUS | EV_SYS | EV_SETTINGS | EV_VOLUME)) {
		if (n->scrub && (!total_ms() || app.mpd.state == PS_STOP || app.mpd.state == PS_UNKNOWN))
			scrub_end(n, false);
		update_state(n);
	}
	if (evs & EV_SECOND)
		update_time(n);
}

static void on_ctl(lv_event_t *e)
{
	switch ((int)(intptr_t)lv_event_get_user_data(e)) {
	case 0:
		mpdc_prev();
		break;
	case 1:
		mpdc_toggle();
		break;
	case 2:
		mpdc_next();
		break;
	}
}

static float touch_angle(struct np *n)
{
	lv_point_t p;
	lv_area_t a;

	lv_indev_get_point(lv_indev_active(), &p);
	lv_obj_get_coords(n->box, &a);
	return atan2f(p.y - (a.y1 + a.y2) / 2.0f, p.x - (a.x1 + a.x2) / 2.0f);
}

static void scrub(lv_event_t *e)
{
	struct np *n = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	char a[16], b[24];

	if (code == LV_EVENT_LONG_PRESSED) {
		if (!total_ms() || app.mpd.state == PS_STOP || app.mpd.state == PS_UNKNOWN)
			return;
		n->scrub = true;
		n->scrub_last = touch_angle(n);
		n->scrub_acc = 0;
		n->scrub_start = n->scrub_target = mpd_elapsed_now();
		lv_label_set_text(n->seek_lbl, fmt_time(a, sizeof(a), n->scrub_target));
		lv_obj_set_hidden(n->seek_lbl, false);
		update_anim(n);
		return;
	}
	if (!n->scrub)
		return;
	if (code == LV_EVENT_PRESSING) {
		unsigned dur = total_ms();
		if (!dur || app.mpd.state == PS_STOP || app.mpd.state == PS_UNKNOWN) {
			scrub_end(n, false);
			return;
		}
		float ang = touch_angle(n), d = ang - n->scrub_last;
		int64_t t;
		if (d > (float)M_PI)
			d -= 2 * (float)M_PI;
		else if (d < -(float)M_PI)
			d += 2 * (float)M_PI;
		n->scrub_last = ang;
		n->scrub_acc += d;
		t = (int64_t)n->scrub_start + (int64_t)(n->scrub_acc / (2 * (float)M_PI) * SCRUB_MS_PER_TURN);
		if (t < 0)
			t = 0;
		if (t > (int64_t)dur - 1000)
			t = dur > 1000 ? dur - 1000 : 0;
		n->scrub_target = (unsigned)t;
		lv_image_set_rotation(n->img, n->angle + (int)(n->scrub_acc * 1800 / (float)M_PI));
		lv_label_set_text(n->seek_lbl, fmt_time(a, sizeof(a), n->scrub_target));
		unsigned delta = n->scrub_target > n->scrub_start ? n->scrub_target - n->scrub_start : n->scrub_start - n->scrub_target;
		snprintf(b, sizeof(b), "%s%s", n->scrub_target >= n->scrub_start ? ">> +" : "<< -", fmt_time(a, sizeof(a), delta));
		lv_label_set_text(n->time, b);
		lv_arc_set_value(n->ring, (int)((uint64_t)n->scrub_target * 1000 / dur));
	} else if (code == LV_EVENT_RELEASED) {
		scrub_end(n, true);
	} else if (code == LV_EVENT_PRESS_LOST) {
		scrub_end(n, false);
	}
}

static void cover_click(lv_event_t *e)
{
	(void)e;
	if (cover_current() || lyrics_current() || lyrics_pending())
		coverview_open(-1);
}

static const char *const orders[] = { "seq", "random", "noloop", "single", "once" };
static const char *const order_labels[] = { "Sequential", "Shuffle", "Sequential, no loop", "Repeat one", "Single track" };

static void order_picked(int idx, void *ctx)
{
	(void)ctx;
	mpdc_set_order(orders[idx]);
}

static const char *const cover_modes[] = { "none", "static", "rotating", "vinyl" };
static const char *const cover_labels[] = { "None", "Static", "Rotating", "Vinyl" };

static void cover_picked(int idx, void *ctx)
{
	(void)ctx;
	sysc_set("ui.cover_mode", cover_modes[idx]);
}

static const int sleep_mins[] = { 0, 15, 30, 45, 60, 90, 120 };

static void sleep_picked(int idx, void *ctx)
{
	(void)ctx;
	sysc_send("sleep %d", sleep_mins[idx]);
}

static void info_line(char *buf, size_t len, const char *label, const char *val)
{
	size_t n = strlen(buf);

	if (val[0] && n < len)
		snprintf(buf + n, len - n, tr("%s: %s\n"), tr(label), val);
}

static void song_info(void)
{
	const struct song *s = &app.mpd.cur;
	const struct lyr_found *l = lyrics_current();
	char buf[3200] = "", d[16], lyr[400], out[96], fmt[96] = "", rb[48], ch[24], kbps[16] = "";

	if (app.sys.out == OUT_USB)
		snprintf(out, sizeof(out), tr("USB DAC (%s)"), app.sys.usb_name);
	else
		snprintf(out, sizeof(out), "%s", app.sys.out == OUT_BT ? "Bluetooth" : "DAC");
	if (l)
		snprintf(lyr, sizeof(lyr), tr("%s, %s, %s, %d lines%s%s"), tr(l->l.synced ? "synced" : "plain"), l->src, l->cs,
			 l->l.n, l->file[0] ? "\n" : "", l->file);
	else
		snprintf(lyr, sizeof(lyr), "%s", tr(lyrics_pending() ? "looking…" : "none"));
	if (app.mpd.channels > 2)
		snprintf(ch, sizeof(ch), tr(", %u channels"), app.mpd.channels);
	else
		snprintf(ch, sizeof(ch), "%s", tr(app.mpd.channels == 1 ? ", mono" : app.mpd.channels == 2 ? ", stereo" : ""));
	if (app.mpd.rate)
		snprintf(fmt, sizeof(fmt), "%s%s", rate_bits(rb, sizeof(rb)), ch);
	if (app.mpd.kbps)
		snprintf(kbps, sizeof(kbps), "%u kbps", app.mpd.kbps);
	info_line(buf, sizeof(buf), "Title", s->title);
	info_line(buf, sizeof(buf), "Artist", s->artist);
	info_line(buf, sizeof(buf), "Album", s->album);
	info_line(buf, sizeof(buf), "Album artist", s->albumartist);
	info_line(buf, sizeof(buf), "Date", s->date);
	info_line(buf, sizeof(buf), "Genre", s->genre);
	info_line(buf, sizeof(buf), "Track", s->track);
	info_line(buf, sizeof(buf), "Disc", s->disc);
	info_line(buf, sizeof(buf), "Length", fmt_time(d, sizeof(d), total_ms()));
	info_line(buf, sizeof(buf), "Format", fmt);
	info_line(buf, sizeof(buf), "Bitrate", kbps);
	info_line(buf, sizeof(buf), "Output", out);
	info_line(buf, sizeof(buf), "Lyrics", lyr);
	snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf), "\n%s", s->uri);
	ui_info(tr("Song info"), buf);
}

static void add_to_playlist(void)
{
	char *u = app.mpd.cur.uri;

	if (!u[0] || !strncmp(u, "file://", 7) || u[0] == '/') {
		ui_toast("Song not in library yet");
		return;
	}
	playlist_add_uris(&u, 1, "");
}

static void menu_picked(int idx, void *ctx)
{
	const char *const sleep_labels[] = { "Off", "15 min", "30 min", "45 min", "1 hour", "1.5 hours", "2 hours" };
	const char *labels[7];
	int cur = 0;

	(void)ctx;
	switch (idx) {
	case 0:
		for (int i = 0; i < 5; i++)
			if (!strcmp(orders[i], mpdc_order()))
				cur = i;
		for (int i = 0; i < 5; i++) labels[i] = tr(order_labels[i]);
		ui_pick(tr("Play order"), labels, 5, cur, order_picked, NULL);
		break;
	case 1:
		nav_push(&scr_queue, NULL);
		break;
	case 2:
		add_to_playlist();
		break;
	case 3:
		folders_open_uri(app.mpd.cur.uri);
		break;
	case 4:
		if (lyrics_current() || lyrics_pending())
			coverview_open(1);
		else
			ui_toast("No lyrics for this song");
		break;
	case 5:
		if (ui_theme_is_opensky())
			coverview_open(0);
		else
			song_info();
		break;
	case 6:
		for (int i = 0; i < 4; i++) labels[i] = tr(cover_labels[i]);
		ui_pick(tr("Cover"), labels, 4, set_get_enum("ui.cover_mode"), cover_picked, NULL);
		break;
	case 7:
		for (int i = 0; i < 7; i++) labels[i] = tr(sleep_labels[i]);
		ui_pick(tr("Sleep timer"), labels, 7, -1, sleep_picked, NULL);
		break;
	case 8:
		if (app.mpd.cur.uri[0])
			favs_toggle(app.mpd.cur.uri);
		if (nav_top() == &scr_np) {
			if (ui_theme_current()->np_fav_changed)
				ui_theme_current()->np_fav_changed(lv_screen_active());
			else if (ui_theme_is_opensky())
				opensky_np_refresh_fav(lv_screen_active());
			else
				update_heart(lv_obj_get_user_data(lv_screen_active()));
		}
		break;
	case 9:
		nav_push(&scr_beam, NULL);
		break;
	case 10:
		nav_push(&scr_booklet, NULL);
		break;
	}
}

static void open_menu(lv_event_t *e)
{
	const char *items[] = { "Play order", "Queue", "Add to playlist…", "Go to folder", "Lyrics", "Song info",
			"Cover style", "Sleep timer", favs_label(app.mpd.cur.uri), "Beam to speaker", "Booklet" };
	(void)e;
	for (int i = 0; i < 11; i++)
		items[i] = tr(items[i]);
	ui_menu(tr("Now playing"), items, 11, menu_picked, NULL);
}

static void open_queue(lv_event_t *e)
{
	(void)e;
	nav_push(&scr_queue, NULL);
}

static void opensky_menu_picked(int idx, void *ctx)
{
	menu_picked(idx >= 1 ? idx + 1 : idx, ctx);
}

void opensky_np_menu(lv_event_t *e)
{
	const char *items[] = { "Play order", "Add to playlist…", "Go to folder", "Lyrics", "Song info",
			"Cover style", "Sleep timer", favs_label(app.mpd.cur.uri), "Beam to speaker", "Booklet" };
	(void)e;
	for (int i = 0; i < 10; i++)
		items[i] = tr(items[i]);
	ui_menu(tr("Now playing"), items, 10, opensky_menu_picked, NULL);
}
void opensky_np_queue(lv_event_t *e) { open_queue(e); }
void opensky_np_info(void) { coverview_open(0); }
void chrono_np_menu(lv_event_t *e) { open_menu(e); }

static void fixed_menu_picked(int idx, void *ctx)
{
	menu_picked(idx >= 6 ? idx + 1 : idx, ctx);
}

void np_fixed_menu(lv_event_t *e)
{
	const char *items[] = { "Play order", "Queue", "Add to playlist…", "Go to folder",
		"Lyrics", "Song info", "Sleep timer", favs_label(app.mpd.cur.uri), "Beam to speaker" };

	(void)e;
	for (size_t i = 0; i < sizeof(items) / sizeof(items[0]); ++i)
		items[i] = tr(items[i]);
	ui_menu(tr("Now playing"), items, sizeof(items) / sizeof(items[0]), fixed_menu_picked, NULL);
}

void vinyl_player_menu(lv_event_t *e)
{
	np_fixed_menu(e);
}

static void on_delete(lv_event_t *e)
{
	struct np *n = lv_event_get_user_data(e);

	if (n->anim)
		lv_timer_delete(n->anim);
	free(n);
}

static lv_obj_t *create(void *arg)
{
	const struct ui_theme_screen *screen = &ui_theme_current()->now_playing;

	if (screen->create)
		return screen->create();
	struct np *n = calloc(1, sizeof(*n));
	const struct sor_theme_tokens *t = discui_opensky_tokens();
	lv_obj_t *row, *b, *bp, *bn;

	(void)arg;
	n->scr = ui_screen("", NULL);
	lv_obj_set_user_data(n->scr, n);

	n->ring = lv_arc_create(n->scr);
	lv_obj_set_size(n->ring, ui_theme_is_opensky() ? t->ring_radius * 2 : RING,
			ui_theme_is_opensky() ? t->ring_radius * 2 : RING);
	lv_obj_center(n->ring);
	lv_arc_set_rotation(n->ring, 270);
	lv_arc_set_bg_angles(n->ring, 0, 360);
	lv_arc_set_range(n->ring, 0, 1000);
	lv_obj_set_style_arc_width(n->ring, ui_theme_is_opensky() ? t->ring_stroke : 6, LV_PART_MAIN);
	lv_obj_set_style_arc_width(n->ring, ui_theme_is_opensky() ? (t->ring_stroke > 1 ? t->ring_stroke - 1 : 2) : 6,
				   LV_PART_INDICATOR);
	lv_obj_set_style_arc_color(n->ring, ui_color_or(0x2a2a2a, ui_color_border()), LV_PART_MAIN);
	if (ui_theme_is_opensky()) {
		lv_obj_set_style_arc_color(n->ring, ui_color_muted(), LV_PART_MAIN);
		lv_obj_set_style_arc_opa(n->ring, LV_OPA_70, LV_PART_MAIN);
		lv_obj_set_style_bg_color(n->ring, ui_color_text(), LV_PART_KNOB);
		lv_obj_set_style_border_width(n->ring, 0, LV_PART_KNOB);
	}
	lv_obj_set_style_pad_all(n->ring, ui_theme_is_opensky() ? 2 : 1, LV_PART_KNOB);
	lv_obj_set_clickable(n->ring, false);

	n->time = ui_label(n->scr, app.font.s, "");
	if (!ui_theme_is_default())
		lv_obj_set_style_text_color(n->time, ui_theme_has_grad() ? ui_color_header_text() : ui_color_text(), 0);
	lv_obj_align(n->time, LV_ALIGN_TOP_MID, 0, 34);
	n->fmt = ui_label(n->scr, &lv_font_montserrat_14, "");
	lv_obj_set_style_text_color(n->fmt, ui_theme_has_grad() ? ui_color_header_text() : ui_color_or(0x8a8a8a, ui_color_muted()), 0);
	lv_obj_align(n->fmt, LV_ALIGN_TOP_MID, 0, 52);

	n->disc = lv_image_create(n->scr);
	lv_obj_set_clickable(n->disc, false);
	n->box = lv_obj_create(n->scr);
	lv_obj_remove_style_all(n->box);
	lv_obj_set_style_clip_corner(n->box, true, 0);
	lv_obj_set_style_bg_color(n->box, ui_color_or(0x202020, ui_color_surface()), 0);
	lv_obj_set_style_bg_opa(n->box, LV_OPA_COVER, 0);
	lv_obj_set_scrollable(n->box, false);
	lv_obj_add_event_cb(n->box, cover_click, LV_EVENT_SHORT_CLICKED, n);
	lv_obj_set_press_lock(n->box, true);
	lv_obj_add_event_cb(n->box, scrub, LV_EVENT_LONG_PRESSED, n);
	lv_obj_add_event_cb(n->box, scrub, LV_EVENT_PRESSING, n);
	lv_obj_add_event_cb(n->box, scrub, LV_EVENT_RELEASED, n);
	lv_obj_add_event_cb(n->box, scrub, LV_EVENT_PRESS_LOST, n);
	n->img = lv_image_create(n->box);
	lv_obj_set_clickable(n->img, false);

	n->title = ui_label(n->scr, app.font.l, "");
	lv_obj_set_height(n->title, lv_font_get_line_height(app.font.l));
	if (!ui_theme_is_default())
		lv_obj_set_style_text_color(n->title, ui_color_text(), 0);
	lv_obj_set_style_text_align(n->title, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(n->title, ui_marquee_mode(false));
	n->artist = ui_label(n->scr, app.font.s, "");
	lv_obj_set_size(n->artist, 240, lv_font_get_line_height(app.font.s));
	lv_obj_set_style_text_align(n->artist, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(n->artist, ui_marquee_mode(false));
	lv_obj_set_style_text_color(n->artist, ui_color_or(0xb0b0b0, ui_color_muted()), 0);

	row = lv_obj_create(n->scr);
	lv_obj_remove_style_all(row);
	lv_obj_set_size(row, 210, 64);
	lv_obj_align(row, LV_ALIGN_BOTTOM_MID, 0, -14);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_scrollable(row, false);
	bp = ui_round_button(row, LV_SYMBOL_PREV, 48, on_ctl, (void *)0);
	b = ui_round_button(row, LV_SYMBOL_PLAY, 62, on_ctl, (void *)1);
	n->play_lbl = lv_obj_get_child(b, 0);
	bn = ui_round_button(row, LV_SYMBOL_NEXT, 48, on_ctl, (void *)2);
	if (ui_theme_is_opensky()) {
		lv_obj_set_style_bg_color(bp, ui_color_surface(), 0);
		lv_obj_set_style_bg_opa(bp, LV_OPA_50, 0);
		lv_obj_set_style_border_width(bp, 1, 0);
		lv_obj_set_style_border_color(bp, ui_color_border(), 0);
		lv_obj_set_style_border_opa(bp, LV_OPA_40, 0);
		lv_obj_set_style_text_color(lv_obj_get_child(bp, 0), ui_color_text(), 0);
		lv_obj_set_style_bg_color(bn, ui_color_surface(), 0);
		lv_obj_set_style_bg_opa(bn, LV_OPA_50, 0);
		lv_obj_set_style_border_width(bn, 1, 0);
		lv_obj_set_style_border_color(bn, ui_color_border(), 0);
		lv_obj_set_style_border_opa(bn, LV_OPA_40, 0);
		lv_obj_set_style_text_color(lv_obj_get_child(bn, 0), ui_color_text(), 0);
	}

	b = ui_round_button(n->scr, LV_SYMBOL_LIST, 40, open_queue, n);
	lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
	if (ui_theme_is_opensky()) {
		lv_obj_set_style_bg_color(b, ui_color_surface(), 0);
		lv_obj_set_style_bg_opa(b, LV_OPA_30, 0);
	}
	lv_obj_set_style_text_color(lv_obj_get_child(b, 0), ui_color_text(), 0);
	lv_obj_align(b, LV_ALIGN_CENTER, -128, -22);
	b = ui_round_button(n->scr, LV_SYMBOL_BARS, 40, open_menu, n);
	lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
	if (ui_theme_is_opensky()) {
		lv_obj_set_style_bg_color(b, ui_color_surface(), 0);
		lv_obj_set_style_bg_opa(b, LV_OPA_30, 0);
	}
	lv_obj_set_style_text_color(lv_obj_get_child(b, 0), ui_color_text(), 0);
	lv_obj_align(b, LV_ALIGN_CENTER, 128, -22);
	n->heart = ui_round_button(n->scr, "♡", 44, heart_click, n);
	lv_obj_set_style_bg_opa(n->heart, LV_OPA_TRANSP, 0);
	lv_obj_align(n->heart, LV_ALIGN_CENTER, 128, 26);
	n->heart_lbl = lv_obj_get_child(n->heart, 0);
	lv_obj_set_style_text_font(n->heart_lbl, app.font.big, 0);

	n->seek_lbl = ui_label(n->scr, app.font.clock, "");
	lv_obj_set_style_bg_color(n->seek_lbl, ui_color_bg(), 0);
	lv_obj_set_style_bg_opa(n->seek_lbl, LV_OPA_80, 0);
	lv_obj_set_style_text_color(n->seek_lbl, ui_color_text(), 0);
	lv_obj_set_style_radius(n->seek_lbl, 16, 0);
	lv_obj_set_style_pad_hor(n->seek_lbl, 12, 0);
	lv_obj_center(n->seek_lbl);
	lv_obj_set_hidden(n->seek_lbl, true);

	layout_mode(n);
	update_song(n);
	update_state(n);
	app_listen(n->scr, EV_STATUS | EV_SONG | EV_COVER | EV_SECOND | EV_SETTINGS | EV_SYS | EV_VOLUME, on_event, n);
	lv_obj_add_event_cb(n->scr, on_delete, LV_EVENT_DELETE, n);
	return n->scr;
}

static void shown(lv_obj_t *scr)
{
	const struct ui_theme_screen *screen = &ui_theme_current()->now_playing;

	if (screen->shown) {
		screen->shown(scr);
		return;
	}
	struct np *n = lv_obj_get_user_data(scr);
	update_state(n);
}

const struct screen_ops scr_np = { .name = "nowplaying", .create = create, .shown = shown };

bool np_continue(bool current)
{
	if (!current || (app.mpd.state != PS_PLAY && app.mpd.state != PS_PAUSE))
		return false;
	if (app.mpd.state == PS_PAUSE)
		mpdc_toggle();
	nav_back_or_push(&scr_np);
	return true;
}
