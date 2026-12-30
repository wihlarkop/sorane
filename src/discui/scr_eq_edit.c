#include "ui.h"
#include "lang.h"

#include <disc/eq.h>
#include <disc/kv.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PTS 64
#define CURVE_DB 15
#define COMMIT_MS 100
#define COL_W 62
#define STRIP_Y 150
#define STRIP_H 142
#define SKY_COL_W 56
#define SKY_COL_H 144
#define SKY_F_COL_W 50
#define SKY_STRIP_Y 132
#define SKY_STRIP_H 158
#define SKY_GVIEW_STRIP_Y 152
#define SKY_GVIEW_STRIP_H 144
#define SKY_BAR_H 58
#define SKY_CURVE_Y 54
#define SKY_CURVE_H 64
#define SKY_CTRL_Y 122
#define SKY_CTRL_H 28
#define SKY_SIMPLE_W 78
#define SKY_SIMPLE_GAP 9
#define SKY_SIMPLE_BAR_W 38
#define SKY_SIMPLE_BAR_H 86
#define SKY_PARAM_Y 302
#define SKY_PARAM_H 32
#define BAND_STEP 0.5
#define PRE_STEP 0.5
#define GAIN_MAX 24.0
#define FC_MIN 10.0
#define FC_MAX 22000.0
#define Q_MIN 0.1
#define Q_MAX 10.0

struct eqed {
	int refs;
	char id[EQ_ID_MAX], name[EQ_NAME_MAX];
	bool readonly, dirty;
	struct eq_preset p;
	lv_timer_t *timer;
};

struct earg {
	const char *id;
	const struct eq_preset *init;
	struct eqed *ed;
	int idx;
};

struct curve {
	lv_obj_t *card, *chart, *badge;
	lv_chart_series_t *tot, *par;
};

static void sky_style_glass(lv_obj_t *obj, int radius, lv_opa_t light_opa, lv_opa_t dark_opa, lv_opa_t light_bopa, lv_opa_t dark_bopa)
{
	bool dark = ui_theme_is_dark();

	lv_obj_set_style_radius(obj, radius, 0);
	lv_obj_set_style_bg_color(obj, dark ? ui_color_sky_frame() : ui_color_surface(), 0);
	lv_obj_set_style_bg_opa(obj, dark ? dark_opa : light_opa, 0);
	lv_obj_set_style_border_width(obj, 1, 0);
	lv_obj_set_style_border_color(obj, dark ? ui_color_sky_frame() : ui_color_border(), 0);
	lv_obj_set_style_border_opa(obj, dark ? dark_bopa : light_bopa, 0);
	lv_obj_set_style_shadow_width(obj, 0, 0);
}

static void sky_style_pill_btn(lv_obj_t *b)
{
	lv_obj_t *l = lv_obj_get_child(b, 0);

	sky_style_glass(b, LV_RADIUS_CIRCLE, LV_OPA_80, 34, LV_OPA_50, LV_OPA_20);
	lv_obj_set_style_bg_color(b, app.accent, LV_STATE_PRESSED);
	lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
	lv_obj_set_style_border_opa(b, LV_OPA_TRANSP, LV_STATE_PRESSED);
	if (l) {
		lv_obj_set_style_text_color(l, ui_color_text(), 0);
		lv_obj_set_style_text_color(l, ui_color_on_accent(), LV_STATE_PRESSED);
	}
}

static void send_eq_preset(const struct eqed *ed, const struct eq_preset *p)
{
	char text[4096];
	struct kvbuf b;

	if (ed->readonly || eq_format(p, text, sizeof(text)) < 0)
		return;
	kv_init(&b);
	kv_raw(&b, "eq put");
	kv_str(&b, "name", ed->name);
	kv_str(&b, "text", text);
	sysc_send_line(b.s);
	kv_free(&b);
}

static void commit(struct eqed *ed)
{
	ed->dirty = false;
	if (ed->timer)
		lv_timer_pause(ed->timer);
	send_eq_preset(ed, &ed->p);
}

static void commit_cb(lv_timer_t *t)
{
	commit(lv_timer_get_user_data(t));
}

static void changed(struct eqed *ed)
{
	ed->dirty = true;
	if (!ed->timer)
		ed->timer = lv_timer_create(commit_cb, COMMIT_MS, ed);
	lv_timer_reset(ed->timer);
	lv_timer_resume(ed->timer);
}

static struct eqed *ed_get(const struct earg *a)
{
	struct eqed *ed;

	if (a->ed) {
		a->ed->refs++;
		return a->ed;
	}
	ed = calloc(1, sizeof(*ed));
	ed->refs = 1;
	snprintf(ed->id, sizeof(ed->id), "%s", a->id);
	eq_id_name(a->id, ed->name, sizeof(ed->name));
	ed->readonly = strncmp(a->id, "my:", 3) != 0;
	if (a->init) {
		ed->p = *a->init;
	} else if (eq_store_load(a->id, &ed->p)) {
		ui_toast("Cannot read the preset");
		free(ed);
		return NULL;
	}
	return ed;
}

static void ed_put(struct eqed *ed)
{
	if (--ed->refs)
		return;
	if (ed->dirty)
		commit(ed);
	if (ed->timer)
		lv_timer_delete(ed->timer);
	free(ed);
}

static void fmt_hz(double hz, char *out, size_t len)
{
	if (hz >= 1000)
		snprintf(out, len, "%.3gk", hz / 1000);
	else
		snprintf(out, len, "%.3g", hz);
}

static void fmt_db(double db, char *out, size_t len)
{
	if (fabs(db) < 0.05)
		snprintf(out, len, "0");
	else
		snprintf(out, len, "%+.1f", db);
}

static double clamp(double v, double lo, double hi)
{
	return v < lo ? lo : v > hi ? hi : v;
}

static double round1(double v)
{
	return round(v * 10) / 10;
}

static void curve_new(lv_obj_t *scr, struct curve *c, bool compact)
{
	lv_obj_t *parent = scr, *ch;
	bool sky = ui_theme_is_opensky();
	bool dark = ui_theme_is_dark();

	c->card = NULL;
	c->badge = NULL;
	if (sky) {
		c->card = lv_obj_create(scr);
		lv_obj_remove_style_all(c->card);
		lv_obj_set_size(c->card, 236, compact ? SKY_CURVE_H : 72);
		lv_obj_align(c->card, LV_ALIGN_TOP_MID, 0, compact ? SKY_CURVE_Y : 56);
		lv_obj_set_scrollable(c->card, false);
		lv_obj_set_clickable(c->card, false);
		sky_style_glass(c->card, 16, LV_OPA_70, 34, LV_OPA_50, LV_OPA_20);
		parent = c->card;
	}
	ch = lv_chart_create(parent);
	if (sky) {
		lv_obj_set_size(ch, 216, compact ? 52 : 60);
		lv_obj_center(ch);
		lv_obj_set_style_pad_ver(ch, 5, 0);
		lv_obj_set_style_pad_hor(ch, 0, 0);
		lv_obj_set_style_line_color(ch, dark ? ui_color_sky_frame() : ui_color_border(), LV_PART_MAIN);
		lv_obj_set_style_line_opa(ch, LV_OPA_30, LV_PART_MAIN);
	} else {
		lv_obj_set_size(ch, 250, 80);
		lv_obj_align(ch, LV_ALIGN_TOP_MID, 0, CONTENT_Y);
		lv_obj_set_style_pad_all(ch, 0, 0);
		lv_obj_set_style_line_color(ch, ui_color_border(), LV_PART_MAIN);
	}
	lv_obj_set_style_bg_opa(ch, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(ch, 0, 0);
	lv_obj_set_style_line_width(ch, 2, LV_PART_ITEMS);
	lv_obj_set_style_width(ch, 0, LV_PART_INDICATOR);
	lv_obj_set_style_height(ch, 0, LV_PART_INDICATOR);
	lv_obj_set_clickable(ch, false);
	lv_chart_set_type(ch, LV_CHART_TYPE_LINE);
	lv_chart_set_point_count(ch, PTS);
	lv_chart_set_axis_range(ch, LV_CHART_AXIS_PRIMARY_Y, -CURVE_DB * 10, CURVE_DB * 10);
	lv_chart_set_div_line_count(ch, 3, 0);
	c->chart = ch;
	c->par = lv_chart_add_series(ch, sky ? (dark ? lv_color_hex(0x6C98B5) : lv_color_hex(0x7DA6BF)) : ui_color_faint(),
				     LV_CHART_AXIS_PRIMARY_Y);
	c->tot = lv_chart_add_series(ch, app.accent, LV_CHART_AXIS_PRIMARY_Y);
	if (sky && compact) {
		lv_obj_t *bl;

		c->badge = lv_obj_create(c->card);
		lv_obj_remove_style_all(c->badge);
		lv_obj_set_size(c->badge, LV_SIZE_CONTENT, 18);
		lv_obj_set_style_min_width(c->badge, 42, 0);
		lv_obj_set_style_pad_hor(c->badge, 8, 0);
		lv_obj_set_style_radius(c->badge, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_color(c->badge, app.accent, 0);
		lv_obj_set_style_bg_opa(c->badge, LV_OPA_COVER, 0);
		lv_obj_set_clickable(c->badge, false);
		lv_obj_align(c->badge, LV_ALIGN_TOP_RIGHT, -6, 4);
		bl = ui_label(c->badge, app.font.s, tr("Flat"));
		lv_obj_set_style_text_color(bl, ui_color_on_accent(), 0);
		lv_obj_center(bl);
		lv_obj_set_hidden(c->badge, true);
	}
}

static void curve_update(struct curve *c, const struct eq_preset *p)
{
	struct eq_filter all[EQ_MAX_FILTERS], par[EQ_MAX_FILTERS];
	int na = eq_flatten(p, true, true, all), np = eq_flatten(p, true, false, par);
	bool layered = np && np != na;

	for (int i = 0; i < PTS; i++) {
		double hz = 20 * pow(1000.0, (double)i / (PTS - 1));
		lv_chart_set_series_value_by_id(c->chart, c->tot, i, lround(clamp(eq_response_db(all, na, EQ_REF_FS, hz), -CURVE_DB, CURVE_DB) * 10));
		if (layered)
			lv_chart_set_series_value_by_id(c->chart, c->par, i,
							lround(clamp(eq_response_db(par, np, EQ_REF_FS, hz), -CURVE_DB, CURVE_DB) * 10));
	}
	lv_chart_hide_series(c->chart, c->par, !layered);
	lv_chart_refresh(c->chart);
}

static lv_obj_t *strip_new(lv_obj_t *scr, bool gview_sky)
{
	lv_obj_t *s = lv_obj_create(scr);
	bool sky = ui_theme_is_opensky();

	lv_obj_remove_style_all(s);
	lv_obj_set_size(s, SCR_W, gview_sky ? SKY_GVIEW_STRIP_H : (sky ? SKY_STRIP_H : STRIP_H));
	lv_obj_set_pos(s, 0, gview_sky ? SKY_GVIEW_STRIP_Y : (sky ? SKY_STRIP_Y : STRIP_Y));
	lv_obj_set_flex_flow(s, LV_FLEX_FLOW_ROW);
	lv_obj_set_scroll_dir(s, LV_DIR_HOR);
	lv_obj_set_scrollbar_mode(s, LV_SCROLLBAR_MODE_OFF);
	lv_obj_set_style_pad_hor(s, sky ? 60 : 40, 0);
	lv_obj_set_style_pad_column(s, sky ? 6 : 4, 0);
	return s;
}

static void on_delete(lv_event_t *e)
{
	void **view = lv_event_get_user_data(e);

	ed_put(*view);
	free(view);
}

static void attach(lv_obj_t *scr, void *view)
{
	lv_obj_set_user_data(scr, view);
	lv_obj_add_event_cb(scr, on_delete, LV_EVENT_DELETE, view);
}

typedef void (*sky_slide_cb)(lv_obj_t *col, int steps, void *ctx);

struct sky_col {
	lv_obj_t *col, *val, *plus, *slider, *zero, *fill, *minus, *cap;
	int min, max, repeats;
	ui_spin_cb spin_cb;
	sky_slide_cb slide_cb;
	void *ctx;
};

static void sky_sync_bar_fill(lv_obj_t *fill, int bar_w, int bar_h, int pad_x, int radius, int min, int max, int steps)
{
	int span = max - min;
	int val_y, zero_y, top, h, zero_w, active_w;

	if (span <= 0)
		return;
	if (steps < min)
		steps = min;
	if (steps > max)
		steps = max;
	val_y = bar_h - (steps - min) * bar_h / span;
	zero_y = bar_h - (0 - min) * bar_h / span;
	active_w = bar_w - pad_x * 2;
	zero_w = active_w / 2 + 4;
	if (steps == 0) {
		top = zero_y - 2;
		if (top < 0)
			top = 0;
		if (top + 4 > bar_h)
			top = bar_h - 4;
		lv_obj_set_pos(fill, (bar_w - zero_w) / 2, top);
		lv_obj_set_size(fill, zero_w, 4);
		lv_obj_set_style_radius(fill, 2, 0);
		lv_obj_set_style_bg_color(fill, ui_color_text(), 0);
		lv_obj_set_style_bg_opa(fill, LV_OPA_40, 0);
	} else {
		if (steps > 0) {
			top = val_y;
			h = zero_y - val_y;
			if (h < 6) {
				h = 6;
				top = zero_y - h;
			}
		} else {
			top = zero_y;
			h = val_y - zero_y;
			if (h < 6)
				h = 6;
		}
		if (top < 0)
			top = 0;
		if (top + h > bar_h)
			h = bar_h - top;
		lv_obj_set_pos(fill, pad_x, top);
		lv_obj_set_size(fill, active_w, h);
		lv_obj_set_style_radius(fill, radius, 0);
		lv_obj_set_style_bg_color(fill, app.accent, 0);
		lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
	}
}

static void sky_col_sync_fill(struct sky_col *s, int steps)
{
	sky_sync_bar_fill(s->fill, 24, SKY_BAR_H, 3, 5, s->min, s->max, steps);
}

static void sky_col_btn(lv_event_t *e)
{
	lv_obj_t *b = lv_event_get_target_obj(e);
	struct sky_col *s = lv_event_get_user_data(e);
	int dir = (int)(intptr_t)lv_obj_get_user_data(b);

	switch (lv_event_get_code(e)) {
	case LV_EVENT_PRESSED:
		s->repeats = 0;
		break;
	case LV_EVENT_LONG_PRESSED_REPEAT:
		s->repeats++;
		s->spin_cb(s->col, dir * (s->repeats > 30 ? 10 : s->repeats > 10 ? 5 : 1), s->ctx);
		break;
	case LV_EVENT_SHORT_CLICKED:
		s->spin_cb(s->col, dir, s->ctx);
		break;
	default:
		break;
	}
}

static void sky_col_val_tap(lv_event_t *e)
{
	struct sky_col *s = lv_event_get_user_data(e);

	s->spin_cb(s->col, 0, s->ctx);
}

static void sky_col_slider(lv_event_t *e)
{
	struct sky_col *s = lv_event_get_user_data(e);
	int v = (int)lv_slider_get_value(s->slider);

	sky_col_sync_fill(s, v);
	s->slide_cb(s->col, v, s->ctx);
}

static void sky_col_free(lv_event_t *e)
{
	free(lv_event_get_user_data(e));
}

static lv_obj_t *sky_step_btn(struct sky_col *s, const char *sym, int dir, int y, int width)
{
	lv_obj_t *b = lv_button_create(s->col), *l = lv_label_create(b);

	lv_obj_set_pos(b, (width - 40) / 2, y);
	lv_obj_set_size(b, 40, 20);
	lv_obj_set_user_data(b, (void *)(intptr_t)dir);
	lv_label_set_text(l, sym);
	lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
	lv_obj_center(l);
	sky_style_pill_btn(b);
	lv_obj_add_event_cb(b, sky_col_btn, LV_EVENT_PRESSED, s);
	lv_obj_add_event_cb(b, sky_col_btn, LV_EVENT_SHORT_CLICKED, s);
	lv_obj_add_event_cb(b, sky_col_btn, LV_EVENT_LONG_PRESSED_REPEAT, s);
	return b;
}

static lv_obj_t *sky_col_create(lv_obj_t *parent, int width, int min, int max, bool tappable, ui_spin_cb spin_cb, sky_slide_cb slide_cb,
				void *ctx)
{
	struct sky_col *s = calloc(1, sizeof(*s));
	bool dark = ui_theme_is_dark();
	int zero_y = SKY_BAR_H - (0 - min) * SKY_BAR_H / (max - min);

	s->col = lv_obj_create(parent);
	s->min = min;
	s->max = max;
	s->spin_cb = spin_cb;
	s->slide_cb = slide_cb;
	s->ctx = ctx;

	lv_obj_remove_style_all(s->col);
	lv_obj_set_size(s->col, width, SKY_COL_H);
	lv_obj_set_scrollable(s->col, false);
	sky_style_glass(s->col, 16, LV_OPA_50, 24, LV_OPA_40, LV_OPA_20);
	lv_obj_set_user_data(s->col, s);
	lv_obj_add_event_cb(s->col, sky_col_free, LV_EVENT_DELETE, s);

	s->val = ui_label(s->col, app.font.s, "");
	lv_obj_set_pos(s->val, 2, 2);
	lv_obj_set_size(s->val, width - 4, 16);
	lv_obj_set_style_text_align(s->val, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(s->val, ui_color_text(), 0);
	if (tappable) {
		lv_obj_set_clickable(s->val, true);
		lv_obj_set_style_text_color(s->val, app.accent, LV_STATE_PRESSED);
		lv_obj_add_event_cb(s->val, sky_col_val_tap, LV_EVENT_SHORT_CLICKED, s);
	}

	s->plus = sky_step_btn(s, LV_SYMBOL_PLUS, 1, 19, width);

	s->slider = lv_slider_create(s->col);
	lv_obj_set_pos(s->slider, (width - 24) / 2, 41);
	lv_obj_set_size(s->slider, 24, SKY_BAR_H);
	lv_obj_set_ext_click_area(s->slider, 3);
	lv_slider_set_range(s->slider, min, max);
	lv_obj_set_style_radius(s->slider, LV_RADIUS_CIRCLE, LV_PART_MAIN);
	lv_obj_set_style_pad_all(s->slider, 0, LV_PART_MAIN);
	lv_obj_set_style_bg_color(s->slider, dark ? ui_color_sky_frame() : ui_color_surface(), LV_PART_MAIN);
	lv_obj_set_style_bg_opa(s->slider, dark ? 28 : LV_OPA_60, LV_PART_MAIN);
	lv_obj_set_style_border_width(s->slider, 1, LV_PART_MAIN);
	lv_obj_set_style_border_color(s->slider, dark ? ui_color_sky_frame() : ui_color_border(), LV_PART_MAIN);
	lv_obj_set_style_border_opa(s->slider, dark ? LV_OPA_20 : LV_OPA_40, LV_PART_MAIN);
	lv_obj_set_style_clip_corner(s->slider, true, 0);
	lv_obj_set_style_bg_opa(s->slider, LV_OPA_TRANSP, LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(s->slider, LV_OPA_TRANSP, LV_PART_KNOB);
	lv_obj_set_style_pad_all(s->slider, 0, LV_PART_KNOB);

	s->zero = lv_obj_create(s->slider);
	lv_obj_remove_style_all(s->zero);
	lv_obj_set_pos(s->zero, 0, zero_y);
	lv_obj_set_size(s->zero, 24, 1);
	lv_obj_set_style_bg_color(s->zero, ui_color_text(), 0);
	lv_obj_set_style_bg_opa(s->zero, LV_OPA_30, 0);
	lv_obj_set_clickable(s->zero, false);

	s->fill = lv_obj_create(s->slider);
	lv_obj_remove_style_all(s->fill);
	lv_obj_set_size(s->fill, 24, 6);
	lv_obj_set_style_radius(s->fill, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_clickable(s->fill, false);
	lv_obj_add_event_cb(s->slider, sky_col_slider, LV_EVENT_VALUE_CHANGED, s);

	s->minus = sky_step_btn(s, LV_SYMBOL_MINUS, -1, 101, width);

	s->cap = ui_label(s->col, app.font.s, "");
	lv_obj_set_pos(s->cap, 2, 123);
	lv_obj_set_size(s->cap, width - 4, 16);
	lv_obj_set_style_text_align(s->cap, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(s->cap, ui_color_text(), 0);
	lv_obj_set_style_text_opa(s->cap, LV_OPA_80, 0);
	lv_obj_set_clickable(s->cap, false);
	return s->col;
}

static void sky_col_set(lv_obj_t *col, int steps, const char *value, const char *caption, bool active)
{
	struct sky_col *s = lv_obj_get_user_data(col);
	bool dark = ui_theme_is_dark();

	lv_label_set_text(s->val, value);
	lv_obj_set_style_text_color(s->val, active ? app.accent : ui_color_text(), 0);
	lv_label_set_text(s->cap, caption);
	lv_obj_set_style_border_color(col, active ? app.accent : (dark ? ui_color_sky_frame() : ui_color_border()), 0);
	lv_obj_set_style_border_opa(col, active ? (dark ? LV_OPA_70 : LV_OPA_60) : (dark ? LV_OPA_20 : LV_OPA_40), 0);
	if (!lv_obj_has_state(s->slider, LV_STATE_PRESSED))
		lv_slider_set_value(s->slider, steps, LV_ANIM_OFF);
	sky_col_sync_fill(s, steps);
}

enum { SIMPLE_BASS = 0, SIMPLE_VOCAL = 1, SIMPLE_TREBLE = 2, SIMPLE_N = 3 };

struct sky_simple {
	lv_obj_t *card, *val, *slider, *zero, *fill, *cap;
	int idx;
	struct gview *v;
};

struct gview {
	struct eqed *ed;
	lv_obj_t *scr, *strip, *pre, *band[EQ_BANDS], *param;
	lv_obj_t *mode_pill, *btn_simple, *btn_bands, *ab_btn, *simple_box;
	struct sky_simple simple[SIMPLE_N];
	double simple_db[SIMPLE_N];
	bool sky, simple_mode, ab_held;
	struct curve curve;
};

static const char *const band_names[EQ_BANDS] = { "31", "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k" };
static const char *const simple_names[SIMPLE_N] = { "Bass", "Vocal", "Treble" };

static double round_band(double db)
{
	return clamp(round(db / BAND_STEP) * BAND_STEP, -EQ_BAND_DB, EQ_BAND_DB);
}

static void simple_sync_from_bands(struct gview *v)
{
	const double *b = v->ed->p.band;

	v->simple_db[SIMPLE_BASS] = round_band((1.0 * b[0] + 0.9 * b[1] + 0.7 * b[2]) / 2.30);
	v->simple_db[SIMPLE_VOCAL] = round_band((0.75 * b[4] + 1.0 * b[5] + 0.75 * b[6]) / 2.125);
	v->simple_db[SIMPLE_TREBLE] = round_band((0.7 * b[7] + 0.9 * b[8] + 1.0 * b[9]) / 2.30);
}

static void simple_apply_band(struct gview *v, int idx)
{
	double *b = v->ed->p.band;
	double bass = v->simple_db[SIMPLE_BASS];
	double vocal = v->simple_db[SIMPLE_VOCAL];
	double treble = v->simple_db[SIMPLE_TREBLE];

	switch (idx) {
	case SIMPLE_BASS:
		b[0] = round_band(bass * 1.0);
		b[1] = round_band(bass * 0.9);
		b[2] = round_band(bass * 0.7);
		b[3] = round_band(bass * 0.3 + vocal * 0.3);
		break;
	case SIMPLE_VOCAL:
		b[3] = round_band(bass * 0.3 + vocal * 0.3);
		b[4] = round_band(vocal * 0.75);
		b[5] = round_band(vocal * 1.0);
		b[6] = round_band(vocal * 0.75);
		break;
	case SIMPLE_TREBLE:
		b[7] = round_band(treble * 0.7);
		b[8] = round_band(treble * 0.9);
		b[9] = round_band(treble * 1.0);
		break;
	}
}

static void sky_style_seg_btn(lv_obj_t *b, bool active)
{
	lv_obj_t *l = lv_obj_get_child(b, 0);

	lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_shadow_width(b, 0, 0);
	lv_obj_set_style_border_width(b, 0, 0);
	lv_obj_set_style_bg_color(b, app.accent, 0);
	lv_obj_set_style_bg_opa(b, active ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
	if (l) {
		lv_obj_set_style_text_color(l, active ? ui_color_on_accent() : ui_color_text(), 0);
		lv_obj_set_style_text_opa(l, active ? LV_OPA_COVER : LV_OPA_80, 0);
	}
}

static void sky_simple_set(struct sky_simple *s, double db)
{
	int steps = (int)lround(db / BAND_STEP);
	int min = -(int)(EQ_BAND_DB / BAND_STEP);
	int max = (int)(EQ_BAND_DB / BAND_STEP);
	bool dark = ui_theme_is_dark();
	bool active = fabs(db) >= 0.05;
	char buf[32];

	fmt_db(db, buf, sizeof(buf));
	lv_label_set_text(s->val, buf);
	lv_obj_set_style_text_color(s->val, active ? app.accent : ui_color_text(), 0);
	lv_obj_set_style_border_color(s->card, active ? app.accent : (dark ? ui_color_sky_frame() : ui_color_border()), 0);
	lv_obj_set_style_border_opa(s->card, active ? (dark ? LV_OPA_70 : LV_OPA_60) : (dark ? LV_OPA_20 : LV_OPA_40), 0);
	if (!lv_obj_has_state(s->slider, LV_STATE_PRESSED))
		lv_slider_set_value(s->slider, steps, LV_ANIM_OFF);
	sky_sync_bar_fill(s->fill, SKY_SIMPLE_BAR_W, SKY_SIMPLE_BAR_H, 4, 10, min, max, steps);
}

static void sky_sync_controls(struct gview *v)
{
	lv_obj_t *abl;

	if (!v->sky)
		return;
	lv_obj_set_hidden(v->strip, v->simple_mode);
	lv_obj_set_hidden(v->simple_box, !v->simple_mode);
	sky_style_seg_btn(v->btn_simple, v->simple_mode);
	sky_style_seg_btn(v->btn_bands, !v->simple_mode);
	if (v->curve.badge)
		lv_obj_set_hidden(v->curve.badge, !v->ab_held);
	abl = lv_obj_get_child(v->ab_btn, 0);
	if (v->ab_held) {
		lv_obj_set_style_bg_color(v->ab_btn, app.accent, 0);
		lv_obj_set_style_bg_opa(v->ab_btn, LV_OPA_COVER, 0);
		lv_obj_set_style_border_opa(v->ab_btn, LV_OPA_TRANSP, 0);
		if (abl)
			lv_obj_set_style_text_color(abl, ui_color_on_accent(), 0);
	} else {
		sky_style_pill_btn(v->ab_btn);
	}
}

static void gview_refresh(struct gview *v)
{
	struct eq_preset *p = &v->ed->p;
	double pre_db = eq_preamp_db(p);
	char buf[32];

	fmt_db(pre_db, buf, sizeof(buf));
	if (v->sky)
		sky_col_set(v->pre, (int)lround(pre_db / PRE_STEP), buf, tr(p->auto_preamp ? "Auto" : "Preamp"), !p->auto_preamp);
	else
		ui_spin_set(v->pre, buf, tr(p->auto_preamp ? "Auto" : "Preamp"));
	for (int i = 0; i < EQ_BANDS; i++) {
		fmt_db(p->band[i], buf, sizeof(buf));
		if (v->sky)
			sky_col_set(v->band[i], (int)lround(p->band[i] / BAND_STEP), buf, band_names[i], fabs(p->band[i]) >= 0.05);
		else
			ui_spin_set(v->band[i], buf, band_names[i]);
	}
	if (v->sky) {
		for (int i = 0; i < SIMPLE_N; i++)
			sky_simple_set(&v->simple[i], v->simple_db[i]);
		sky_sync_controls(v);
	}
	lv_label_set_text_fmt(lv_obj_get_child(v->param, 0), tr("Parametric (%d)"), p->nparam);
	if (v->sky && v->ab_held) {
		struct eq_preset flat;

		eq_preset_init(&flat);
		curve_update(&v->curve, &flat);
	} else {
		curve_update(&v->curve, p);
	}
}

static void simple_slider_cb(lv_event_t *e)
{
	struct sky_simple *s = lv_event_get_user_data(e);
	struct gview *v = s->v;
	int steps = (int)lv_slider_get_value(s->slider);

	if (v->ab_held)
		return;
	v->simple_db[s->idx] = clamp(round1(steps * BAND_STEP), -EQ_BAND_DB, EQ_BAND_DB);
	simple_apply_band(v, s->idx);
	changed(v->ed);
	gview_refresh(v);
}

static void simple_val_tap(lv_event_t *e)
{
	struct sky_simple *s = lv_event_get_user_data(e);
	struct gview *v = s->v;

	if (v->ab_held || fabs(v->simple_db[s->idx]) < 0.05)
		return;
	v->simple_db[s->idx] = 0;
	simple_apply_band(v, s->idx);
	changed(v->ed);
	gview_refresh(v);
}

static void sky_simple_init(struct sky_simple *s, lv_obj_t *parent, int idx, const char *label, struct gview *v)
{
	bool dark = ui_theme_is_dark();
	int min = -(int)(EQ_BAND_DB / BAND_STEP);
	int max = (int)(EQ_BAND_DB / BAND_STEP);
	int zero_y = SKY_SIMPLE_BAR_H / 2;

	s->idx = idx;
	s->v = v;
	s->card = lv_obj_create(parent);
	lv_obj_remove_style_all(s->card);
	lv_obj_set_size(s->card, SKY_SIMPLE_W, SKY_COL_H);
	lv_obj_set_scrollable(s->card, false);
	sky_style_glass(s->card, 18, LV_OPA_50, 26, LV_OPA_40, LV_OPA_20);

	s->val = ui_label(s->card, app.font.s, "0");
	lv_obj_set_pos(s->val, 2, 4);
	lv_obj_set_size(s->val, SKY_SIMPLE_W - 4, 16);
	lv_obj_set_style_text_align(s->val, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(s->val, ui_color_text(), 0);
	lv_obj_set_clickable(s->val, true);
	lv_obj_set_style_text_color(s->val, app.accent, LV_STATE_PRESSED);
	lv_obj_add_event_cb(s->val, simple_val_tap, LV_EVENT_SHORT_CLICKED, s);

	s->slider = lv_slider_create(s->card);
	lv_obj_set_pos(s->slider, (SKY_SIMPLE_W - SKY_SIMPLE_BAR_W) / 2, 24);
	lv_obj_set_size(s->slider, SKY_SIMPLE_BAR_W, SKY_SIMPLE_BAR_H);
	lv_obj_set_ext_click_area(s->slider, 8);
	lv_slider_set_range(s->slider, min, max);
	lv_obj_set_style_radius(s->slider, LV_RADIUS_CIRCLE, LV_PART_MAIN);
	lv_obj_set_style_pad_all(s->slider, 0, LV_PART_MAIN);
	lv_obj_set_style_bg_color(s->slider, dark ? ui_color_sky_frame() : ui_color_surface(), LV_PART_MAIN);
	lv_obj_set_style_bg_opa(s->slider, dark ? 30 : LV_OPA_60, LV_PART_MAIN);
	lv_obj_set_style_border_width(s->slider, 1, LV_PART_MAIN);
	lv_obj_set_style_border_color(s->slider, dark ? ui_color_sky_frame() : ui_color_border(), LV_PART_MAIN);
	lv_obj_set_style_border_opa(s->slider, dark ? LV_OPA_20 : LV_OPA_40, LV_PART_MAIN);
	lv_obj_set_style_clip_corner(s->slider, true, 0);
	lv_obj_set_style_bg_opa(s->slider, LV_OPA_TRANSP, LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(s->slider, LV_OPA_TRANSP, LV_PART_KNOB);
	lv_obj_set_style_pad_all(s->slider, 0, LV_PART_KNOB);

	s->zero = lv_obj_create(s->slider);
	lv_obj_remove_style_all(s->zero);
	lv_obj_set_pos(s->zero, 0, zero_y);
	lv_obj_set_size(s->zero, SKY_SIMPLE_BAR_W, 1);
	lv_obj_set_style_bg_color(s->zero, ui_color_text(), 0);
	lv_obj_set_style_bg_opa(s->zero, LV_OPA_30, 0);
	lv_obj_set_clickable(s->zero, false);

	s->fill = lv_obj_create(s->slider);
	lv_obj_remove_style_all(s->fill);
	lv_obj_set_clickable(s->fill, false);
	lv_obj_add_event_cb(s->slider, simple_slider_cb, LV_EVENT_VALUE_CHANGED, s);

	s->cap = ui_label(s->card, app.font.s, tr(label));
	lv_obj_set_pos(s->cap, 2, 118);
	lv_obj_set_size(s->cap, SKY_SIMPLE_W - 4, 18);
	lv_obj_set_style_text_align(s->cap, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(s->cap, ui_color_text(), 0);
	lv_obj_set_style_text_opa(s->cap, LV_OPA_80, 0);
	lv_obj_set_clickable(s->cap, false);
}

static void mode_btn_cb(lv_event_t *e)
{
	struct gview *v = lv_event_get_user_data(e);
	bool want_simple = lv_event_get_target_obj(e) == v->btn_simple;

	if (v->simple_mode == want_simple)
		return;
	v->simple_mode = want_simple;
	if (want_simple)
		simple_sync_from_bands(v);
	gview_refresh(v);
}

static void ab_press(lv_event_t *e)
{
	struct gview *v = lv_event_get_user_data(e);
	struct eq_preset flat;

	if (v->ab_held)
		return;
	v->ab_held = true;
	if (v->ed->timer)
		lv_timer_pause(v->ed->timer);
	eq_preset_init(&flat);
	send_eq_preset(v->ed, &flat);
	gview_refresh(v);
}

static void ab_release(lv_event_t *e)
{
	struct gview *v = lv_event_get_user_data(e);

	if (!v->ab_held)
		return;
	v->ab_held = false;
	commit(v->ed);
	gview_refresh(v);
}

static void gview_delete(lv_event_t *e)
{
	struct gview *v = lv_event_get_user_data(e);

	if (v->ab_held) {
		v->ab_held = false;
		commit(v->ed);
	}
	if (v->ab_btn) {
		lv_obj_remove_event_cb_with_user_data(v->ab_btn, ab_press, v);
		lv_obj_remove_event_cb_with_user_data(v->ab_btn, ab_release, v);
	}
}

static lv_obj_t *sky_mode_btn(lv_obj_t *parent, int x, const char *text, struct gview *v)
{
	lv_obj_t *b = lv_button_create(parent), *l = lv_label_create(b);

	lv_obj_remove_style_all(b);
	lv_obj_set_pos(b, x, 2);
	lv_obj_set_size(b, 64, 22);
	lv_label_set_text(l, tr(text));
	lv_obj_set_style_text_font(l, app.font.s, 0);
	lv_obj_center(l);
	lv_obj_add_event_cb(b, mode_btn_cb, LV_EVENT_CLICKED, v);
	return b;
}

static void pre_spin(lv_obj_t *spin, int steps, void *ctx)
{
	struct gview *v = ctx;
	struct eq_preset *p = &v->ed->p;

	(void)spin;
	if (!steps && p->auto_preamp)
		return;
	if (steps)
		p->preamp = clamp(round1(eq_preamp_db(p) + steps * PRE_STEP), EQ_PREAMP_MIN, EQ_PREAMP_MAX);
	p->auto_preamp = !steps;
	changed(v->ed);
	gview_refresh(v);
}

static void pre_slide(lv_obj_t *col, int steps, void *ctx)
{
	struct gview *v = ctx;
	struct eq_preset *p = &v->ed->p;

	(void)col;
	p->preamp = clamp(round1(steps * PRE_STEP), EQ_PREAMP_MIN, EQ_PREAMP_MAX);
	p->auto_preamp = false;
	changed(v->ed);
	gview_refresh(v);
}

static void band_spin(lv_obj_t *spin, int steps, void *ctx)
{
	struct gview *v = ctx;
	int i = 0;

	while (i < EQ_BANDS - 1 && v->band[i] != spin)
		i++;
	v->ed->p.band[i] = clamp(round1(v->ed->p.band[i] + steps * BAND_STEP), -EQ_BAND_DB, EQ_BAND_DB);
	changed(v->ed);
	gview_refresh(v);
}

static void band_slide(lv_obj_t *col, int steps, void *ctx)
{
	struct gview *v = ctx;
	int i = 0;

	while (i < EQ_BANDS - 1 && v->band[i] != col)
		i++;
	v->ed->p.band[i] = clamp(round1(steps * BAND_STEP), -EQ_BAND_DB, EQ_BAND_DB);
	changed(v->ed);
	gview_refresh(v);
}

static void open_param(lv_event_t *e)
{
	struct gview *v = lv_event_get_user_data(e);
	struct earg a = { .ed = v->ed };

	nav_push(&scr_eq_param, &a);
}

static lv_obj_t *gview_create(void *arg)
{
	struct gview *v = calloc(1, sizeof(*v));
	lv_obj_t *strip;

	v->ed = ed_get(arg);
	if (!v->ed) {
		free(v);
		return NULL;
	}
	v->sky = ui_theme_is_opensky();
	v->scr = ui_screen(v->ed->name, NULL);
	lv_obj_add_event_cb(v->scr, gview_delete, LV_EVENT_DELETE, v);
	attach(v->scr, v);
	curve_new(v->scr, &v->curve, v->sky);
	if (v->sky) {
		lv_obj_t *abl;

		v->mode_pill = lv_obj_create(v->scr);
		lv_obj_remove_style_all(v->mode_pill);
		lv_obj_set_pos(v->mode_pill, 70, SKY_CTRL_Y);
		lv_obj_set_size(v->mode_pill, 134, SKY_CTRL_H);
		lv_obj_set_scrollable(v->mode_pill, false);
		sky_style_glass(v->mode_pill, LV_RADIUS_CIRCLE, LV_OPA_70, 34, LV_OPA_50, LV_OPA_20);
		v->btn_simple = sky_mode_btn(v->mode_pill, 2, "Simple", v);
		v->btn_bands = sky_mode_btn(v->mode_pill, 66, "Bands", v);

		v->ab_btn = lv_button_create(v->scr);
		lv_obj_set_pos(v->ab_btn, 216, SKY_CTRL_Y);
		lv_obj_set_size(v->ab_btn, 74, SKY_CTRL_H);
		lv_obj_set_style_shadow_width(v->ab_btn, 0, 0);
		abl = lv_label_create(v->ab_btn);
		lv_label_set_text(abl, tr("A/B"));
		lv_obj_set_style_text_font(abl, app.font.s, 0);
		lv_obj_center(abl);
		sky_style_pill_btn(v->ab_btn);
		lv_obj_add_event_cb(v->ab_btn, ab_press, LV_EVENT_PRESSED, v);
		lv_obj_add_event_cb(v->ab_btn, ab_release, LV_EVENT_RELEASED, v);
		lv_obj_add_event_cb(v->ab_btn, ab_release, LV_EVENT_PRESS_LOST, v);
	}
	strip = strip_new(v->scr, v->sky);
	v->strip = strip;
	if (v->sky) {
		v->pre = sky_col_create(strip, SKY_COL_W, (int)(EQ_PREAMP_MIN / PRE_STEP), (int)(EQ_PREAMP_MAX / PRE_STEP), true, pre_spin,
					pre_slide, v);
		for (int i = 0; i < EQ_BANDS; i++)
			v->band[i] = sky_col_create(strip, SKY_COL_W, -(int)(EQ_BAND_DB / BAND_STEP), (int)(EQ_BAND_DB / BAND_STEP), false,
						    band_spin, band_slide, v);

		v->simple_box = lv_obj_create(v->scr);
		lv_obj_remove_style_all(v->simple_box);
		lv_obj_set_pos(v->simple_box, 54, SKY_GVIEW_STRIP_Y);
		lv_obj_set_size(v->simple_box, SKY_SIMPLE_W * SIMPLE_N + SKY_SIMPLE_GAP * (SIMPLE_N - 1), SKY_COL_H);
		lv_obj_set_scrollable(v->simple_box, false);
		lv_obj_set_flex_flow(v->simple_box, LV_FLEX_FLOW_ROW);
		lv_obj_set_style_pad_column(v->simple_box, SKY_SIMPLE_GAP, 0);
		for (int i = 0; i < SIMPLE_N; i++)
			sky_simple_init(&v->simple[i], v->simple_box, i, simple_names[i], v);
		simple_sync_from_bands(v);
	} else {
		v->pre = ui_spin(strip, COL_W, true, pre_spin, v);
		for (int i = 0; i < EQ_BANDS; i++)
			v->band[i] = ui_spin(strip, COL_W, false, band_spin, v);
	}
	v->param = ui_text_button(v->scr, "", open_param, v);
	if (v->sky) {
		lv_obj_set_size(v->param, 152, SKY_PARAM_H);
		lv_obj_align(v->param, LV_ALIGN_TOP_MID, 0, SKY_PARAM_Y);
		sky_style_pill_btn(v->param);
	} else {
		lv_obj_set_size(v->param, 180, 40);
		lv_obj_align(v->param, LV_ALIGN_TOP_MID, 0, STRIP_Y + STRIP_H + 4);
	}
	if (((const struct earg *)arg)->init)
		commit(v->ed);
	gview_refresh(v);
	return v->scr;
}

static void gview_shown(lv_obj_t *scr)
{
	struct gview *v = lv_obj_get_user_data(scr);

	if (v->sky && v->simple_mode)
		simple_sync_from_bands(v);
	gview_refresh(v);
}

const struct screen_ops scr_eq_edit = { .name = "eq_edit", .create = gview_create, .shown = gview_shown };

void eq_open_editor(const char *id)
{
	struct earg a = { .id = id };

	nav_push(&scr_eq_edit, &a);
}

void eq_open_new(const char *id, const struct eq_preset *p)
{
	struct earg a = { .id = id, .init = p };

	nav_push(&scr_eq_edit, &a);
}

struct pview {
	struct eqed *ed;
	lv_obj_t *scr, *list;
	int sel;
};

static int pview_base(const struct pview *v)
{
	return v->ed->readonly ? 2 : 0;
}

static int pview_count(void *ctx)
{
	struct pview *v = ctx;

	return pview_base(v) + v->ed->p.nparam + (!v->ed->readonly && v->ed->p.nparam < EQ_MAX_PARAM);
}

static void pview_row(void *ctx, int idx, struct vrow *r)
{
	struct pview *v = ctx;
	const struct eq_preset *p = &v->ed->p;
	const struct eq_filter *f;
	char hz[16], db[16];
	int i = idx - pview_base(v);

	if (v->ed->readonly && idx == 0) {
		snprintf(r->text, sizeof(r->text), "%s", tr("Customize…"));
		r->icon = LV_SYMBOL_EDIT;
		return;
	}
	if (v->ed->readonly && idx == 1) {
		fmt_db(eq_preamp_db(p), db, sizeof(db));
		snprintf(r->text, sizeof(r->text), tr("Preamp %s dB%s"), db, p->auto_preamp ? tr(" (auto)") : "");
		r->dim = true;
		return;
	}
	if (i >= p->nparam) {
		snprintf(r->text, sizeof(r->text), "%s", tr("Add filter"));
		r->icon = LV_SYMBOL_PLUS;
		return;
	}
	f = &p->param[i];
	fmt_hz(f->fc, hz, sizeof(hz));
	snprintf(r->text, sizeof(r->text), "%s  %s Hz", eq_type_names[f->type], hz);
	if (eq_type_has_gain(f->type)) {
		fmt_db(f->gain, db, sizeof(db));
		snprintf(r->sub, sizeof(r->sub), "%s dB · Q %.2f", db, f->q);
	} else {
		snprintf(r->sub, sizeof(r->sub), "Q %.2f", f->q);
	}
	if (!f->on) {
		snprintf(r->right, sizeof(r->right), "%s", tr("off"));
		r->dim = true;
	}
}

static void open_filter(struct pview *v, int i)
{
	struct earg a = { .ed = v->ed, .idx = i };

	nav_push(&scr_eq_filter, &a);
}

static void customize(struct pview *v)
{
	struct eq_preset p;
	char name[EQ_NAME_MAX], id[EQ_NAME_MAX + 4];

	eq_preset_init(&p);
	p.nparam = v->ed->p.nparam;
	memcpy(p.param, v->ed->p.param, sizeof(p.param[0]) * p.nparam);
	eq_unique_name(v->ed->name, name, sizeof(name));
	snprintf(id, sizeof(id), "my:%s", name);
	eq_open_new(id, &p);
}

static void pview_click(void *ctx, int idx)
{
	struct pview *v = ctx;
	struct eq_preset *p = &v->ed->p;
	int i = idx - pview_base(v);

	if (v->ed->readonly) {
		if (idx == 0)
			customize(v);
		return;
	}
	if (i == p->nparam && p->nparam < EQ_MAX_PARAM) {
		p->param[p->nparam++] = (struct eq_filter){ EQ_PK, true, 1000, 0, 1.0 };
		changed(v->ed);
	}
	if (i < p->nparam)
		open_filter(v, i);
}

static void pview_action(int choice, void *ctx)
{
	struct pview *v = ctx;
	struct eq_preset *p = &v->ed->p;
	int i = v->sel;

	if (i < 0 || i >= p->nparam)
		return;
	if (choice == 0) {
		p->param[i].on = !p->param[i].on;
	} else if (choice == 1 && p->nparam < EQ_MAX_PARAM) {
		memmove(&p->param[i + 1], &p->param[i], sizeof(p->param[0]) * (p->nparam - i));
		p->nparam++;
	} else if (choice == 2) {
		memmove(&p->param[i], &p->param[i + 1], sizeof(p->param[0]) * (p->nparam - i - 1));
		p->nparam--;
	} else {
		return;
	}
	changed(v->ed);
	vlist_reload(v->list);
}

static void pview_hold(void *ctx, int idx)
{
	struct pview *v = ctx;
	const char *items[3];
	char title[32];

	v->sel = idx - pview_base(v);
	if (v->ed->readonly || v->sel < 0 || v->sel >= v->ed->p.nparam)
		return;
	items[0] = tr(v->ed->p.param[v->sel].on ? "Turn off" : "Turn on");
	items[1] = tr("Duplicate");
	items[2] = tr("Delete");
	snprintf(title, sizeof(title), tr("Filter %d"), v->sel + 1);
	ui_menu(title, items, 3, pview_action, v);
}

static const struct vlist_ops pview_ops = { .count = pview_count, .row = pview_row, .click = pview_click, .hold = pview_hold };

static lv_obj_t *pview_create(void *arg)
{
	struct pview *v = calloc(1, sizeof(*v));

	v->ed = ed_get(arg);
	if (!v->ed) {
		free(v);
		return NULL;
	}
	v->scr = ui_screen(v->ed->readonly ? v->ed->name : tr("Parametric"), NULL);
	attach(v->scr, v);
	v->list = vlist_create(v->scr, &pview_ops, v);
	lv_obj_set_size(v->list, SCR_W, SCR_H - CONTENT_Y);
	lv_obj_set_pos(v->list, 0, CONTENT_Y);
	vlist_reload(v->list);
	return v->scr;
}

static void pview_shown(lv_obj_t *scr)
{
	struct pview *v = lv_obj_get_user_data(scr);

	vlist_reload(v->list);
}

const struct screen_ops scr_eq_param = { .name = "eq_param", .create = pview_create, .shown = pview_shown };

void eq_open_view(const char *id)
{
	struct earg a = { .id = id };

	nav_push(&scr_eq_param, &a);
}

enum fcol { F_TYPE, F_FC, F_GAIN, F_Q, F_ON, F_N };

struct fview {
	struct eqed *ed;
	int idx;
	lv_obj_t *scr, *col[F_N];
	struct curve curve;
};

static struct eq_filter *fview_filter(struct fview *v)
{
	return &v->ed->p.param[v->idx];
}

static void fview_refresh(struct fview *v)
{
	struct eq_filter *f = fview_filter(v);
	char buf[32];

	ui_spin_set(v->col[F_TYPE], eq_type_names[f->type], tr("Type"));
	fmt_hz(f->fc, buf, sizeof(buf));
	ui_spin_set(v->col[F_FC], buf, "Hz");
	if (eq_type_has_gain(f->type))
		snprintf(buf, sizeof(buf), "%+.1f", f->gain);
	else
		snprintf(buf, sizeof(buf), "–");
	ui_spin_set(v->col[F_GAIN], buf, "dB");
	snprintf(buf, sizeof(buf), "%.2f", f->q);
	ui_spin_set(v->col[F_Q], buf, "Q");
	ui_spin_set(v->col[F_ON], tr(f->on ? "On" : "Off"), "");
	curve_update(&v->curve, &v->ed->p);
}

static double r40_steps(double x, int steps, double lo, double hi)
{
	for (int i = 0; i < abs(steps); i++)
		x = eq_step_r40(x, steps);
	return clamp(x, lo, hi);
}

static void fview_spin(lv_obj_t *spin, int steps, void *ctx)
{
	struct fview *v = ctx;
	struct eq_filter *f = fview_filter(v);
	int c = 0;

	while (c < F_N - 1 && v->col[c] != spin)
		c++;
	switch (c) {
	case F_TYPE:
		f->type = (f->type + (steps < 0 ? EQ_NTYPES - 1 : 1)) % EQ_NTYPES;
		break;
	case F_FC:
		f->fc = r40_steps(f->fc, steps, FC_MIN, FC_MAX);
		break;
	case F_GAIN:
		if (!eq_type_has_gain(f->type))
			return;
		f->gain = clamp(round1(f->gain + steps * 0.1), -GAIN_MAX, GAIN_MAX);
		break;
	case F_Q:
		f->q = r40_steps(f->q, steps, Q_MIN, Q_MAX);
		break;
	case F_ON:
		f->on = !f->on;
		break;
	}
	changed(v->ed);
	fview_refresh(v);
}

static lv_obj_t *fview_create(void *arg)
{
	const struct earg *a = arg;
	struct fview *v = calloc(1, sizeof(*v));
	char title[32];
	lv_obj_t *strip;

	v->ed = ed_get(a);
	v->idx = a->idx;
	snprintf(title, sizeof(title), tr("Filter %d"), v->idx + 1);
	v->scr = ui_screen(title, NULL);
	attach(v->scr, v);
	curve_new(v->scr, &v->curve, false);
	strip = strip_new(v->scr, false);
	if (ui_theme_is_opensky()) {
		lv_obj_set_style_pad_hor(strip, 47, 0);
		lv_obj_set_style_pad_column(strip, 4, 0);
	}
	for (int i = 0; i < F_N; i++) {
		v->col[i] = ui_spin(strip, ui_theme_is_opensky() ? SKY_F_COL_W : COL_W, i == F_TYPE || i == F_ON, fview_spin, v);
		if (ui_theme_is_opensky()) {
			sky_style_glass(v->col[i], 14, LV_OPA_40, 24, LV_OPA_30, LV_OPA_20);
			lv_obj_set_style_pad_ver(v->col[i], 6, 0);
			lv_obj_set_style_pad_hor(v->col[i], 2, 0);
		}
	}
	fview_refresh(v);
	return v->scr;
}

const struct screen_ops scr_eq_filter = { .name = "eq_filter", .create = fview_create };
