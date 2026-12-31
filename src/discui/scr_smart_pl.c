/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Smart Playlists UI screen (Open Sky + discfw-dark compatible).
 */
#include "scr_smart_pl.h"
#include "lang.h"
#include "mpdc.h"
#include "smart_pl.h"

#include <disc/settings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SP_STREAM_WINDOW 250u
#define SP_ACTION_ROWS 3

enum sp_mode {
	SP_RULES = 0,
	SP_BUILDING = 1,
	SP_RESULTS = 2,
};

struct smart_scr {
	lv_obj_t *scr, *title, *list;
	lv_obj_t *prog_box, *prog_status, *prog_bar, *prog_detail, *cancel_btn;
	enum sp_mode mode;
	enum smart_pl_rule active_rule;
	struct smart_pl_builder builder;
	struct smart_pl_list result;
	lv_timer_t *timer;
	unsigned cursor;
	unsigned total_songs;
	unsigned gen;
	int target_idx;
	bool building;
	volatile bool cancel_req;
};

static void enter_rules(struct smart_scr *s);
static void enter_results(struct smart_scr *s);

static void stop_stream(struct smart_scr *s)
{
	if (s->timer) {
		lv_timer_delete(s->timer);
		s->timer = NULL;
	}
	if (s->building) {
		struct smart_pl_list discarded;
		smart_pl_cancel(&s->builder);
		smart_pl_finish(&s->builder, &discarded);
		smart_pl_list_free(&discarded);
		s->building = false;
	}
}

static uint64_t next_seed(struct smart_scr *s)
{
	uint64_t v = (uint64_t)mono_ms() ^ ((uint64_t)getpid() << 32) ^ ((uint64_t)++s->gen << 16);
	return v ? v : 1ULL;
}

static void sync_mode(struct smart_scr *s)
{
	const struct smart_pl_rule_info *info = smart_pl_rule_info(s->active_rule);
	bool show_prog = s->mode == SP_BUILDING;

	lv_obj_set_hidden(s->list, show_prog);
	lv_obj_set_hidden(s->prog_box, !show_prog);
	if (s->mode == SP_RULES) {
		lv_label_set_text(s->title, tr("Smart Playlists"));
		lv_obj_set_clickable(s->title, false);
	} else {
		lv_label_set_text(s->title, info ? tr(info->name) : tr("Smart Playlists"));
		lv_obj_set_clickable(s->title, s->mode == SP_RESULTS && s->result.count > 0);
	}
}

static void enter_rules(struct smart_scr *s)
{
	stop_stream(s);
	s->cancel_req = false;
	s->mode = SP_RULES;
	sync_mode(s);
	vlist_set_empty(s->list, "");
	vlist_reload(s->list);
	vlist_scroll_to(s->list, 0, false);
}

static void enter_results(struct smart_scr *s)
{
	stop_stream(s);
	s->cancel_req = false;
	s->mode = SP_RESULTS;
	sync_mode(s);
	vlist_set_empty(s->list, "No matching songs");
	vlist_reload(s->list);
	vlist_scroll_to(s->list, 0, false);
}

static void update_progress_ui(struct smart_scr *s)
{
	int matched = s->builder.count;

	if (s->total_songs > 0) {
		int pct = (int)((uint64_t)s->builder.scanned * 100u / s->total_songs);
		if (pct > 100)
			pct = 100;
		lv_bar_set_value(s->prog_bar, pct, LV_ANIM_OFF);
		lv_label_set_text_fmt(s->prog_detail, tr("Scanning %zu / %u (%d matched)"),
				      s->builder.scanned, s->total_songs, matched);
	} else {
		lv_bar_set_value(s->prog_bar, (int)((s->cursor / SP_STREAM_WINDOW * 12u) % 100u), LV_ANIM_OFF);
		lv_label_set_text_fmt(s->prog_detail, tr("Scanning %zu (%d matched)"),
				      s->builder.scanned, matched);
	}
}

static void handle_build_status(struct smart_scr *s, enum smart_pl_status st)
{
	switch (st) {
	case SMART_PL_DONE:
	case SMART_PL_EMPTY:
		enter_results(s);
		break;
	case SMART_PL_CANCELLED:
		ui_toast("Cancelled");
		enter_rules(s);
		break;
	case SMART_PL_UNAVAILABLE:
		ui_toast("Music service not running");
		enter_rules(s);
		break;
	case SMART_PL_FAILED:
	default:
		ui_toast("Could not build smart playlist");
		enter_rules(s);
		break;
	}
}

static void stream_step_cb(lv_timer_t *t)
{
	struct smart_scr *s = lv_timer_get_user_data(t);
	struct mpd_connection *c;
	struct mpd_song *song;
	unsigned got = 0;

	if (s->cancel_req) {
		enum smart_pl_status st;
		lv_timer_delete(s->timer);
		s->timer = NULL;
		s->building = false;
		smart_pl_cancel(&s->builder);
		st = smart_pl_finish(&s->builder, &s->result);
		handle_build_status(s, st);
		return;
	}
	c = mpdc();
	if (!c || !app.mpd.connected) {
		lv_timer_delete(s->timer);
		s->timer = NULL;
		s->building = false;
		smart_pl_cancel(&s->builder);
		smart_pl_finish(&s->builder, &s->result);
		smart_pl_list_free(&s->result);
		handle_build_status(s, SMART_PL_UNAVAILABLE);
		return;
	}
	/* Stream bounded window without MPD `sort` to keep RAM safe on 54k+ libraries. */
	if (!mpd_search_db_songs(c, true) ||
	    !mpd_search_add_expression(c, "(base \"\")") ||
	    !mpd_search_add_window(c, s->cursor, s->cursor + SP_STREAM_WINDOW) ||
	    !mpd_search_commit(c)) {
		mpdc_check("smart_pl");
		lv_timer_delete(s->timer);
		s->timer = NULL;
		s->building = false;
		smart_pl_cancel(&s->builder);
		smart_pl_finish(&s->builder, &s->result);
		smart_pl_list_free(&s->result);
		handle_build_status(s, SMART_PL_FAILED);
		return;
	}
	while ((song = mpd_recv_song(c))) {
		struct smart_pl_song sp = {
			.uri = mpd_song_get_uri(song),
			.title = mpd_song_get_tag(song, MPD_TAG_TITLE, 0),
			.artist = mpd_song_get_tag(song, MPD_TAG_ARTIST, 0),
			.album = mpd_song_get_tag(song, MPD_TAG_ALBUM, 0),
			.date = mpd_song_get_tag(song, MPD_TAG_DATE, 0),
			.duration_ms = mpd_song_get_duration_ms(song),
			.last_modified = (int64_t)mpd_song_get_last_modified(song),
			.added = (int64_t)mpd_song_get_added(song),
		};
#if LIBMPDCLIENT_CHECK_VERSION(2, 20, 0)
		const struct mpd_audio_format *af = mpd_song_get_audio_format(song);
		if (af) {
			sp.sample_rate = af->sample_rate;
			sp.bits = af->bits;
		}
#endif
		if (!sp.artist || !sp.artist[0])
			sp.artist = mpd_song_get_tag(song, MPD_TAG_ALBUM_ARTIST, 0);
		(void)smart_pl_feed(&s->builder, &sp);
		mpd_song_free(song);
		got++;
	}
	sysc_alive();
	if (!mpdc_check("smart_pl")) {
		lv_timer_delete(s->timer);
		s->timer = NULL;
		s->building = false;
		smart_pl_cancel(&s->builder);
		smart_pl_finish(&s->builder, &s->result);
		smart_pl_list_free(&s->result);
		handle_build_status(s, SMART_PL_FAILED);
		return;
	}
	s->cursor += got;
	update_progress_ui(s);
	if (s->cancel_req || got < SP_STREAM_WINDOW) {
		enum smart_pl_status st;
		lv_timer_delete(s->timer);
		s->timer = NULL;
		s->building = false;
		st = smart_pl_finish(&s->builder, &s->result);
		handle_build_status(s, st);
	}
}

static void build_favs_unplayed(struct smart_scr *s)
{
	const char **favs = NULL;
	char **uris = NULL;
	int n_favs, n_uris = 0, got;
	struct smart_pl_opts opts = { .max_tracks = SMART_PL_MAX_TRACKS };
	enum smart_pl_status st;
	struct items items = { 0 };

	n_favs = favs_uris(FAVS_FAVORITES, &favs);
	st = smart_pl_filter_favs(favs, n_favs, &opts, &uris, &n_uris);
	free(favs);
	if (st == SMART_PL_EMPTY) {
		s->result.rule = SMART_PL_FAVS_UNPLAYED;
		s->result.status = SMART_PL_EMPTY;
		enter_results(s);
		return;
	}
	if (st != SMART_PL_DONE) {
		handle_build_status(s, st);
		return;
	}
	if (!app.mpd.connected) {
		for (int i = 0; i < n_uris; i++)
			free(uris[i]);
		free(uris);
		handle_build_status(s, SMART_PL_UNAVAILABLE);
		return;
	}
	got = mpdc_songs_by_uri((const char *const *)uris, n_uris, &items);
	for (int i = 0; i < n_uris; i++)
		free(uris[i]);
	free(uris);
	if (got < 0) {
		items_free(&items);
		handle_build_status(s, SMART_PL_FAILED);
		return;
	}
	if (items.n == 0) {
		items_free(&items);
		s->result.rule = SMART_PL_FAVS_UNPLAYED;
		s->result.status = SMART_PL_EMPTY;
		enter_results(s);
		return;
	}
	int n = items.n < SMART_PL_MAX_TRACKS ? items.n : SMART_PL_MAX_TRACKS;
	s->result.entries = calloc((size_t)n, sizeof(*s->result.entries));
	if (!s->result.entries) {
		items_free(&items);
		handle_build_status(s, SMART_PL_FAILED);
		return;
	}
	for (int i = 0; i < n; i++) {
		struct smart_pl_entry *e = &s->result.entries[i];
		const struct item *it = &items.v[i];
		snprintf(e->uri, sizeof(e->uri), "%.*s", (int)sizeof(e->uri) - 1, it->uri ? it->uri : "");
		snprintf(e->title, sizeof(e->title), "%.*s", (int)sizeof(e->title) - 1, it->title ? it->title : "");
		snprintf(e->artist, sizeof(e->artist), "%.*s", (int)sizeof(e->artist) - 1, it->artist ? it->artist : "");
		snprintf(e->album, sizeof(e->album), "%.*s", (int)sizeof(e->album) - 1, it->album ? it->album : "");
		e->duration_ms = it->dur_ms;
		e->timestamp = it->added;
		e->seq = (uint64_t)(i + 1);
	}
	s->result.rule = SMART_PL_FAVS_UNPLAYED;
	s->result.count = n;
	s->result.cap = n;
	s->result.scanned = (size_t)n_favs;
	s->result.matched = (size_t)n;
	s->result.status = SMART_PL_DONE;
	items_free(&items);
	enter_results(s);
}

static void start_rule(struct smart_scr *s, enum smart_pl_rule rule)
{
	struct smart_pl_opts opts = {
		.max_tracks = SMART_PL_MAX_TRACKS,
		.seed = next_seed(s),
		.cancel = &s->cancel_req,
	};
	unsigned albums = 0, artists = 0;
	unsigned long upd = 0, play = 0;

	stop_stream(s);
	smart_pl_list_free(&s->result);
	s->active_rule = rule;
	s->cancel_req = false;
	if (!app.mpd.connected) {
		ui_toast("Music service not running");
		return;
	}
	if (rule == SMART_PL_FAVS_UNPLAYED) {
		build_favs_unplayed(s);
		return;
	}
	s->total_songs = 0;
	if (!mpdc_stats(&s->total_songs, &albums, &artists, &upd, &play))
		s->total_songs = 0;
	if (!smart_pl_begin(&s->builder, rule, &opts)) {
		ui_toast("Could not build smart playlist");
		return;
	}
	s->building = true;
	s->cursor = 0;
	s->mode = SP_BUILDING;
	sync_mode(s);
	lv_bar_set_value(s->prog_bar, 0, LV_ANIM_OFF);
	lv_label_set_text(s->prog_detail, tr("Scanning…"));
	s->timer = lv_timer_create(stream_step_cb, 10, s);
}

static void play_results(struct smart_scr *s, int start, bool shuffle)
{
	const struct smart_pl_rule_info *info = smart_pl_rule_info(s->result.rule);
	char *uris[SMART_PL_MAX_TRACKS];
	char origin[128];
	int n = s->result.count;

	if (n <= 0) {
		ui_toast("No matching songs");
		return;
	}
	if (n > SMART_PL_MAX_TRACKS)
		n = SMART_PL_MAX_TRACKS;
	for (int i = 0; i < n; i++)
		uris[i] = s->result.entries[i].uri;
	snprintf(origin, sizeof(origin), "smart:%s", info ? info->name : "Smart");
	mpdc_set_order(shuffle ? "random" : set_get("play.order"));
	if (mpdc_play_uris(uris, n, shuffle ? -1 : start, origin) == 0)
		nav_push(&scr_np, NULL);
}

static int save_via_mpdc(const char *name, char *const *uris, int n, void *ctx)
{
	(void)ctx;
	return mpdc_playlist_create(name, uris, n);
}

static void save_named(const char *text, void *ctx)
{
	struct smart_scr *s = ctx;

	if (!text[0])
		return;
	if (strchr(text, '/') || !strcmp(text, ".") || !strcmp(text, "..")) {
		ui_toast("Invalid name");
		return;
	}
	if (smart_pl_save_with(&s->result, text, save_via_mpdc, NULL) == SMART_PL_DONE)
		ui_toast("Saved");
}

static void prompt_save(struct smart_scr *s)
{
	const struct smart_pl_rule_info *info = smart_pl_rule_info(s->result.rule);

	if (!s->result.count)
		return;
	ui_text_input(tr("Save as playlist"), info ? info->default_playlist_name : "Smart Playlist",
		      false, save_named, s);
}

static int count(void *ctx)
{
	struct smart_scr *s = ctx;

	if (s->mode == SP_RULES)
		return smart_pl_rule_count();
	if (s->mode == SP_RESULTS)
		return s->result.count ? s->result.count + SP_ACTION_ROWS : 0;
	return 0;
}

static const char *rule_icon(enum smart_pl_rule r)
{
	switch (r) {
	case SMART_PL_RECENTLY_ADDED: return LV_SYMBOL_PLUS;
	case SMART_PL_FAVS_UNPLAYED:  return LV_SYMBOL_OK;
	case SMART_PL_HIRES:          return LV_SYMBOL_AUDIO;
	case SMART_PL_QUICK_TRACKS:   return LV_SYMBOL_NEXT;
	case SMART_PL_90S:            return LV_SYMBOL_SD_CARD;
	case SMART_PL_FORGOTTEN_GEMS: return LV_SYMBOL_SHUFFLE;
	default:                      return LV_SYMBOL_LIST;
	}
}

static void row(void *ctx, int idx, struct vrow *r)
{
	struct smart_scr *s = ctx;

	if (s->mode == SP_RULES) {
		const struct smart_pl_rule_info *info = smart_pl_rule_info((enum smart_pl_rule)idx);
		if (!info)
			return;
		r->icon = rule_icon(info->rule);
		r->icon_tint = true;
		r->icon_color = ui_color_icon_playlist();
		snprintf(r->text, sizeof(r->text), "%s", tr(info->name));
		snprintf(r->sub, sizeof(r->sub), "%s", tr(info->desc));
		return;
	}
	if (s->mode != SP_RESULTS || !s->result.count)
		return;
	if (idx == 0) {
		r->icon = LV_SYMBOL_PLAY;
		r->icon_tint = true;
		r->icon_color = app.accent;
		r->accent_tint = true;
		snprintf(r->text, sizeof(r->text), "%s", tr("Play all"));
		snprintf(r->sub, sizeof(r->sub), tr(s->result.count == 1 ? "%d track" : "%d tracks"),
			 s->result.count);
		return;
	}
	if (idx == 1) {
		r->icon = LV_SYMBOL_SHUFFLE;
		r->icon_tint = true;
		r->icon_color = ui_color_icon_playlist();
		snprintf(r->text, sizeof(r->text), "%s", tr("Shuffle"));
		snprintf(r->sub, sizeof(r->sub), "%s", tr("Play in random order"));
		return;
	}
	if (idx == 2) {
		r->icon = LV_SYMBOL_FILE;
		r->icon_tint = true;
		r->icon_color = ui_color_icon_playlist();
		snprintf(r->text, sizeof(r->text), "%s", tr("Save as playlist…"));
		snprintf(r->sub, sizeof(r->sub), "%s", tr("Save to Playlists"));
		return;
	}
	int ti = idx - SP_ACTION_ROWS;
	if (ti < 0 || ti >= s->result.count)
		return;
	const struct smart_pl_entry *e = &s->result.entries[ti];
	char buf[160];

	smart_pl_entry_label(e, buf, sizeof(buf));
	snprintf(r->text, sizeof(r->text), "%s", buf);
	if (e->artist[0] && e->album[0])
		snprintf(r->sub, sizeof(r->sub), "%.75s · %.75s", e->artist, e->album);
	else
		snprintf(r->sub, sizeof(r->sub), "%.*s", (int)sizeof(r->sub) - 1,
			 e->artist[0] ? e->artist : e->album);
	if (e->duration_ms)
		fmt_time(r->right, sizeof(r->right), e->duration_ms);
	r->active = !strcmp(e->uri, app.mpd.cur.uri);
}

static void click(void *ctx, int idx)
{
	struct smart_scr *s = ctx;

	if (s->mode == SP_RULES) {
		if (idx >= 0 && idx < smart_pl_rule_count())
			start_rule(s, (enum smart_pl_rule)idx);
		return;
	}
	if (s->mode != SP_RESULTS || !s->result.count)
		return;
	if (idx == 0) {
		play_results(s, 0, false);
	} else if (idx == 1) {
		play_results(s, -1, true);
	} else if (idx == 2) {
		prompt_save(s);
	} else {
		int ti = idx - SP_ACTION_ROWS;
		if (ti >= 0 && ti < s->result.count && !np_continue(!strcmp(s->result.entries[ti].uri, app.mpd.cur.uri)))
			play_results(s, ti, false);
	}
}

static void track_menu_picked(int choice, void *ctx)
{
	struct smart_scr *s = ctx;
	int ti = s->target_idx;
	const struct smart_pl_entry *e;
	char *uri;
	int added;

	if (s->mode != SP_RESULTS || ti < 0 || ti >= s->result.count)
		return;
	e = &s->result.entries[ti];
	switch (choice) {
	case 0:
		play_results(s, ti, false);
		break;
	case 1:
		ui_play_next(e->uri);
		break;
	case 2:
		uri = (char *)e->uri;
		added = mpdc_append_uris(&uri, 1);
		mpdc_append_report(added, 1);
		break;
	case 3:
		favs_toggle(e->uri);
		break;
	}
}

static void hold(void *ctx, int idx)
{
	struct smart_scr *s = ctx;
	const struct smart_pl_entry *e;
	const char *items[4];
	char buf[160];
	int ti;

	if (s->mode != SP_RESULTS || idx < SP_ACTION_ROWS)
		return;
	ti = idx - SP_ACTION_ROWS;
	if (ti >= s->result.count)
		return;
	s->target_idx = ti;
	e = &s->result.entries[ti];
	items[0] = tr("Play from here");
	items[1] = tr("Play next");
	items[2] = tr("Add to queue");
	items[3] = tr(favs_label(e->uri));
	ui_menu(smart_pl_entry_label(e, buf, sizeof(buf)), items, 4, track_menu_picked, s);
}

static const struct vlist_ops ops = {
	.count = count,
	.row = row,
	.click = click,
	.hold = hold,
};

static void title_menu_picked(int choice, void *ctx)
{
	struct smart_scr *s = ctx;

	if (s->mode != SP_RESULTS || !s->result.count)
		return;
	if (choice == 0)
		play_results(s, 0, false);
	else if (choice == 1)
		play_results(s, -1, true);
	else if (choice == 2)
		prompt_save(s);
}

static void title_click(lv_event_t *e)
{
	struct smart_scr *s = lv_event_get_user_data(e);
	const struct smart_pl_rule_info *info = smart_pl_rule_info(s->active_rule);
	const char *items[3] = { tr("Play all"), tr("Shuffle"), tr("Save as playlist…") };

	if (s->mode != SP_RESULTS || !s->result.count)
		return;
	ui_menu(info ? tr(info->name) : tr("Smart Playlists"), items, 3, title_menu_picked, s);
}

static void on_cancel_btn(lv_event_t *e)
{
	struct smart_scr *s = lv_event_get_user_data(e);

	s->cancel_req = true;
}

static void on_event(uint32_t evs, void *ctx)
{
	struct smart_scr *s = ctx;

	(void)evs;
	if (s->mode == SP_RESULTS)
		vlist_refresh(s->list);
}

static void on_delete(lv_event_t *e)
{
	struct smart_scr *s = lv_event_get_user_data(e);

	stop_stream(s);
	smart_pl_list_free(&s->result);
	free(s);
}

static lv_obj_t *create(void *arg)
{
	struct smart_scr *s = calloc(1, sizeof(*s));

	(void)arg;
	if (!s)
		return NULL;
	s->scr = ui_screen(tr("Smart Playlists"), &s->title);
	lv_obj_set_user_data(s->scr, s);
	lv_obj_set_ext_click_area(s->title, 12);
	lv_obj_add_event_cb(s->title, title_click, LV_EVENT_CLICKED, s);

	s->list = vlist_create(s->scr, &ops, s);
	lv_obj_set_size(s->list, SCR_W, SCR_H - CONTENT_Y);
	lv_obj_set_pos(s->list, 0, CONTENT_Y);

	s->prog_box = lv_obj_create(s->scr);
	lv_obj_remove_style_all(s->prog_box);
	lv_obj_set_size(s->prog_box, 260, 210);
	lv_obj_align(s->prog_box, LV_ALIGN_CENTER, 0, 14);
	lv_obj_set_scrollable(s->prog_box, false);
	if (ui_theme_is_opensky())
		discui_opensky_style_glass_card(s->prog_box, 18);

	s->prog_status = ui_label(s->prog_box, app.font.m, tr("Building playlist…"));
	lv_obj_set_width(s->prog_status, 232);
	lv_obj_set_style_text_align(s->prog_status, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(s->prog_status, ui_color_text(), 0);
	lv_obj_align(s->prog_status, LV_ALIGN_TOP_MID, 0, 26);

	s->prog_bar = lv_bar_create(s->prog_box);
	lv_obj_set_size(s->prog_bar, 200, 10);
	lv_bar_set_range(s->prog_bar, 0, 100);
	lv_obj_set_style_bg_color(s->prog_bar, ui_color_or(0x303030, ui_color_border()), LV_PART_MAIN);
	lv_obj_set_style_bg_opa(s->prog_bar, LV_OPA_50, LV_PART_MAIN);
	lv_obj_set_style_bg_color(s->prog_bar, app.accent, LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(s->prog_bar, LV_OPA_COVER, LV_PART_INDICATOR);
	lv_obj_set_style_radius(s->prog_bar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
	lv_obj_set_style_radius(s->prog_bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
	lv_obj_align(s->prog_bar, LV_ALIGN_CENTER, 0, -14);

	s->prog_detail = ui_label(s->prog_box, app.font.s, tr("Scanning…"));
	lv_obj_set_width(s->prog_detail, 232);
	lv_obj_set_style_text_align(s->prog_detail, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(s->prog_detail, ui_color_or(0x9a9a9a, ui_color_muted()), 0);
	lv_obj_align(s->prog_detail, LV_ALIGN_CENTER, 0, 18);

	s->cancel_btn = ui_text_button(s->prog_box, "Cancel", on_cancel_btn, s);
	lv_obj_set_size(s->cancel_btn, 128, 36);
	lv_obj_align(s->cancel_btn, LV_ALIGN_BOTTOM_MID, 0, -18);
	if (ui_theme_is_opensky())
		discui_opensky_style_dialog_btn(s->cancel_btn, false);

	enter_rules(s);
	app_listen(s->scr, EV_SONG, on_event, s);
	lv_obj_add_event_cb(s->scr, on_delete, LV_EVENT_DELETE, s);
	return s->scr;
}

static bool back(lv_obj_t *scr)
{
	struct smart_scr *s = lv_obj_get_user_data(scr);

	if (!s)
		return false;
	if (s->mode == SP_BUILDING) {
		s->cancel_req = true;
		enter_rules(s);
		return true;
	}
	if (s->mode == SP_RESULTS) {
		smart_pl_list_free(&s->result);
		enter_rules(s);
		return true;
	}
	return false;
}

static const char *describe(lv_obj_t *scr, int *level)
{
	struct smart_scr *s = lv_obj_get_user_data(scr);
	const struct smart_pl_rule_info *info;

	*level = s && s->mode != SP_RULES ? 2 : 1;
	if (!s || s->mode == SP_RULES)
		return "Smart Playlists";
	info = smart_pl_rule_info(s->active_rule);
	return info ? info->name : "Smart Playlists";
}

const struct screen_ops scr_smart_pl = {
	.name = "smart_pl",
	.create = create,
	.back = back,
	.describe = describe,
};
