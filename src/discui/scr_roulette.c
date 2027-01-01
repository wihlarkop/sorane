/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Album Roulette Dial screen for the 360x360 circular SNOWSKY DISC display.
 * Uses bounded reservoir sampling (roulette.{h,c}) and bounded cover thumbs
 * (cover.c) with zero per-frame allocations during the spin animation.
 */
#include "scr_roulette.h"
#include "lang.h"
#include "mpdc.h"
#include "roulette.h"
#include "ui.h"

#include <disc/settings.h>
#include <disc/text.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DIAL_CX 180
#define DIAL_CY 188
#define RING_SIZE 300
#define RING_WIDTH 30
#define LABEL_R 135
#define TOUCH_SIZE 316
#define MEDALLION_SIZE 236
#define COVER_PX 66
#define EXPR_MAX 1600
#define FALLBACK_FULL_CAP 128

struct roulette_ui {
	lv_obj_t *scr;
	lv_obj_t *ring_bg;
	lv_obj_t *ring_touch;
	lv_obj_t *seg_arc[ROULETTE_WHEEL_SLOTS];
	lv_obj_t *seg_lbl[ROULETTE_WHEEL_SLOTS];
	lv_obj_t *medallion;
	lv_obj_t *flt_prev, *flt_btn, *flt_lbl, *flt_next;
	lv_obj_t *cover_box, *cover_img, *cover_initial;
	lv_obj_t *title, *meta;
	lv_obj_t *btn_spin, *btn_play, *btn_queue;
	lv_timer_t *anim_timer;

	struct roulette_reservoir *reservoir;
	struct roulette_wheel wheel;
	struct roulette_spin spin;
	struct roulette_filter filter;
	struct roulette_album landed;
	bool has_landed;
	bool spinning;
	bool scan_cancelled;
	bool dragging;
	float wheel_deg;
	float drag_last_ang;
	float drag_deg;
	float drag_vel_deg_s;
	int64_t drag_last_ms;
	int64_t spin_start_ms;
	int highlighted_slot;
};

static struct roulette_ui *active_ui(void)
{
	lv_obj_t *scr;

	if (nav_top() != &scr_roulette || ui_modal_active() || shade_is_open() || app.sys.locked || !app.sys.screen_on)
		return NULL;
	scr = lv_screen_active();
	return scr ? lv_obj_get_user_data(scr) : NULL;
}

static uint64_t entropy_seed(void)
{
	uint64_t v = 0;
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);

	if (fd >= 0) {
		ssize_t r = read(fd, &v, sizeof(v));
		close(fd);
		if (r == (ssize_t)sizeof(v) && v)
			return v;
	}
	v = (uint64_t)mono_ms() ^ ((uint64_t)getpid() << 24);
	return v ? v : 1ULL;
}

static bool album_expr(char *out, size_t len, const char *album, const char *artist)
{
	char a[600], b[600];

	return filter_quote(a, sizeof(a), album) && filter_quote(b, sizeof(b), artist) &&
	       snprintf(out, len, "((Album == %s) AND (AlbumArtist == %s))", a, b) < (int)len;
}

static void style_secondary_btn(lv_obj_t *b)
{
	lv_obj_t *lbl = lv_obj_get_child_count(b) > 0 ? lv_obj_get_child(b, 0) : NULL;

	if (ui_theme_is_opensky()) {
		discui_opensky_style_dialog_btn(b, false);
		return;
	}
	lv_obj_set_style_bg_color(b, ui_color_or(0x2a2a2a, ui_color_raised()), 0);
	lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(b, 1, 0);
	lv_obj_set_style_border_color(b, ui_color_or(0x4a4a4a, ui_color_border()), 0);
	lv_obj_set_style_bg_color(b, app.accent, LV_STATE_PRESSED);
	if (lbl) {
		lv_obj_set_style_text_color(lbl, ui_color_text(), 0);
		lv_obj_set_style_text_color(lbl, ui_color_on_accent(), LV_STATE_PRESSED);
	}
}

static void style_primary_btn(lv_obj_t *b, bool enabled)
{
	lv_obj_t *lbl = lv_obj_get_child_count(b) > 0 ? lv_obj_get_child(b, 0) : NULL;

	if (enabled) {
		lv_obj_set_style_bg_color(b, app.accent, 0);
		lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
		lv_obj_set_style_border_width(b, 0, 0);
		if (lbl)
			lv_obj_set_style_text_color(lbl, ui_color_on_accent(), 0);
	} else {
		style_secondary_btn(b);
		if (lbl)
			lv_obj_set_style_text_color(lbl, ui_color_or(0x666666, ui_color_faint()), 0);
	}
	lv_obj_set_state(b, LV_STATE_DISABLED, !enabled);
	lv_obj_set_clickable(b, enabled);
}

static void set_btn_enabled(lv_obj_t *b, bool enabled)
{
	lv_obj_t *lbl = lv_obj_get_child_count(b) > 0 ? lv_obj_get_child(b, 0) : NULL;

	lv_obj_set_state(b, LV_STATE_DISABLED, !enabled);
	lv_obj_set_clickable(b, enabled);
	if (lbl)
		lv_obj_set_style_text_color(lbl, enabled ? ui_color_text() : ui_color_or(0x666666, ui_color_faint()), 0);
}

static void update_cover_image(struct roulette_ui *r)
{
	const lv_image_dsc_t *d = r->has_landed && !r->spinning ? cover_thumb(0) : NULL;

	if (d && d->header.w) {
		lv_image_set_src(r->cover_img, d);
		lv_image_set_scale(r->cover_img, 256 * COVER_PX / (int)d->header.w);
		lv_obj_center(r->cover_img);
		lv_obj_set_hidden(r->cover_img, false);
		lv_obj_set_hidden(r->cover_initial, true);
	} else {
		lv_obj_set_hidden(r->cover_img, true);
		lv_obj_set_hidden(r->cover_initial, false);
	}
}

static void resolve_album_details(struct roulette_album *a)
{
	char expr[EXPR_MAX];
	struct items songs = { 0 };

	if (!a->album[0])
		return;
	if (!album_expr(expr, sizeof(expr), a->album, a->albumartist))
		return;
	if (mpdc_songs(expr, 0, &songs) > 0) {
		if (!a->sample_uri[0] && songs.v[0].uri[0])
			snprintf(a->sample_uri, sizeof(a->sample_uri), "%s", songs.v[0].uri);
		if (!a->artist[0]) {
			const char *disp = item_album_artist(&songs.v[0]);
			snprintf(a->artist, sizeof(a->artist), "%s", disp[0] ? disp : tr("Unknown artist"));
		}
		if (!a->year && songs.v[0].year)
			a->year = songs.v[0].year;
		a->track_count = (uint16_t)(songs.n > UINT16_MAX ? UINT16_MAX : songs.n);
	}
	items_free(&songs);
}

static void update_medallion_text(struct roulette_ui *r, const struct roulette_album *a)
{
	char sub[192], init[8];
	const char *artist;

	if (!a || !a->album[0]) {
		lv_obj_set_style_text_font(r->cover_initial, app.font.icon, 0);
		lv_label_set_text(r->cover_initial, app.mpd.connected ? LV_SYMBOL_AUDIO : LV_SYMBOL_WARNING);
		lv_obj_set_style_text_color(r->cover_initial, ui_color_or(0x888888, ui_color_muted()), 0);
		lv_label_set_long_mode(r->title, LV_LABEL_LONG_MODE_DOTS);
		if (!app.mpd.connected)
			lv_label_set_text(r->title, tr("Music service not running"));
		else if (r->filter.kind == ROULETTE_FILTER_FAVORITES)
			lv_label_set_text(r->title, tr("No favorite albums"));
		else
			lv_label_set_text(r->title, tr("No matching albums"));
		lv_label_set_text(r->meta, app.mpd.connected ? tr("Try another filter") : "");
		update_cover_image(r);
		return;
	}

	roulette_album_initial(a->album, init, sizeof(init));
	lv_obj_set_style_text_font(r->cover_initial, app.font.l, 0);
	lv_label_set_text(r->cover_initial, init);
	lv_obj_set_style_text_color(r->cover_initial, app.accent, 0);

	lv_label_set_long_mode(r->title, r->spinning ? LV_LABEL_LONG_MODE_DOTS : ui_marquee_mode(true));
	lv_label_set_text(r->title, a->album);

	artist = a->artist[0] ? a->artist : tr("Unknown artist");
	if (a->year && a->track_count)
		snprintf(sub, sizeof(sub), "%s · %d · %u %s", artist, a->year, (unsigned)a->track_count,
			 tr(a->track_count == 1 ? "track" : "tracks"));
	else if (a->year)
		snprintf(sub, sizeof(sub), "%s · %d", artist, a->year);
	else if (a->track_count)
		snprintf(sub, sizeof(sub), "%s · %u %s", artist, (unsigned)a->track_count,
			 tr(a->track_count == 1 ? "track" : "tracks"));
	else
		snprintf(sub, sizeof(sub), "%s", artist);
	lv_label_set_text(r->meta, sub);
	update_cover_image(r);
}

static void style_segments(struct roulette_ui *r, int active_slot)
{
	int n = r->wheel.n_slots;
	bool sky = ui_theme_is_opensky();
	bool dark = ui_theme_is_dark();

	if (n <= 0) {
		for (int i = 0; i < ROULETTE_WHEEL_SLOTS; i++) {
			lv_obj_set_hidden(r->seg_arc[i], i >= 6);
			lv_obj_set_hidden(r->seg_lbl[i], true);
			if (i < 6) {
				lv_arc_set_rotation(r->seg_arc[i], 270 + i * 60 - 28);
				lv_arc_set_bg_angles(r->seg_arc[i], 0, 56);
				lv_obj_set_style_arc_color(r->seg_arc[i],
							   sky ? ui_color_sky_frame() : ui_color_or(0x262626, ui_color_surface()),
							   LV_PART_MAIN);
				lv_obj_set_style_arc_opa(r->seg_arc[i], sky ? (dark ? 32 : LV_OPA_50) : LV_OPA_80,
							 LV_PART_MAIN);
			}
		}
		return;
	}

	int seg_deg = 360 / n;
	int arc_span = n == 1 ? 360 : (seg_deg > 6 ? seg_deg - 4 : seg_deg - 1);

	for (int i = 0; i < ROULETTE_WHEEL_SLOTS; i++) {
		bool visible = i < n;
		lv_obj_set_hidden(r->seg_arc[i], !visible);
		lv_obj_set_hidden(r->seg_lbl[i], !visible);
		if (!visible)
			continue;

		float center_deg = r->wheel_deg + (float)i * (360.0f / (float)n);
		int rot = ((int)lroundf(270.0f + center_deg - (float)arc_span * 0.5f) % 360 + 360) % 360;
		bool active = (i == active_slot);

		lv_arc_set_rotation(r->seg_arc[i], rot);
		lv_arc_set_bg_angles(r->seg_arc[i], 0, (uint16_t)arc_span);

		if (active) {
			lv_obj_set_style_arc_color(r->seg_arc[i], app.accent, LV_PART_MAIN);
			lv_obj_set_style_arc_opa(r->seg_arc[i], LV_OPA_COVER, LV_PART_MAIN);
			lv_obj_set_style_text_color(r->seg_lbl[i], ui_color_on_accent(), 0);
		} else if (sky) {
			lv_obj_set_style_arc_color(r->seg_arc[i],
						   (i & 1) ? ui_color_sky_frame() : ui_color_surface(), LV_PART_MAIN);
			lv_obj_set_style_arc_opa(r->seg_arc[i],
						 dark ? ((i & 1) ? 46 : 70) : ((i & 1) ? LV_OPA_80 : LV_OPA_60),
						 LV_PART_MAIN);
			lv_obj_set_style_text_color(r->seg_lbl[i], ui_color_text(), 0);
		} else {
			lv_obj_set_style_arc_color(r->seg_arc[i],
						   (i & 1) ? ui_color_or(0x2d2d2d, ui_color_raised())
							   : ui_color_or(0x202020, ui_color_surface()),
						   LV_PART_MAIN);
			lv_obj_set_style_arc_opa(r->seg_arc[i], LV_OPA_COVER, LV_PART_MAIN);
			lv_obj_set_style_text_color(r->seg_lbl[i], ui_color_text(), 0);
		}

		float rad = center_deg * (float)M_PI / 180.0f;
		int lx = DIAL_CX + (int)lroundf((float)LABEL_R * sinf(rad));
		int ly = DIAL_CY - (int)lroundf((float)LABEL_R * cosf(rad));
		lv_obj_set_pos(r->seg_lbl[i], lx - 12, ly - 12);
	}
}

static void render_wheel(struct roulette_ui *r)
{
	int slot = r->wheel.n_slots > 0 ? roulette_slot_at_angle(r->wheel_deg, r->wheel.n_slots) : -1;

	style_segments(r, slot);
	if (r->spinning && slot >= 0 && slot != r->highlighted_slot) {
		r->highlighted_slot = slot;
		update_medallion_text(r, &r->wheel.slots[slot]);
	} else if (slot >= 0) {
		r->highlighted_slot = slot;
	}
}

static void stop_anim(struct roulette_ui *r, bool settle)
{
	if (r->anim_timer) {
		lv_timer_delete(r->anim_timer);
		r->anim_timer = NULL;
	}
	if (!r->spinning)
		return;
	r->spinning = false;
	if (settle && r->wheel.n_slots > 0) {
		r->wheel_deg = roulette_spin_eval(&r->spin, r->spin.duration_ms);
		r->spin.active = false;
		r->landed = r->wheel.slots[r->wheel.winner_slot];
		r->has_landed = true;
		resolve_album_details(&r->landed);
		if (r->landed.sample_uri[0])
			cover_thumb_request(0, r->landed.sample_uri);
		render_wheel(r);
		update_medallion_text(r, &r->landed);
		style_primary_btn(r->btn_play, true);
		set_btn_enabled(r->btn_queue, true);
		set_btn_enabled(r->btn_spin, true);
	}
}

static bool can_animate(const struct roulette_ui *r)
{
	char key[48];

	snprintf(key, sizeof(key), "power.%s.anim", app.sys.profile[0] ? app.sys.profile : "balanced");
	return app.sys.screen_on && nav_top() == &scr_roulette && lv_screen_active() == r->scr &&
	       !ui_modal_active() && !shade_is_open() && !app.sys.locked && set_get_bool(key);
}

static void anim_tick(lv_timer_t *t)
{
	struct roulette_ui *r = lv_timer_get_user_data(t);
	int64_t elapsed;

	if (!r->spinning) {
		stop_anim(r, false);
		return;
	}
	if (!app.sys.screen_on || nav_top() != &scr_roulette || lv_screen_active() != r->scr ||
	    ui_modal_active() || shade_is_open() || app.sys.locked) {
		stop_anim(r, true);
		return;
	}
	elapsed = mono_ms() - r->spin_start_ms;
	if (elapsed < 0)
		elapsed = 0;
	if (roulette_spin_done(&r->spin, (uint32_t)elapsed)) {
		stop_anim(r, true);
		return;
	}
	r->wheel_deg = roulette_spin_eval(&r->spin, (uint32_t)elapsed);
	render_wheel(r);
}

static void update_filter_chip(struct roulette_ui *r)
{
	char label[64];

	roulette_filter_label(&r->filter, label, sizeof(label));
	lv_label_set_text(r->flt_lbl, tr(label));
}

static void populate_wheel(struct roulette_ui *r, bool request_cover)
{
	int n = roulette_wheel_build(r->reservoir, &r->wheel, r->has_landed ? r->landed.album : NULL);

	cover_thumb_clear(0);
	r->wheel_deg = 0.0f;
	r->highlighted_slot = -1;
	if (n <= 0) {
		memset(&r->landed, 0, sizeof(r->landed));
		r->has_landed = false;
		render_wheel(r);
		update_medallion_text(r, NULL);
		style_primary_btn(r->btn_play, false);
		set_btn_enabled(r->btn_queue, false);
		set_btn_enabled(r->btn_spin, false);
		return;
	}

	for (int i = 0; i < n; i++) {
		char init[8];
		roulette_album_initial(r->wheel.slots[i].album, init, sizeof(init));
		lv_label_set_text(r->seg_lbl[i], init);
	}
	r->landed = r->wheel.slots[0];
	r->has_landed = true;
	resolve_album_details(&r->landed);
	if (request_cover && r->landed.sample_uri[0])
		cover_thumb_request(0, r->landed.sample_uri);
	render_wheel(r);
	update_medallion_text(r, &r->landed);
	style_primary_btn(r->btn_play, true);
	set_btn_enabled(r->btn_queue, true);
	set_btn_enabled(r->btn_spin, true);
}

static void start_spin(struct roulette_ui *r, int dir, int turns)
{
	int fps, n;

	if (!r->reservoir || !r->reservoir->count)
		return;
	if (r->spinning)
		stop_anim(r, true);

	n = roulette_wheel_build(r->reservoir, &r->wheel, r->has_landed ? r->landed.album : NULL);
	if (n <= 0)
		return;

	for (int i = 0; i < n; i++) {
		char init[8];
		roulette_album_initial(r->wheel.slots[i].album, init, sizeof(init));
		lv_label_set_text(r->seg_lbl[i], init);
	}
	cover_thumb_clear(0);
	roulette_spin_start(&r->spin, &r->wheel, r->wheel_deg, dir, turns, ROULETTE_DEFAULT_SPIN_MS, &r->reservoir->rng);

	if (!can_animate(r)) {
		r->spinning = true;
		stop_anim(r, true);
		return;
	}

	r->spinning = true;
	r->spin_start_ms = mono_ms();
	r->highlighted_slot = -1;
	update_cover_image(r);
	style_primary_btn(r->btn_play, false);
	set_btn_enabled(r->btn_queue, false);
	render_wheel(r);

	fps = set_get_int("ui.anim_fps");
	if (fps < 4)
		fps = 12;
	if (fps > 30)
		fps = 30;
	r->anim_timer = lv_timer_create(anim_tick, (uint32_t)(1000 / fps), r);
}

struct stream_ctx {
	struct roulette_ui *ui;
	bool fallback_full_check;
};

static bool on_stream_album(const struct mpdc_album_entry *e, void *vctx)
{
	struct stream_ctx *sc = vctx;
	struct roulette_ui *r = sc->ui;
	struct roulette_album a;

	if (r->scan_cancelled || !app.sys.screen_on)
		return false;

	memset(&a, 0, sizeof(a));
	snprintf(a.album, sizeof(a.album), "%s", e->album);
	snprintf(a.albumartist, sizeof(a.albumartist), "%s", e->artist ? e->artist : "");
	snprintf(a.artist, sizeof(a.artist), "%s", e->artist ? e->artist : "");
	if (e->sample_uri)
		snprintf(a.sample_uri, sizeof(a.sample_uri), "%s", e->sample_uri);
	a.year = e->year;
	a.track_count = e->track_count;
	if (r->filter.kind == ROULETTE_FILTER_GENRE && r->filter.genre[0])
		snprintf(a.genre, sizeof(a.genre), "%s", r->filter.genre);

	if (sc->fallback_full_check && a.track_count == 0) {
		/* Rare fallback when mpd/database is not readable locally. */
		if (r->reservoir->total_seen >= FALLBACK_FULL_CAP)
			return false;
		a.track_count = 4; /* verified below after sampling */
	}

	roulette_reservoir_push(r->reservoir, &a);
	return true;
}

static void load_favorites_reservoir(struct roulette_ui *r)
{
	const char **uris = NULL;
	struct items it = { 0 };
	int n = favs_uris(FAVS_FAVORITES, &uris);

	if (n <= 0) {
		free(uris);
		return;
	}
	if (mpdc_songs_by_uri(uris, n, &it) > 0) {
		for (int i = 0; i < it.n && !r->scan_cancelled; i++) {
			const struct item *s = &it.v[i];
			const char *aa = s->albumartist ? s->albumartist : "";
			struct roulette_album a;
			bool dup = false;

			if (!s->album || !s->album[0])
				continue;
			for (size_t j = 0; j < r->reservoir->count; j++) {
				if (!strcmp(r->reservoir->items[j].album, s->album) &&
				    !strcmp(r->reservoir->items[j].albumartist, aa)) {
					dup = true;
					break;
				}
			}
			if (dup)
				continue;
			memset(&a, 0, sizeof(a));
			snprintf(a.album, sizeof(a.album), "%s", s->album);
			snprintf(a.albumartist, sizeof(a.albumartist), "%s", aa);
			snprintf(a.artist, sizeof(a.artist), "%s", item_album_artist(s));
			snprintf(a.sample_uri, sizeof(a.sample_uri), "%s", s->uri);
			a.year = s->year;
			a.is_favorite = true;
			roulette_reservoir_push(r->reservoir, &a);
		}
	}
	items_free(&it);
	free(uris);
}

static void load_reservoir(struct roulette_ui *r)
{
	char expr_buf[EXPR_MAX];
	const char *expr = NULL;
	struct stream_ctx sc = { .ui = r, .fallback_full_check = false };

	stop_anim(r, false);
	r->scan_cancelled = false;
	roulette_reservoir_init(r->reservoir, entropy_seed(), &r->filter);
	update_filter_chip(r);

	if (!app.mpd.connected) {
		populate_wheel(r, false);
		return;
	}
	if (r->filter.kind == ROULETTE_FILTER_FAVORITES) {
		load_favorites_reservoir(r);
		populate_wheel(r, true);
		return;
	}
	if (r->filter.kind == ROULETTE_FILTER_GENRE) {
		if (r->filter.genre[0]) {
			char q[600];
			if (!filter_quote(q, sizeof(q), r->filter.genre) ||
			    snprintf(expr_buf, sizeof(expr_buf), "(Genre == %s)", q) >= (int)sizeof(expr_buf)) {
				populate_wheel(r, false);
				return;
			}
			expr = expr_buf;
		} else {
			populate_wheel(r, false);
			return;
		}
	}

	if (r->filter.kind == ROULETTE_FILTER_FULL_ALBUMS) {
		mpdc_stream_albums(NULL, 4, on_stream_album, &sc);
		if (r->reservoir->count == 0 && !r->scan_cancelled) {
			/* Fallback only if mpd/database wasn't readable locally. */
			sc.fallback_full_check = true;
			mpdc_stream_albums(NULL, 0, on_stream_album, &sc);
			size_t w = 0;
			for (size_t i = 0; i < r->reservoir->count && !r->scan_cancelled; i++) {
				resolve_album_details(&r->reservoir->items[i]);
				if (r->reservoir->items[i].track_count >= 4)
					r->reservoir->items[w++] = r->reservoir->items[i];
			}
			r->reservoir->count = w;
			r->reservoir->total_matched = w;
		}
	} else {
		mpdc_stream_albums(expr, 0, on_stream_album, &sc);
	}

	if (!r->scan_cancelled)
		populate_wheel(r, true);
}

static bool ensure_default_genre(struct roulette_ui *r)
{
	struct names genres = { 0 };
	bool ok = false;

	if (r->filter.genre[0])
		return true;
	if (app.mpd.connected && mpdc_list_tag(MPD_TAG_GENRE, MPD_TAG_UNKNOWN, NULL, &genres) > 0) {
		snprintf(r->filter.genre, sizeof(r->filter.genre), "%s", genres.v[0]);
		ok = true;
	}
	names_free(&genres);
	return ok;
}

static void cycle_filter(struct roulette_ui *r, int step)
{
	int k = ((int)r->filter.kind + step + ROULETTE_FILTER_COUNT) % ROULETTE_FILTER_COUNT;

	r->filter.kind = (enum roulette_filter_kind)k;
	if (r->filter.kind == ROULETTE_FILTER_GENRE)
		ensure_default_genre(r);
	load_reservoir(r);
}

static void on_filter_prev(lv_event_t *e)
{
	cycle_filter(lv_event_get_user_data(e), -1);
}

static void on_filter_next(lv_event_t *e)
{
	cycle_filter(lv_event_get_user_data(e), 1);
}

static void genre_picked(int idx, void *ctx)
{
	struct roulette_ui *r = ctx;
	struct names genres = { 0 };

	if (active_ui() != r)
		return;
	if (mpdc_list_tag(MPD_TAG_GENRE, MPD_TAG_UNKNOWN, NULL, &genres) > 0 && idx >= 0 && idx < genres.n) {
		r->filter.kind = ROULETTE_FILTER_GENRE;
		snprintf(r->filter.genre, sizeof(r->filter.genre), "%s", genres.v[idx]);
		load_reservoir(r);
	}
	names_free(&genres);
}

static void open_genre_picker(struct roulette_ui *r)
{
	struct names genres = { 0 };
	int cur = -1;

	if (!app.mpd.connected) {
		ui_toast("Music service not running");
		return;
	}
	if (mpdc_list_tag(MPD_TAG_GENRE, MPD_TAG_UNKNOWN, NULL, &genres) <= 0) {
		names_free(&genres);
		r->filter.kind = ROULETTE_FILTER_GENRE;
		r->filter.genre[0] = 0;
		load_reservoir(r);
		return;
	}
	for (int i = 0; i < genres.n; i++) {
		if (r->filter.genre[0] && !strcmp(genres.v[i], r->filter.genre)) {
			cur = i;
			break;
		}
	}
	ui_pick(tr("Genre"), (const char *const *)genres.v, genres.n, cur, genre_picked, r);
	names_free(&genres);
}

static void filter_picked(int idx, void *ctx)
{
	struct roulette_ui *r = ctx;

	if (active_ui() != r || idx < 0 || idx >= ROULETTE_FILTER_COUNT)
		return;
	if (idx == ROULETTE_FILTER_GENRE) {
		open_genre_picker(r);
		return;
	}
	r->filter.kind = (enum roulette_filter_kind)idx;
	load_reservoir(r);
}

static void on_filter_pick(lv_event_t *e)
{
	struct roulette_ui *r = lv_event_get_user_data(e);
	const char *labels[ROULETTE_FILTER_COUNT];

	if (r->filter.kind == ROULETTE_FILTER_GENRE) {
		open_genre_picker(r);
		return;
	}
	for (int i = 0; i < ROULETTE_FILTER_COUNT; i++)
		labels[i] = tr(roulette_filter_name((enum roulette_filter_kind)i));
	ui_pick(tr("Filter"), labels, ROULETTE_FILTER_COUNT, (int)r->filter.kind, filter_picked, r);
}

static void on_spin(lv_event_t *e)
{
	struct roulette_ui *r = lv_event_get_user_data(e);

	start_spin(r, 1, 0);
}

static char **uris_of(const struct items *it)
{
	char **uris = calloc((size_t)(it->n > 0 ? it->n : 1), sizeof(char *));

	if (!uris)
		return NULL;
	for (int i = 0; i < it->n; i++)
		uris[i] = it->v[i].uri;
	return uris;
}

static void play_or_queue(struct roulette_ui *r, bool queue_only)
{
	char expr[EXPR_MAX], origin[320], msg[320];
	struct items songs = { 0 };
	char **uris;

	if (r->spinning || !r->has_landed || !r->landed.album[0])
		return;
	if (!app.mpd.connected) {
		ui_toast("Music service not running");
		return;
	}
	if (!album_expr(expr, sizeof(expr), r->landed.album, r->landed.albumartist) || mpdc_songs(expr, 0, &songs) < 0) {
		items_free(&songs);
		if (app.mpd.connected)
			ui_toast("Could not load album");
		return;
	}
	if (!songs.n) {
		items_free(&songs);
		ui_toast("No music here");
		return;
	}
	uris = uris_of(&songs);
	if (!uris) {
		items_free(&songs);
		ui_toast("Out of memory");
		return;
	}
	if (queue_only) {
		int added = mpdc_append_uris(uris, songs.n);
		mpdc_append_report(added, songs.n);
	} else {
		snprintf(origin, sizeof(origin), "album:%s", r->landed.album);
		mpdc_set_order(set_get("play.order"));
		if (mpdc_play_uris(uris, songs.n, 0, origin) == 0) {
			nav_push(&scr_np, NULL);
			snprintf(msg, sizeof(msg), tr("Playing: %s"), r->landed.album);
			ui_toast(msg);
		}
	}
	free(uris);
	items_free(&songs);
}

static void on_play(lv_event_t *e)
{
	play_or_queue(lv_event_get_user_data(e), false);
}

static void on_queue(lv_event_t *e)
{
	play_or_queue(lv_event_get_user_data(e), true);
}

static float point_angle_deg(int x, int y)
{
	return atan2f((float)(x - DIAL_CX), (float)(DIAL_CY - y)) * (180.0f / (float)M_PI);
}

static void dial_touch_event(lv_event_t *e)
{
	struct roulette_ui *r = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *in = lv_indev_active();
	lv_point_t p;

	if (!in || !r->reservoir || !r->reservoir->count)
		return;
	lv_indev_get_point(in, &p);
	if (code == LV_EVENT_PRESSED) {
		r->dragging = true;
		r->drag_deg = 0.0f;
		r->drag_vel_deg_s = 0.0f;
		r->drag_last_ang = point_angle_deg(p.x, p.y);
		r->drag_last_ms = mono_ms();
	} else if (code == LV_EVENT_PRESSING && r->dragging) {
		float ang = point_angle_deg(p.x, p.y);
		float d = ang - r->drag_last_ang;
		int64_t now = mono_ms(), dt = now - r->drag_last_ms;
		if (d > 180.0f)
			d -= 360.0f;
		else if (d < -180.0f)
			d += 360.0f;
		r->drag_last_ang = ang;
		r->drag_last_ms = now;
		r->drag_deg += d;
		if (dt > 0)
			r->drag_vel_deg_s = d * 1000.0f / (float)dt;
		if (!r->spinning && r->wheel.n_slots > 0) {
			r->wheel_deg = fmodf(r->wheel_deg + d, 360.0f);
			if (r->wheel_deg < 0.0f)
				r->wheel_deg += 360.0f;
			render_wheel(r);
			int slot = roulette_slot_at_angle(r->wheel_deg, r->wheel.n_slots);
			update_medallion_text(r, &r->wheel.slots[slot]);
		}
	} else if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && r->dragging) {
		r->dragging = false;
		if (fabsf(r->drag_deg) > 10.0f) {
			float speed = fabsf(r->drag_vel_deg_s);
			int turns = speed > 600.0f ? 5 : speed > 280.0f ? 4 : 3;
			start_spin(r, r->drag_deg >= 0.0f ? 1 : -1, turns);
		} else if (!r->spinning && code == LV_EVENT_RELEASED) {
			start_spin(r, 1, 0);
		}
	}
}

static void on_event(uint32_t evs, void *ctx)
{
	struct roulette_ui *r = ctx;

	if ((evs & EV_SYS) && (!app.sys.screen_on || app.sys.locked)) {
		r->scan_cancelled = true;
		stop_anim(r, true);
		return;
	}
	if (evs & EV_COVER)
		update_cover_image(r);
	if (evs & EV_DB)
		load_reservoir(r);
}

static void on_delete(lv_event_t *e)
{
	struct roulette_ui *r = lv_event_get_user_data(e);

	r->scan_cancelled = true;
	stop_anim(r, false);
	cover_thumb_clear(0);
	free(r->reservoir);
	free(r);
}

static void create_pointer(lv_obj_t *scr)
{
	static const int widths[4] = { 14, 10, 6, 2 };

	for (int i = 0; i < 4; i++) {
		lv_obj_t *bar = lv_obj_create(scr);
		lv_obj_remove_style_all(bar);
		lv_obj_set_size(bar, widths[i], 2);
		lv_obj_set_pos(bar, DIAL_CX - widths[i] / 2, 29 + i * 2);
		lv_obj_set_style_bg_color(bar, app.accent, 0);
		lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
		lv_obj_set_clickable(bar, false);
	}
}

static lv_obj_t *create_chip_arrow(lv_obj_t *parent, const char *sym, int x, int y, lv_event_cb_t cb, void *ud)
{
	lv_obj_t *b = lv_button_create(parent), *l = lv_label_create(b);

	lv_obj_remove_style_all(b);
	lv_obj_set_size(b, 24, 24);
	lv_obj_set_pos(b, x, y);
	lv_obj_set_ext_click_area(b, 6);
	lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(b, app.accent, LV_STATE_PRESSED);
	lv_obj_set_style_bg_opa(b, LV_OPA_40, LV_STATE_PRESSED);
	lv_label_set_text(l, sym);
	lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
	lv_obj_set_style_text_color(l, ui_color_or(0xb0b0b0, ui_color_muted()), 0);
	lv_obj_center(l);
	lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
	return b;
}

static lv_obj_t *create(void *arg)
{
	struct roulette_ui *r = calloc(1, sizeof(*r));
	bool sky = ui_theme_is_opensky();

	(void)arg;
	if (!r)
		return NULL;
	r->reservoir = calloc(1, sizeof(*r->reservoir));
	if (!r->reservoir) {
		free(r);
		return NULL;
	}

	r->scr = ui_screen("", NULL);
	lv_obj_set_user_data(r->scr, r);
	if (sky) {
		opensky_sky_create_no_orb(r->scr);
	} else {
		r->ring_bg = lv_obj_create(r->scr);
		lv_obj_remove_style_all(r->ring_bg);
		lv_obj_set_size(r->ring_bg, TOUCH_SIZE, TOUCH_SIZE);
		lv_obj_set_pos(r->ring_bg, DIAL_CX - TOUCH_SIZE / 2, DIAL_CY - TOUCH_SIZE / 2);
		lv_obj_set_style_radius(r->ring_bg, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_opa(r->ring_bg, LV_OPA_TRANSP, 0);
		lv_obj_set_style_border_width(r->ring_bg, 1, 0);
		lv_obj_set_style_border_color(r->ring_bg, ui_color_or(0x303030, ui_color_border()), 0);
		lv_obj_set_clickable(r->ring_bg, false);
		lv_obj_set_scrollable(r->ring_bg, false);
	}

	r->ring_touch = lv_obj_create(r->scr);
	lv_obj_remove_style_all(r->ring_touch);
	lv_obj_set_size(r->ring_touch, TOUCH_SIZE, TOUCH_SIZE);
	lv_obj_set_pos(r->ring_touch, DIAL_CX - TOUCH_SIZE / 2, DIAL_CY - TOUCH_SIZE / 2);
	lv_obj_set_style_radius(r->ring_touch, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(r->ring_touch, LV_OPA_TRANSP, 0);
	lv_obj_set_scrollable(r->ring_touch, false);
	lv_obj_set_press_lock(r->ring_touch, true);
	lv_obj_add_event_cb(r->ring_touch, dial_touch_event, LV_EVENT_ALL, r);

	for (int i = 0; i < ROULETTE_WHEEL_SLOTS; i++) {
		lv_obj_t *arc = lv_arc_create(r->scr);
		lv_obj_set_size(arc, RING_SIZE, RING_SIZE);
		lv_obj_set_pos(arc, DIAL_CX - RING_SIZE / 2, DIAL_CY - RING_SIZE / 2);
		lv_arc_set_range(arc, 0, 100);
		lv_arc_set_value(arc, 0);
		lv_obj_set_style_pad_all(arc, 0, 0);
		lv_obj_set_style_arc_width(arc, RING_WIDTH, LV_PART_MAIN);
		lv_obj_set_style_arc_rounded(arc, false, LV_PART_MAIN);
		lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_INDICATOR);
		lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
		lv_obj_set_clickable(arc, false);
		r->seg_arc[i] = arc;

		lv_obj_t *lbl = ui_label(r->scr, app.font.s, "");
		lv_obj_set_size(lbl, 24, 24);
		lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_set_clickable(lbl, false);
		r->seg_lbl[i] = lbl;
	}

	create_pointer(r->scr);

	r->medallion = lv_obj_create(r->scr);
	lv_obj_remove_style_all(r->medallion);
	lv_obj_set_size(r->medallion, MEDALLION_SIZE, MEDALLION_SIZE);
	lv_obj_set_pos(r->medallion, DIAL_CX - MEDALLION_SIZE / 2, DIAL_CY - MEDALLION_SIZE / 2);
	lv_obj_set_scrollable(r->medallion, false);
	lv_obj_set_clickable(r->medallion, false);
	if (sky) {
		discui_opensky_style_glass_card(r->medallion, LV_RADIUS_CIRCLE);
		lv_obj_set_style_bg_opa(r->medallion, ui_theme_is_dark() ? 64 : LV_OPA_80, 0);
	} else {
		lv_obj_set_style_radius(r->medallion, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_color(r->medallion, ui_color_or(0x161616, ui_color_surface()), 0);
		lv_obj_set_style_bg_opa(r->medallion, LV_OPA_COVER, 0);
		lv_obj_set_style_border_width(r->medallion, 1, 0);
		lv_obj_set_style_border_color(r->medallion, ui_color_or(0x363636, ui_color_border()), 0);
	}

	r->flt_prev = create_chip_arrow(r->medallion, LV_SYMBOL_LEFT, 52, 22, on_filter_prev, r);
	r->flt_btn = lv_button_create(r->medallion);
	lv_obj_remove_style_all(r->flt_btn);
	lv_obj_set_size(r->flt_btn, 84, 24);
	lv_obj_set_pos(r->flt_btn, 76, 22);
	lv_obj_set_style_radius(r->flt_btn, LV_RADIUS_CIRCLE, 0);
	if (sky) {
		discui_opensky_style_pill(r->flt_btn, false);
		lv_obj_set_style_pad_hor(r->flt_btn, 8, 0);
		lv_obj_set_style_pad_ver(r->flt_btn, 2, 0);
	} else {
		lv_obj_set_style_bg_color(r->flt_btn, ui_color_or(0x282828, ui_color_raised()), 0);
		lv_obj_set_style_bg_opa(r->flt_btn, LV_OPA_COVER, 0);
		lv_obj_set_style_border_width(r->flt_btn, 1, 0);
		lv_obj_set_style_border_color(r->flt_btn, ui_color_or(0x454545, ui_color_border()), 0);
	}
	lv_obj_add_event_cb(r->flt_btn, on_filter_pick, LV_EVENT_CLICKED, r);
	r->flt_lbl = ui_label(r->flt_btn, &lv_font_montserrat_14, "");
	lv_obj_set_width(r->flt_lbl, 72);
	lv_label_set_long_mode(r->flt_lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_align(r->flt_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(r->flt_lbl, ui_color_text(), 0);
	lv_obj_center(r->flt_lbl);
	r->flt_next = create_chip_arrow(r->medallion, LV_SYMBOL_RIGHT, 160, 22, on_filter_next, r);

	r->cover_box = lv_obj_create(r->medallion);
	lv_obj_remove_style_all(r->cover_box);
	lv_obj_set_size(r->cover_box, COVER_PX, COVER_PX);
	lv_obj_set_pos(r->cover_box, (MEDALLION_SIZE - COVER_PX) / 2, 49);
	lv_obj_set_style_radius(r->cover_box, 14, 0);
	lv_obj_set_style_clip_corner(r->cover_box, true, 0);
	lv_obj_set_style_bg_color(r->cover_box, ui_color_or(0x242424, ui_color_raised()), 0);
	lv_obj_set_style_bg_opa(r->cover_box, sky ? LV_OPA_60 : LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(r->cover_box, 1, 0);
	lv_obj_set_style_border_color(r->cover_box, sky ? ui_color_sky_frame() : ui_color_or(0x404040, ui_color_border()), 0);
	lv_obj_set_style_border_opa(r->cover_box, sky ? LV_OPA_50 : LV_OPA_COVER, 0);
	lv_obj_set_scrollable(r->cover_box, false);
	lv_obj_set_clickable(r->cover_box, true);
	lv_obj_add_event_cb(r->cover_box, on_spin, LV_EVENT_CLICKED, r);

	r->cover_initial = ui_label(r->cover_box, app.font.icon, LV_SYMBOL_AUDIO);
	lv_obj_center(r->cover_initial);
	lv_obj_set_clickable(r->cover_initial, false);

	r->cover_img = lv_image_create(r->cover_box);
	lv_obj_set_clickable(r->cover_img, false);
	lv_obj_set_hidden(r->cover_img, true);

	int lh_m = lv_font_get_line_height(app.font.m);
	int lh_s = lv_font_get_line_height(app.font.s);
	int title_y = 118;
	int meta_y = title_y + lh_m + 1;
	if (meta_y + lh_s > 164)
		meta_y = 164 - lh_s;

	r->title = ui_label(r->medallion, app.font.m, "");
	lv_obj_set_size(r->title, 194, lh_m);
	lv_obj_set_pos(r->title, (MEDALLION_SIZE - 194) / 2, title_y);
	lv_obj_set_style_text_align(r->title, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(r->title, ui_color_text(), 0);
	lv_label_set_long_mode(r->title, LV_LABEL_LONG_MODE_DOTS);

	r->meta = ui_label(r->medallion, app.font.s, "");
	lv_obj_set_size(r->meta, 184, lh_s);
	lv_obj_set_pos(r->meta, (MEDALLION_SIZE - 184) / 2, meta_y);
	lv_obj_set_style_text_align(r->meta, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(r->meta, ui_color_or(0xa8a8a8, ui_color_muted()), 0);
	lv_label_set_long_mode(r->meta, LV_LABEL_LONG_MODE_DOTS);

	r->btn_spin = ui_round_button(r->medallion, LV_SYMBOL_SHUFFLE, 44, on_spin, r);
	lv_obj_set_pos(r->btn_spin, 48, 165);
	style_secondary_btn(r->btn_spin);

	r->btn_play = ui_round_button(r->medallion, LV_SYMBOL_PLAY, 46, on_play, r);
	lv_obj_set_pos(r->btn_play, 95, 171);
	lv_obj_align(lv_obj_get_child(r->btn_play, 0), LV_ALIGN_CENTER, 2, 0);

	r->btn_queue = ui_round_button(r->medallion, LV_SYMBOL_PLUS, 44, on_queue, r);
	lv_obj_set_pos(r->btn_queue, 144, 165);
	style_secondary_btn(r->btn_queue);

	r->filter.kind = ROULETTE_FILTER_ALL;
	load_reservoir(r);

	app_listen(r->scr, EV_COVER | EV_DB | EV_SYS | EV_SETTINGS, on_event, r);
	lv_obj_add_event_cb(r->scr, on_delete, LV_EVENT_DELETE, r);
	return r->scr;
}

static bool back(lv_obj_t *scr)
{
	struct roulette_ui *r = lv_obj_get_user_data(scr);

	if (r) {
		r->scan_cancelled = true;
		stop_anim(r, false);
	}
	return false;
}

static void shown(lv_obj_t *scr)
{
	struct roulette_ui *r = lv_obj_get_user_data(scr);

	if (!r)
		return;
	if (!r->reservoir->count && app.mpd.connected)
		load_reservoir(r);
	else
		update_cover_image(r);
}

static const char *describe(lv_obj_t *scr, int *level)
{
	struct roulette_ui *r = lv_obj_get_user_data(scr);

	*level = 1;
	return r ? roulette_filter_name(r->filter.kind) : "All";
}

bool roulette_handle_key(uint32_t lv_key)
{
	struct roulette_ui *r = active_ui();

	if (!r)
		return false;
	if (lv_key == LV_KEY_LEFT) {
		cycle_filter(r, -1);
		return true;
	}
	if (lv_key == LV_KEY_RIGHT) {
		cycle_filter(r, 1);
		return true;
	}
	if (lv_key == LV_KEY_ENTER || lv_key == ' ') {
		start_spin(r, 1, 0);
		return true;
	}
	return false;
}

bool roulette_handle_wheel(int delta)
{
	struct roulette_ui *r = active_ui();

	if (!r || !delta)
		return false;
	start_spin(r, delta > 0 ? 1 : -1, 0);
	return true;
}

const struct screen_ops scr_roulette = {
	.name = "roulette",
	.create = create,
	.back = back,
	.shown = shown,
	.describe = describe,
};
