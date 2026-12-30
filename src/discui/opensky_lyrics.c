#include "mpdc.h"
#include "ui.h"
#include "lang.h"

#include <disc/lyrics.h>
#include <disc/settings.h>
#include <disc/text.h>
#include <stdlib.h>
#include <string.h>

#define LEAD_MS 150
#define HOLD_MS 4000
#define TAP_GUARD_MS 200
#define SEEK_GUARD_MS 300
#define LIST_W 252
#define LINE_W 244
#define LIST_Y 60
#define LIST_H 240

struct sky_lyr {
	lv_obj_t *root, *scrim, *title, *list, *note;
	lv_timer_t *timer;
	const struct lyr_found *lyr;
	int cur, press_x, press_y;
	bool closed, synced;
	int64_t scroll_at, hold_until, seek_guard_until;
};

static struct sky_lyr *open_view;
static bool holding;

static int64_t now(void)
{
	return mono_ms();
}

static bool following(struct sky_lyr *v)
{
	return !v->closed && v->lyr && v->synced && app.mpd.state == PS_PLAY && app.sys.screen_on;
}

static void hold_update(struct sky_lyr *v)
{
	bool want = set_get_bool("ui.lyrics_awake") && !v->closed && v->lyr && app.mpd.state == PS_PLAY;

	if (want == holding)
		return;
	holding = want;
	sysc_send("screen %s", want ? "hold" : "release");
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
}

static void fade_lines(struct sky_lyr *v)
{
	uint32_t n = lv_obj_get_child_count(v->list);

	for (uint32_t i = 0; i < n; i++) {
		lv_obj_t *row = lv_obj_get_child(v->list, i);
		lv_obj_t *lbl = lv_obj_get_child(row, 0);
		lv_area_t a;
		int cy, d;
		lv_opa_t opa;

		lv_obj_get_coords(row, &a);
		if (a.y2 < LIST_Y - 10 || a.y1 > LIST_Y + LIST_H + 10) {
			lv_obj_set_style_text_opa(lbl, LV_OPA_TRANSP, 0);
			continue;
		}
		cy = (a.y1 + a.y2) / 2;
		d = abs(cy - SCR_R);
		if (!v->synced) {
			opa = d <= 88 ? LV_OPA_COVER : d >= 114 ? LV_OPA_TRANSP : (lv_opa_t)((114 - d) * 255 / 26);
		} else if ((int)i == v->cur) {
			opa = d <= 70 ? LV_OPA_COVER : d >= 112 ? LV_OPA_TRANSP : (lv_opa_t)((112 - d) * 255 / 42);
		} else {
			opa = d <= 28 ? 185 : d >= 110 ? LV_OPA_TRANSP : (lv_opa_t)(185 - (d - 28) * 185 / 82);
		}
		lv_obj_set_style_text_opa(lbl, opa, 0);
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
	lv_obj_scroll_to_y(v->list, lv_obj_get_scroll_y(v->list) + (la.y1 + la.y2) / 2 - (pa.y1 + pa.y2) / 2,
			   anim ? LV_ANIM_ON : LV_ANIM_OFF);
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

	if (!v->lyr || !v->synced)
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

static void line_pressed(lv_event_t *e)
{
	struct sky_lyr *v = lv_event_get_user_data(e);
	lv_point_t p;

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
	if (lv_obj_is_scrolling(v->list) || now() - v->scroll_at <= TAP_GUARD_MS)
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

	if (lv_indev_active()) {
		v->scroll_at = now();
		if (v->synced)
			v->hold_until = now() + HOLD_MS;
	}
	fade_lines(v);
}

static void rebuild(struct sky_lyr *v)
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
	lv_obj_set_style_pad_top(v->list, v->synced ? LIST_H / 2 - 22 : 32, 0);
	lv_obj_set_style_pad_bottom(v->list, v->synced ? LIST_H / 2 - 22 : 32, 0);
	for (int i = 0; i < f->l.n; i++) {
		const char *t = f->l.v[i].text;
		lv_obj_t *row = lv_obj_create(v->list);
		lv_obj_t *lbl = lv_label_create(row);

		lv_obj_remove_style_all(row);
		lv_obj_set_width(row, LIST_W);
		lv_obj_set_height(row, !v->synced && !t[0] ? 10 : LV_SIZE_CONTENT);
		if (v->synced) {
			lv_obj_set_style_min_height(row, 44, 0);
			lv_obj_set_style_pad_ver(row, 6, 0);
			lv_obj_set_style_pad_hor(row, 4, 0);
		} else {
			lv_obj_set_style_pad_ver(row, t[0] ? 2 : 0, 0);
			lv_obj_set_style_pad_hor(row, 4, 0);
		}
		lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
		lv_obj_set_clickable(row, v->synced);
		lv_obj_set_user_data(row, (void *)(intptr_t)i);
		lv_obj_add_event_cb(row, line_pressed, LV_EVENT_PRESSED, v);
		lv_obj_add_event_cb(row, line_clicked, LV_EVENT_SHORT_CLICKED, v);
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

static void update_header(struct sky_lyr *v)
{
	const struct song *s = &app.mpd.cur;
	const char *title = s->uri[0] ? (s->title[0] ? s->title : s->uri) : tr("Nothing playing");

	if (strcmp(lv_label_get_text(v->title), title))
		lv_label_set_text(v->title, title);
	lv_obj_set_style_bg_opa(v->scrim, ui_sky_is_dark() ? 115 : 166, 0);
}

static void on_event(uint32_t evs, void *ctx)
{
	struct sky_lyr *v = ctx;

	if (v->closed)
		return;
	if (evs & (EV_SONG | EV_SECOND | EV_SETTINGS))
		update_header(v);
	if (evs & EV_LYRICS) {
		if (lyrics_current() != v->lyr || (!lyrics_current() && !lv_obj_get_child_count(v->list)))
			rebuild(v);
		else if (!lyrics_current())
			show_note(v, lyrics_pending() ? "Loading lyrics…" : "No lyrics");
	}
	if (evs & EV_STATUS)
		follow(v, false);
	if (evs & (EV_STATUS | EV_SYS | EV_SETTINGS | EV_LYRICS))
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

	(void)page;
	if (open_view)
		return;
	v = calloc(1, sizeof(*v));
	v->cur = -1;
	v->root = ui_modal(on_closed, v);
	lv_obj_add_event_cb(v->root, on_delete, LV_EVENT_DELETE, v);

	opensky_sky_create(v->root);
	v->scrim = lv_obj_create(v->root);
	lv_obj_remove_style_all(v->scrim);
	lv_obj_set_size(v->scrim, SCR_W, SCR_H);
	lv_obj_set_style_bg_color(v->scrim, ui_color_sky_dim(), 0);
	lv_obj_set_style_bg_opa(v->scrim, ui_sky_is_dark() ? 115 : 166, 0);
	lv_obj_set_clickable(v->scrim, false);

	pill = lv_obj_create(v->root);
	lv_obj_remove_style_all(pill);
	lv_obj_set_size(pill, 36, 4);
	lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(pill, ui_color_sky_frame(), 0);
	lv_obj_set_style_bg_opa(pill, LV_OPA_40, 0);
	lv_obj_align(pill, LV_ALIGN_TOP_MID, 0, 10);
	lv_obj_set_clickable(pill, false);

	v->title = ui_label(v->root, app.font.s, "");
	lv_obj_set_size(v->title, 156, lv_font_get_line_height(app.font.s));
	lv_obj_set_style_text_align(v->title, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(v->title, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
	lv_obj_set_style_text_color(v->title, ui_color_sky_frame(), 0);
	lv_obj_set_style_text_opa(v->title, LV_OPA_70, 0);
	lv_obj_align(v->title, LV_ALIGN_TOP_MID, 0, 24);

	v->list = lv_obj_create(v->root);
	lv_obj_remove_style_all(v->list);
	lv_obj_set_pos(v->list, (SCR_W - LIST_W) / 2, LIST_Y);
	lv_obj_set_size(v->list, LIST_W, LIST_H);
	lv_obj_set_flex_flow(v->list, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(v->list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_row(v->list, 6, 0);
	lv_obj_set_scroll_dir(v->list, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(v->list, LV_SCROLLBAR_MODE_OFF);
	lv_obj_add_event_cb(v->list, list_scroll, LV_EVENT_SCROLL, v);

	v->note = ui_label(v->root, app.font.m, "");
	lv_obj_set_width(v->note, 220);
	lv_label_set_long_mode(v->note, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_align(v->note, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(v->note, ui_color_sky_frame(), 0);
	lv_obj_set_style_text_opa(v->note, LV_OPA_80, 0);
	lv_obj_center(v->note);

	open_view = v;
	update_header(v);
	rebuild(v);
	update_timer(v);
	app_listen(v->root, EV_LYRICS | EV_STATUS | EV_SONG | EV_SECOND | EV_SYS | EV_SETTINGS, on_event, v);
}

int opensky_lyrics_page(void)
{
	return open_view ? 1 : -1;
}

int opensky_lyrics_line(void)
{
	return open_view ? open_view->cur : -1;
}
