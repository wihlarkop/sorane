#include "mpdc.h"
#include "ui.h"
#include "lang.h"

#include <ctype.h>
#include <disc/lyrics.h>
#include <disc/settings.h>
#include <disc/text.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LEAD_MS 150
#define HOLD_MS 4000
#define TAP_GUARD_MS 200
#define SEEK_GUARD_MS 300
#define LIST_W 252
#define ROW_W 240
#define LINE_W 220
#define LIST_Y 60
#define LIST_H 240
#define INFO_W 262
#define INFO_Y 74
#define INFO_H 226

struct sky_lyr {
	lv_obj_t *root, *scrim, *title, *tv, *t_lyr, *t_info, *list, *note;
	lv_obj_t *info_artist, *info_list, *info_empty, *dots, *dot[2];
	lv_timer_t *timer;
	const struct lyr_found *lyr;
	int cur, page, press_x, press_y, swipe_x, swipe_y, swipe_scroll;
	bool closed, synced, user_swiped, opened_for_info, auto_scrolling;
	int64_t scroll_at, hold_until, seek_guard_until;
};

static struct sky_lyr *open_view;
static bool holding;

static int64_t now(void)
{
	return mono_ms();
}

static int tile_idx(int page)
{
	return page == 1 ? 0 : 1;
}

static int page_from_scroll(int sx)
{
	return sx > SCR_W / 2 ? 0 : 1;
}

static bool has_lyrics(void)
{
	return lyrics_current() != NULL || lyrics_pending();
}

static bool following(struct sky_lyr *v)
{
	return !v->closed && v->page == 1 && v->lyr && v->synced && app.mpd.state == PS_PLAY && app.sys.screen_on;
}

static void hold_update(struct sky_lyr *v)
{
	bool want = set_get_bool("ui.lyrics_awake") && !v->closed && v->page == 1 && v->lyr && app.mpd.state == PS_PLAY;

	if (want == holding)
		return;
	holding = want;
	sysc_send("screen %s", want ? "hold" : "release");
}

static void style_dots(struct sky_lyr *v)
{
	for (int i = 0; i < 2; i++) {
		bool active = (i == 0 && v->page == 1) || (i == 1 && v->page == 0);
		lv_obj_set_size(v->dot[i], active ? 8 : 6, active ? 8 : 6);
		lv_obj_set_style_bg_color(v->dot[i], ui_color_sky_frame(), 0);
		lv_obj_set_style_bg_opa(v->dot[i], active ? LV_OPA_COVER : LV_OPA_40, 0);
	}
}

static const lv_font_t *pick_font(const char *text, bool active, int w)
{
	const lv_font_t *fonts[] = { app.font.l, app.font.m, app.font.s };
	lv_point_t sz;

	if (!active)
		return app.font.s;
	for (int i = 0; i < 2; i++) {
		int lh = lv_font_get_line_height(fonts[i]);
		lv_text_get_size(&sz, text, fonts[i], 0, 0, w, LV_TEXT_FLAG_NONE);
		if (sz.y <= lh * (i == 0 ? 3 : 4))
			return fonts[i];
	}
	return app.font.s;
}

static void style_pill(lv_obj_t *row, bool active, lv_opa_t scale)
{
	bool dark = ui_theme_is_dark();

	if (active) {
		lv_opa_t bg = (lv_opa_t)(((dark ? 32 : 28) * (int)scale + 127) / 255);
		lv_opa_t bd = (lv_opa_t)(((dark ? 48 : 38) * (int)scale + 127) / 255);
		lv_opa_t sh = (lv_opa_t)(((dark ? 30 : 22) * (int)scale + 127) / 255);

		lv_obj_set_style_radius(row, 18, 0);
		lv_obj_set_style_bg_color(row, ui_color_sky_frame(), 0);
		lv_obj_set_style_bg_opa(row, bg, 0);
		lv_obj_set_style_border_width(row, bd ? 1 : 0, 0);
		lv_obj_set_style_border_color(row, ui_color_sky_frame(), 0);
		lv_obj_set_style_border_opa(row, bd, 0);
		lv_obj_set_style_shadow_width(row, sh ? 10 : 0, 0);
		lv_obj_set_style_shadow_spread(row, 0, 0);
		lv_obj_set_style_shadow_color(row, ui_color_sky_frame(), 0);
		lv_obj_set_style_shadow_opa(row, sh, 0);
	} else {
		lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
		lv_obj_set_style_border_width(row, 0, 0);
		lv_obj_set_style_shadow_width(row, 0, 0);
		lv_obj_set_style_shadow_opa(row, LV_OPA_TRANSP, 0);
	}
}

static void style_line(struct sky_lyr *v, int i, bool active)
{
	lv_obj_t *row, *lbl;
	const char *t;

	if (i < 0 || i >= (int)lv_obj_get_child_count(v->list))
		return;
	row = lv_obj_get_child(v->list, i);
	lbl = lv_obj_get_child(row, 0);
	t = lv_label_get_text(lbl);
	lv_obj_set_style_text_font(lbl, pick_font(t, active, LINE_W), 0);
	lv_obj_set_style_text_color(lbl, ui_color_sky_frame(), 0);
	style_pill(row, active && v->synced, LV_OPA_COVER);
}

static void fade_lines(struct sky_lyr *v)
{
	uint32_t n = lv_obj_get_child_count(v->list);
	lv_area_t pa;

	lv_obj_get_coords(v->list, &pa);
	for (uint32_t i = 0; i < n; i++) {
		lv_obj_t *row = lv_obj_get_child(v->list, i);
		lv_obj_t *lbl = lv_obj_get_child(row, 0);
		lv_area_t la;
		int cy, d;
		lv_opa_t opa;
		bool is_cur = v->synced && (int)i == v->cur;

		lv_obj_get_coords(lbl, &la);
		if (la.y2 - la.y1 <= pa.y2 - pa.y1 && (la.y1 < pa.y1 + 1 || la.y2 > pa.y2 - 1)) {
			lv_obj_set_style_text_opa(lbl, LV_OPA_TRANSP, 0);
			if (is_cur)
				style_pill(row, true, LV_OPA_TRANSP);
			continue;
		}
		cy = (la.y1 + la.y2) / 2;
		d = abs(cy - SCR_R);
		if (!v->synced) {
			opa = d <= 70 ? LV_OPA_COVER : (lv_opa_t)LV_MAX(150, 255 - (d - 70) * 105 / 45);
		} else if (is_cur) {
			opa = d <= 72 ? LV_OPA_COVER : (lv_opa_t)LV_MAX(180, 255 - (d - 72) * 75 / 40);
		} else {
			opa = d <= 30 ? 185 : (lv_opa_t)LV_MAX(125, 185 - (d - 30) * 60 / 75);
		}
		lv_obj_set_style_text_opa(lbl, opa, 0);
		if (is_cur)
			style_pill(row, true, opa);
	}
}

static void center_on(struct sky_lyr *v, int i, bool anim)
{
	lv_area_t la, pa;
	lv_obj_t *row;

	if (i < 0 || i >= (int)lv_obj_get_child_count(v->list))
		return;
	row = lv_obj_get_child(v->list, i);
	lv_obj_get_coords(row, &la);
	lv_obj_get_coords(v->list, &pa);
	v->auto_scrolling = true;
	lv_obj_scroll_to_y(v->list, lv_obj_get_scroll_y(v->list) + (la.y1 + la.y2) / 2 - (pa.y1 + pa.y2) / 2,
			   anim ? LV_ANIM_ON : LV_ANIM_OFF);
	v->auto_scrolling = false;
}

static int line_at(const struct lyrics *l, unsigned ms)
{
	int lo = 0, hi = l->n - 1, r = -1;

	while (lo <= hi) {
		int m = (lo + hi) / 2;
		if (l->v[m].ms <= ms)
			r = m, lo = m + 1;
		else
			hi = m - 1;
	}
	return r;
}

static void activate_line(struct sky_lyr *v, int i, bool force_scroll, bool anim)
{
	if (i != v->cur) {
		style_line(v, v->cur, false);
		style_line(v, i, true);
		v->cur = i;
		lv_obj_update_layout(v->list);
		if (now() >= v->hold_until)
			center_on(v, i < 0 ? 0 : i, anim && app.sys.screen_on);
	} else if (force_scroll && now() >= v->hold_until) {
		center_on(v, i < 0 ? 0 : i, false);
	}
	fade_lines(v);
}

static void follow(struct sky_lyr *v, bool force_scroll)
{
	const struct lyrics *l;
	unsigned e;
	int i;

	if (!v->lyr || !v->synced || v->page != 1)
		return;
	l = &v->lyr->l;
	e = mpd_elapsed_now() + LEAD_MS;
	if (!force_scroll && now() < v->seek_guard_until)
		goto sched;
	i = line_at(l, e);
	activate_line(v, i, force_scroll, v->cur >= 0 && i >= 0 && abs(i - v->cur) <= 3);
sched:
	if (v->timer) {
		int cur = v->cur;
		unsigned next = cur + 1 < l->n ? l->v[cur + 1].ms : e + 1000;
		unsigned wait = next > e ? next - e : 40;
		lv_timer_set_period(v->timer, wait < 40 ? 40 : wait > 1000 ? 1000 : wait);
	}
}

static void tick(lv_timer_t *t)
{
	follow(lv_timer_get_user_data(t), false);
}

static void update_timer(struct sky_lyr *v)
{
	if (following(v)) {
		if (!v->timer)
			v->timer = lv_timer_create(tick, 200, v);
		follow(v, false);
	} else if (v->timer) {
		lv_timer_delete(v->timer);
		v->timer = NULL;
	}
	hold_update(v);
}

static void set_page(struct sky_lyr *v, int p, bool anim)
{
	if (p == 1 && !has_lyrics())
		p = 0;
	v->page = p;
	lv_tileview_set_tile_by_index(v->tv, tile_idx(p), 0, anim ? LV_ANIM_ON : LV_ANIM_OFF);
	style_dots(v);
	update_timer(v);
	if (p == 1)
		follow(v, true);
}

static void show_note(struct sky_lyr *v, const char *text)
{
	lv_label_set_text(v->note, text ? tr(text) : "");
	lv_obj_set_hidden(v->note, !text);
}

static int missing_glyphs(const char *s, const lv_font_t *f, int *letters)
{
	int miss = 0;
	uint32_t cp;
	lv_font_glyph_dsc_t g;

	while ((cp = utf8_next(&s))) {
		if (cp <= ' ' || cp == 0x266a)
			continue;
		(*letters)++;
		miss += !lv_font_get_glyph_dsc(f, &g, cp, 0);
	}
	return miss;
}

static int active_scroll_y(struct sky_lyr *v)
{
	lv_obj_t *s = v->page == 1 ? v->list : v->info_list;
	return s && !lv_obj_is_hidden(s) ? lv_obj_get_scroll_y(s) : 0;
}

static void swipe_pressed(lv_event_t *e)
{
	struct sky_lyr *v = lv_event_get_user_data(e);
	lv_point_t p;

	if (!lv_indev_active())
		return;
	lv_indev_get_point(lv_indev_active(), &p);
	v->swipe_x = p.x;
	v->swipe_y = p.y;
	v->swipe_scroll = active_scroll_y(v);
}

static void swipe_released(lv_event_t *e)
{
	struct sky_lyr *v = lv_event_get_user_data(e);
	lv_point_t p;
	int dx, dy;

	if (v->closed || !lv_indev_active())
		return;
	lv_indev_get_point(lv_indev_active(), &p);
	dx = p.x - v->swipe_x;
	dy = p.y - v->swipe_y;
	if (dy > 45 && dy > abs(dx) && (v->swipe_y < 110 || v->swipe_scroll <= 2))
		ui_modal_close();
}

static void bind_swipe(lv_obj_t *obj, struct sky_lyr *v)
{
	lv_obj_add_event_cb(obj, swipe_pressed, LV_EVENT_PRESSED, v);
	lv_obj_add_event_cb(obj, swipe_released, LV_EVENT_RELEASED, v);
}

static void line_pressed(lv_event_t *e)
{
	struct sky_lyr *v = lv_event_get_user_data(e);
	lv_point_t p;

	swipe_pressed(e);
	if (lv_indev_active()) {
		lv_indev_get_point(lv_indev_active(), &p);
		v->press_x = p.x;
		v->press_y = p.y;
	}
}

static void line_clicked(lv_event_t *e)
{
	struct sky_lyr *v = lv_event_get_user_data(e);
	lv_obj_t *row = lv_event_get_target_obj(e);
	int idx = (int)(intptr_t)lv_obj_get_user_data(row);
	lv_point_t p = { v->press_x, v->press_y };

	if (lv_indev_active())
		lv_indev_get_point(lv_indev_active(), &p);
	if (v->closed || !v->lyr || !v->synced || idx < 0 || idx >= v->lyr->l.n)
		return;
	if (app.mpd.state != PS_PLAY && app.mpd.state != PS_PAUSE)
		return;
	if (lv_obj_is_scrolling(v->list) || lv_obj_is_scrolling(v->tv) || now() - v->scroll_at <= TAP_GUARD_MS)
		return;
	if (abs(p.x - v->press_x) >= 16 || abs(p.y - v->press_y) >= 16)
		return;
	v->hold_until = 0;
	v->seek_guard_until = now() + SEEK_GUARD_MS;
	activate_line(v, idx, true, true);
	mpdc_seek_ms(v->lyr->l.v[idx].ms);
}

static void list_scroll(lv_event_t *e)
{
	struct sky_lyr *v = lv_event_get_user_data(e);

	if (!v->auto_scrolling && lv_indev_active()) {
		v->scroll_at = now();
		if (v->synced)
			v->hold_until = now() + HOLD_MS;
	}
	fade_lines(v);
}

static void tv_scroll(lv_event_t *e)
{
	struct sky_lyr *v = lv_event_get_user_data(e);
	v->scroll_at = now();
}

static void tv_scroll_end(lv_event_t *e)
{
	struct sky_lyr *v = lv_event_get_user_data(e);
	int p = page_from_scroll(lv_obj_get_scroll_x(v->tv));

	if (lv_indev_active() && lv_indev_get_state(lv_indev_active()) == LV_INDEV_STATE_PRESSED)
		return;
	if (p != v->page) {
		v->page = p;
		v->user_swiped = true;
		style_dots(v);
		update_timer(v);
		if (p == 1) {
			v->hold_until = 0;
			follow(v, true);
		}
	}
}

static void dots_clicked(lv_event_t *e)
{
	struct sky_lyr *v = lv_event_get_user_data(e);

	if (!has_lyrics())
		return;
	v->user_swiped = true;
	set_page(v, !v->page, true);
}

static void rebuild_lyrics(struct sky_lyr *v)
{
	const struct lyr_found *f = lyrics_current();
	const lv_font_t *base_font;
	int miss = 0, letters = 0;

	v->lyr = f;
	v->cur = -1;
	v->synced = f && f->l.synced;
	base_font = v->synced ? app.font.s : app.font.m;
	lv_obj_clean(v->list);
	lv_obj_scroll_to_y(v->list, 0, LV_ANIM_OFF);
	if (!f) {
		lv_obj_set_hidden(v->list, true);
		show_note(v, lyrics_pending() ? "Loading lyrics…" : "No lyrics");
		return;
	}
	show_note(v, NULL);
	lv_obj_set_style_pad_top(v->list, v->synced ? LIST_H / 2 - 22 : 12, 0);
	lv_obj_set_style_pad_bottom(v->list, v->synced ? LIST_H / 2 - 22 : 12, 0);
	for (int i = 0; i < f->l.n; i++) {
		const char *t = f->l.v[i].text;
		lv_obj_t *row = lv_obj_create(v->list);
		lv_obj_t *lbl = lv_label_create(row);

		lv_obj_remove_style_all(row);
		lv_obj_set_width(row, ROW_W);
		lv_obj_set_height(row, !v->synced && !t[0] ? 10 : LV_SIZE_CONTENT);
		if (v->synced) {
			lv_obj_set_style_min_height(row, 44, 0);
			lv_obj_set_style_pad_ver(row, 7, 0);
			lv_obj_set_style_pad_hor(row, 10, 0);
			lv_obj_set_style_radius(row, 18, 0);
			lv_obj_set_style_bg_color(row, ui_color_sky_frame(), LV_STATE_PRESSED);
			lv_obj_set_style_bg_opa(row, 48, LV_STATE_PRESSED);
			lv_obj_set_clickable(row, true);
			lv_obj_set_user_data(row, (void *)(intptr_t)i);
			lv_obj_add_event_cb(row, line_pressed, LV_EVENT_PRESSED, v);
			lv_obj_add_event_cb(row, line_clicked, LV_EVENT_SHORT_CLICKED, v);
			lv_obj_add_event_cb(row, swipe_released, LV_EVENT_RELEASED, v);
		} else {
			lv_obj_set_style_pad_ver(row, t[0] ? 2 : 0, 0);
			lv_obj_set_style_pad_hor(row, 10, 0);
			lv_obj_set_clickable(row, false);
			bind_swipe(row, v);
		}
		lv_obj_set_width(lbl, LINE_W);
		lv_label_set_long_mode(lbl, LV_LABEL_LONG_MODE_WRAP);
		lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_set_style_text_font(lbl, base_font, 0);
		lv_obj_set_style_text_color(lbl, ui_color_sky_frame(), 0);
		lv_label_set_text(lbl, v->synced && !t[0] ? "♪" : t);
		lv_obj_center(lbl);
		lv_obj_set_clickable(lbl, false);
		miss += missing_glyphs(t, base_font, &letters);
	}
	lv_obj_set_hidden(v->list, letters && miss * 2 > letters);
	if (letters && miss * 2 > letters)
		show_note(v, "This script can't be shown");
	lv_obj_update_layout(v->list);
	if (v->synced)
		follow(v, true);
	else
		fade_lines(v);
}

static void add_info_row(lv_obj_t *list, const char *label, const char *value)
{
	lv_obj_t *card, *k, *val;
	lv_point_t ks, vs;
	int lh = lv_font_get_line_height(app.font.s);
	int pad_h = 9, gap = 6;
	int inner_w = INFO_W - pad_h * 2 - 2;
	int avail_w;

	if (!value[0])
		return;
	card = lv_obj_create(list);
	lv_obj_remove_style_all(card);
	lv_obj_set_width(card, INFO_W);
	lv_obj_set_height(card, lh + 14);
	lv_obj_set_style_bg_color(card, ui_color_sky_frame(), 0);
	lv_obj_set_style_bg_opa(card, LV_OPA_10, 0);
	lv_obj_set_style_border_width(card, 1, 0);
	lv_obj_set_style_border_color(card, ui_color_sky_frame(), 0);
	lv_obj_set_style_border_opa(card, LV_OPA_20, 0);
	lv_obj_set_style_radius(card, 12, 0);
	lv_obj_set_style_pad_hor(card, pad_h, 0);
	lv_obj_set_style_pad_ver(card, 0, 0);
	lv_obj_set_clickable(card, false);
	lv_obj_set_scrollable(card, false);

	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(card, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(card, gap, 0);

	k = ui_label(card, app.font.s, tr(label));
	lv_obj_set_style_text_color(k, ui_color_sky_frame(), 0);
	lv_obj_set_style_text_opa(k, LV_OPA_70, 0);
	lv_obj_set_clickable(k, false);

	lv_text_get_size(&ks, tr(label), app.font.s, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
	lv_text_get_size(&vs, value, app.font.s, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
	avail_w = inner_w - ks.x - gap;

	val = ui_label(card, app.font.s, value);
	lv_obj_set_style_text_color(val, ui_color_sky_frame(), 0);
	lv_obj_set_clickable(val, false);
	if (avail_w > 0 && vs.x > avail_w) {
		lv_obj_set_size(val, avail_w, lh);
		lv_obj_set_style_text_align(val, LV_TEXT_ALIGN_RIGHT, 0);
		lv_label_set_long_mode(val, LV_LABEL_LONG_MODE_DOTS);
	}
}

static void extract_year(const char *date, char *out, size_t len)
{
	out[0] = 0;
	if (!date[0])
		return;
	if (isdigit((unsigned char)date[0]) && isdigit((unsigned char)date[1]) &&
	    isdigit((unsigned char)date[2]) && isdigit((unsigned char)date[3])) {
		snprintf(out, len, "%.4s", date);
		return;
	}
	snprintf(out, len, "%s", date);
}

static void rebuild_info(struct sky_lyr *v)
{
	const struct song *s = &app.mpd.cur;
	const char *dot = strrchr(s->uri, '.');
	char fmt[12] = "", rate[48] = "", kbps[24] = "", year[32] = "";
	int count;

	if (dot && dot[1] && strlen(dot + 1) < sizeof(fmt)) {
		bool ok = true;
		for (int i = 0; dot[i + 1]; i++) {
			char c = dot[i + 1];
			if (!isalnum((unsigned char)c)) {
				ok = false;
				break;
			}
			fmt[i] = (char)(c >= 'a' && c <= 'z' ? c - 32 : c);
			fmt[i + 1] = 0;
		}
		if (!ok)
			fmt[0] = 0;
	}
	if (app.mpd.rate) {
		int n;
		if (app.mpd.rate % 1000 == 0)
			n = snprintf(rate, sizeof(rate), "%u kHz", app.mpd.rate / 1000);
		else
			n = snprintf(rate, sizeof(rate), "%u.%u kHz", app.mpd.rate / 1000, app.mpd.rate % 1000 / 100);
		if (app.mpd.bits == MPD_SAMPLE_FORMAT_FLOAT)
			snprintf(rate + n, sizeof(rate) - n, " / float");
		else if (app.mpd.bits && app.mpd.bits <= 32)
			snprintf(rate + n, sizeof(rate) - n, " / %u bit", app.mpd.bits);
	}
	if (app.mpd.kbps)
		snprintf(kbps, sizeof(kbps), "%u kbps", app.mpd.kbps);
	extract_year(s->date, year, sizeof(year));

	lv_label_set_text(v->info_artist, s->artist);
	lv_obj_set_hidden(v->info_artist, !s->artist[0]);
	lv_obj_set_pos(v->info_list, (SCR_W - INFO_W) / 2, s->artist[0] ? INFO_Y : 68);
	lv_obj_set_size(v->info_list, INFO_W, INFO_H);

	lv_obj_clean(v->info_list);
	lv_obj_scroll_to_y(v->info_list, 0, LV_ANIM_OFF);
	add_info_row(v->info_list, "Format", fmt);
	add_info_row(v->info_list, "Sample rate", rate);
	add_info_row(v->info_list, "Bitrate", kbps);
	add_info_row(v->info_list, "Album", s->album);
	add_info_row(v->info_list, "Year", year);
	count = (int)lv_obj_get_child_count(v->info_list);
	lv_obj_set_hidden(v->info_list, count == 0);
	lv_obj_set_hidden(v->info_empty, count > 0);
}

static void update_header(struct sky_lyr *v)
{
	const struct song *s = &app.mpd.cur;
	const char *slash = strrchr(s->uri, '/');
	const char *name = slash ? slash + 1 : s->uri;
	const char *title = s->uri[0] ? (s->title[0] ? s->title : name) : tr("Nothing playing");
	lv_label_long_mode_t marquee = ui_marquee_mode(s->uri[0] != 0);

	if (lv_label_get_long_mode(v->title) != marquee)
		lv_label_set_long_mode(v->title, marquee);
	if (strcmp(lv_label_get_text(v->title), title))
		lv_label_set_text(v->title, title);
	lv_obj_set_style_bg_opa(v->scrim, ui_theme_is_dark() ? 115 : 166, 0);
	if (v->synced && v->cur >= 0)
		fade_lines(v);
}

static void update_lyrics(struct sky_lyr *v, bool animate_switch)
{
	bool any = lyrics_current() != NULL;
	bool has = has_lyrics();

	if (lyrics_current() != v->lyr || (!any && (lv_obj_get_child_count(v->list) > 0 || v->lyr)))
		rebuild_lyrics(v);
	else if (!any)
		show_note(v, lyrics_pending() ? "Loading lyrics…" : "No lyrics");

	lv_obj_set_hidden(v->t_lyr, !has);
	lv_obj_set_hidden(v->dots, !has);
	lv_obj_set_scroll_dir(v->tv, has ? LV_DIR_HOR : LV_DIR_NONE);
	lv_obj_update_layout(v->tv);
	if (!has && v->page == 1)
		set_page(v, 0, animate_switch);
	else if (any && v->page == 0 && !v->opened_for_info && !v->user_swiped)
		set_page(v, 1, animate_switch);
	else
		style_dots(v);
	update_timer(v);
}

static void on_event(uint32_t evs, void *ctx)
{
	struct sky_lyr *v = ctx;

	if (v->closed)
		return;
	if (evs & (EV_SONG | EV_SECOND | EV_SETTINGS))
		update_header(v);
	if (evs & (EV_SONG | EV_STATUS))
		rebuild_info(v);
	if (evs & EV_LYRICS)
		update_lyrics(v, true);
	if (evs & EV_STATUS)
		follow(v, false);
	if (evs & (EV_STATUS | EV_SYS | EV_SETTINGS))
		update_timer(v);
}

static void on_closed(void *ctx)
{
	struct sky_lyr *v = ctx;

	v->closed = true;
	if (v->timer) {
		lv_timer_delete(v->timer);
		v->timer = NULL;
	}
	hold_update(v);
	if (open_view == v)
		open_view = NULL;
}

static void on_delete(lv_event_t *e)
{
	struct sky_lyr *v = lv_event_get_user_data(e);

	if (v->timer)
		lv_timer_delete(v->timer);
	v->closed = true;
	hold_update(v);
	if (open_view == v)
		open_view = NULL;
	free(v);
}

void opensky_lyrics_open(int page)
{
	struct sky_lyr *v;
	lv_obj_t *pill;

	if (open_view)
		return;
	v = calloc(1, sizeof(*v));
	v->cur = -1;
	v->page = -1;
	v->opened_for_info = page == 0 && has_lyrics();
	v->root = ui_modal(on_closed, v);
	lv_obj_add_event_cb(v->root, on_delete, LV_EVENT_DELETE, v);
	bind_swipe(v->root, v);

	opensky_sky_create_no_orb(v->root);
	v->scrim = lv_obj_create(v->root);
	lv_obj_remove_style_all(v->scrim);
	lv_obj_set_size(v->scrim, SCR_W, SCR_H);
	lv_obj_set_style_bg_color(v->scrim, ui_color_sky_dim(), 0);
	lv_obj_set_style_bg_opa(v->scrim, ui_theme_is_dark() ? 115 : 166, 0);
	if (v->synced && v->cur >= 0)
		fade_lines(v);
	lv_obj_set_clickable(v->scrim, false);

	pill = lv_obj_create(v->root);
	lv_obj_remove_style_all(pill);
	lv_obj_set_size(pill, 32, 3);
	lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(pill, ui_color_sky_frame(), 0);
	lv_obj_set_style_bg_opa(pill, LV_OPA_40, 0);
	lv_obj_align(pill, LV_ALIGN_TOP_MID, 0, 16);
	lv_obj_set_clickable(pill, false);

	v->title = ui_label(v->root, app.font.s, "");
	lv_obj_set_size(v->title, 156, lv_font_get_line_height(app.font.s));
	lv_obj_set_style_text_align(v->title, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(v->title, ui_marquee_mode(app.mpd.cur.uri[0] != 0));
	lv_obj_set_style_text_color(v->title, ui_color_sky_frame(), 0);
	lv_obj_set_style_text_opa(v->title, LV_OPA_80, 0);
	lv_obj_align(v->title, LV_ALIGN_TOP_MID, 0, 25);
	lv_obj_set_clickable(v->title, false);

	v->tv = lv_tileview_create(v->root);
	lv_obj_set_size(v->tv, SCR_W, SCR_H);
	lv_obj_set_style_bg_opa(v->tv, LV_OPA_TRANSP, 0);
	lv_obj_set_scrollbar_mode(v->tv, LV_SCROLLBAR_MODE_OFF);
	lv_obj_add_event_cb(v->tv, tv_scroll, LV_EVENT_SCROLL, v);
	lv_obj_add_event_cb(v->tv, tv_scroll_end, LV_EVENT_SCROLL_END, v);
	bind_swipe(v->tv, v);

	v->t_lyr = lv_tileview_add_tile(v->tv, 0, 0, LV_DIR_RIGHT);
	v->t_info = lv_tileview_add_tile(v->tv, 1, 0, LV_DIR_LEFT);
	lv_obj_set_scrollable(v->t_lyr, false);
	lv_obj_set_scrollable(v->t_info, false);
	bind_swipe(v->t_lyr, v);
	bind_swipe(v->t_info, v);

	v->list = lv_obj_create(v->t_lyr);
	lv_obj_remove_style_all(v->list);
	lv_obj_set_pos(v->list, (SCR_W - LIST_W) / 2, LIST_Y);
	lv_obj_set_size(v->list, LIST_W, LIST_H);
	lv_obj_set_flex_flow(v->list, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(v->list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_row(v->list, 6, 0);
	lv_obj_set_scroll_dir(v->list, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(v->list, LV_SCROLLBAR_MODE_OFF);
	lv_obj_add_event_cb(v->list, list_scroll, LV_EVENT_SCROLL, v);
	bind_swipe(v->list, v);

	v->note = ui_label(v->t_lyr, app.font.m, "");
	lv_obj_set_width(v->note, 220);
	lv_label_set_long_mode(v->note, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_align(v->note, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(v->note, ui_color_sky_frame(), 0);
	lv_obj_set_style_text_opa(v->note, LV_OPA_80, 0);
	lv_obj_center(v->note);
	lv_obj_set_clickable(v->note, false);

	v->info_artist = ui_label(v->t_info, app.font.s, "");
	lv_obj_set_size(v->info_artist, 200, lv_font_get_line_height(app.font.s));
	lv_obj_set_style_text_align(v->info_artist, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(v->info_artist, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_color(v->info_artist, ui_color_sky_frame(), 0);
	lv_obj_set_style_text_opa(v->info_artist, LV_OPA_70, 0);
	lv_obj_align(v->info_artist, LV_ALIGN_TOP_MID, 0, 46);
	lv_obj_set_clickable(v->info_artist, false);

	v->info_list = lv_obj_create(v->t_info);
	lv_obj_remove_style_all(v->info_list);
	lv_obj_set_pos(v->info_list, (SCR_W - INFO_W) / 2, INFO_Y);
	lv_obj_set_size(v->info_list, INFO_W, INFO_H);
	lv_obj_set_flex_flow(v->info_list, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(v->info_list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_row(v->info_list, 6, 0);
	lv_obj_set_scroll_dir(v->info_list, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(v->info_list, LV_SCROLLBAR_MODE_OFF);
	bind_swipe(v->info_list, v);

	v->info_empty = ui_label(v->t_info, app.font.m, tr("No metadata"));
	lv_obj_set_width(v->info_empty, 210);
	lv_label_set_long_mode(v->info_empty, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_align(v->info_empty, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(v->info_empty, ui_color_sky_frame(), 0);
	lv_obj_set_style_text_opa(v->info_empty, LV_OPA_80, 0);
	lv_obj_center(v->info_empty);
	lv_obj_set_clickable(v->info_empty, false);

	v->dots = lv_obj_create(v->root);
	lv_obj_remove_style_all(v->dots);
	lv_obj_set_size(v->dots, 48, 44);
	lv_obj_align(v->dots, LV_ALIGN_BOTTOM_MID, 0, -8);
	lv_obj_set_flex_flow(v->dots, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(v->dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(v->dots, 10, 0);
	lv_obj_add_event_cb(v->dots, dots_clicked, LV_EVENT_CLICKED, v);
	for (int i = 0; i < 2; i++) {
		v->dot[i] = lv_obj_create(v->dots);
		lv_obj_remove_style_all(v->dot[i]);
		lv_obj_set_size(v->dot[i], 6, 6);
		lv_obj_set_style_radius(v->dot[i], LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_opa(v->dot[i], LV_OPA_COVER, 0);
		lv_obj_set_clickable(v->dot[i], false);
	}

	open_view = v;
	update_header(v);
	rebuild_info(v);
	update_lyrics(v, false);
	if (page < 0)
		page = has_lyrics() ? 1 : 0;
	set_page(v, page, false);
	app_listen(v->root, EV_LYRICS | EV_STATUS | EV_SONG | EV_SECOND | EV_SYS | EV_SETTINGS, on_event, v);
}

int opensky_lyrics_page(void)
{
	return open_view ? open_view->page : -1;
}

int opensky_lyrics_line(void)
{
	return open_view ? open_view->cur : -1;
}
