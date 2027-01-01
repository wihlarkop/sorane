#include "ui.h"
#include "cassette_deck.h"
#include "lang.h"
#include "chrono_minimal.h"

#include <disc/settings.h>
#include <disc/text.h>
#include <stdlib.h>
#include <string.h>

#define POOL 12
#define COL_W 220
#define STRIP_W 34
#define STRIP_H 180
#define STRIP_RIGHT 150
#define STRIP_PAD 14
#define STRIP_ANCHORS 8
#define MAX_LETTERS 64
#define MIN_FOR_INDEX 24
#define TAIL_PAD 96
#define EDGE_FADE_PX 10
#define BOT_LIMIT (SCR_H - 30)

struct vl;

struct row {
	lv_obj_t *obj, *icon, *box, *text, *sub, *right, *swatch;
	int idx, left, right_w, width, press_x, drag_base, drag_dx, hold_idx;
	uint32_t text_hash;
	bool holding, dragging, has_sub;
	struct vl *vl;
};

#define DRAG_SLOP 8
#define SWATCH 18

struct vl {
	lv_obj_t *root, *scroller, *spacer, *strip, *bubble, *empty;
	lv_obj_t *strip_lbl[STRIP_ANCHORS + 1];
	lv_obj_t *strip_dot[STRIP_ANCHORS - 2];
	const struct vlist_ops *ops;
	void *ctx;
	int count;
	struct row rows[POOL];
	uint32_t letters[MAX_LETTERS];
	int letter_first[MAX_LETTERS];
	int n_letters, extra_start, strip_last_row;
	uint32_t strip_last;
	struct vl *next;
};

static struct vl *lists;

static struct vl *get(lv_obj_t *root)
{
	return lv_obj_get_user_data(root);
}

static void row_click(lv_event_t *e)
{
	struct row *r = lv_event_get_user_data(e);

	if (r->idx >= 0 && r->idx < r->vl->count && r->vl->ops->click)
		r->vl->ops->click(r->vl->ctx, r->idx);
}

static lv_color_t text_color(const struct vrow *d)
{
	if (d->disabled)
		return ui_color_or(0x6a6a6a, ui_color_faint());
	if (d->header || d->active)
		return app.accent;
	return d->dim ? ui_color_or(0x8a8a8a, ui_color_muted()) : ui_color_text();
}

static int point_x(void)
{
	lv_point_t p;

	lv_indev_get_point(lv_indev_active(), &p);
	return p.x;
}

static void drag_start(struct row *r)
{
	r->dragging = true;
	lv_label_set_long_mode(r->text, LV_LABEL_LONG_MODE_CLIP);
	lv_obj_set_width(r->text, LV_SIZE_CONTENT);
	lv_obj_update_layout(r->text);
	r->drag_base = lv_obj_get_style_translate_x(r->text, 0);
}

static void drag_move(struct row *r, int dx)
{
	int over = lv_obj_get_width(r->text) - lv_obj_get_width(r->box), off = r->drag_base + dx;

	r->drag_dx = dx;
	if (over < 0)
		over = 0;
	if (off > 0)
		off = 0;
	if (off < -over)
		off = -over;
	lv_obj_set_style_translate_x(r->text, off, 0);
}

static void drag_restore(struct row *r)
{
	int base = r->drag_base;

	drag_start(r);
	r->drag_base = base;
	drag_move(r, r->drag_dx);
}

static void row_hold(lv_event_t *e)
{
	struct row *r = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);

	if (code == LV_EVENT_LONG_PRESSED) {
		r->holding = true;
		r->dragging = false;
		r->hold_idx = r->idx;
		r->press_x = point_x();
		return;
	}
	if (!r->holding)
		return;
	if (code == LV_EVENT_PRESSING) {
		int dx = point_x() - r->press_x;
		if (!r->dragging && abs(dx) > DRAG_SLOP)
			drag_start(r);
		if (r->dragging)
			drag_move(r, dx);
		return;
	}
	r->holding = false;
	if (code == LV_EVENT_RELEASED && !r->dragging && r->idx >= 0 && r->idx < r->vl->count && r->vl->ops->hold)
		r->vl->ops->hold(r->vl->ctx, r->idx);
}

static lv_obj_t *mk_label(lv_obj_t *parent, const lv_font_t *f)
{
	lv_obj_t *l = lv_label_create(parent);

	lv_obj_set_style_text_font(l, f, 0);
	lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
	lv_label_set_text(l, "");
	return l;
}

static void build_row(struct vl *vl, struct row *r)
{
	r->vl = vl;
	r->idx = -1;
	r->obj = lv_obj_create(vl->scroller);
	lv_obj_remove_style_all(r->obj);
	lv_obj_set_height(r->obj, ROW_PITCH - 4);
	lv_obj_set_style_radius(r->obj, 12, 0);
	lv_obj_set_style_bg_color(r->obj, ui_theme_has(UI_THEME_SOLID_CHROME) ? ui_color_raised() : app.accent,
				  LV_STATE_PRESSED);
	lv_obj_set_style_bg_opa(r->obj, ui_theme_has(UI_THEME_SOLID_CHROME) ? LV_OPA_COVER : LV_OPA_40,
				LV_STATE_PRESSED);
	if (ui_theme_has(UI_THEME_MINIMAL_CHROME))
		chrono_style_focus(r->obj, 1);
	lv_obj_set_scrollable(r->obj, false);
	lv_obj_add_event_cb(r->obj, row_click, LV_EVENT_SHORT_CLICKED, r);
	lv_obj_add_event_cb(r->obj, row_hold, LV_EVENT_LONG_PRESSED, r);
	lv_obj_add_event_cb(r->obj, row_hold, LV_EVENT_PRESSING, r);
	lv_obj_add_event_cb(r->obj, row_hold, LV_EVENT_RELEASED, r);
	lv_obj_add_event_cb(r->obj, row_hold, LV_EVENT_PRESS_LOST, r);
	r->icon = mk_label(r->obj, &lv_font_montserrat_16);
	lv_obj_align(r->icon, LV_ALIGN_LEFT_MID, 8, 0);
	r->box = lv_obj_create(r->obj);
	lv_obj_remove_style_all(r->box);
	lv_obj_set_height(r->box, LV_PCT(100));
	lv_obj_set_scrollable(r->box, false);
	lv_obj_set_clickable(r->box, false);
	r->text = mk_label(r->box, app.font.m);
	lv_obj_set_height(r->text, lv_font_get_line_height(app.font.m));
	r->sub = mk_label(r->box, app.font.s);
	lv_obj_set_height(r->sub, lv_font_get_line_height(app.font.s));
	r->right = mk_label(r->obj, app.font.s);
	lv_obj_set_style_text_color(r->right, ui_color_or(0x9a9a9a, ui_color_muted()), 0);
	r->swatch = lv_obj_create(r->obj);
	lv_obj_remove_style_all(r->swatch);
	lv_obj_set_size(r->swatch, SWATCH, SWATCH);
	lv_obj_set_style_radius(r->swatch, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(r->swatch, LV_OPA_COVER, 0);
	lv_obj_set_clickable(r->swatch, false);
	lv_obj_set_hidden(r->swatch, true);
	lv_obj_set_hidden(r->obj, true);
}

static void fit(struct row *r, int width)
{
	int w = width - r->left - r->right_w - 10;

	r->width = width;
	lv_obj_set_width(r->box, w);
	lv_obj_set_x(r->box, r->left);
	if (!r->dragging)
		lv_obj_set_width(r->text, w);
	lv_obj_set_width(r->sub, w);
}

static uint32_t hash(const char *s)
{
	uint32_t h = 2166136261u;

	while (*s)
		h = (h ^ (uint8_t)*s++) * 16777619u;
	return h;
}

static void render(struct vl *vl, struct row *r, int idx, int width)
{
	struct vrow d = { 0 };
	int left = 40, right_w = 0, edge = 8;
	uint32_t h;

	vl->ops->row(vl->ctx, idx, &d);
	h = hash(d.text);
	if (r->hold_idx != idx || r->text_hash != h)
		r->holding = r->dragging = false;
	r->idx = idx;
	r->text_hash = h;
	lv_obj_set_style_translate_x(r->text, 0, 0);
	lv_label_set_long_mode(r->text, ui_marquee_mode(d.active));
	lv_label_set_text(r->icon, d.icon ? d.icon : "");
	lv_obj_set_hidden(r->icon, !d.icon);
	if (d.icon_tint)
		lv_obj_set_style_text_color(r->icon, d.icon_color, 0);
	else
		lv_obj_remove_local_style_prop(r->icon, LV_STYLE_TEXT_COLOR, 0);
	if (!d.icon)
		left = 12;
	lv_obj_set_hidden(r->swatch, !d.swatch);
	if (d.swatch) {
		lv_obj_set_style_bg_color(r->swatch, d.swatch_color, 0);
		lv_obj_align(r->swatch, LV_ALIGN_RIGHT_MID, -12, 0);
		edge = 12 + SWATCH + 8;
		right_w = edge;
	}
	lv_label_set_text(r->right, d.right);
	if (d.right[0]) {
		lv_obj_update_layout(r->right);
		right_w = edge + lv_obj_get_width(r->right);
	}
	lv_obj_align(r->right, LV_ALIGN_RIGHT_MID, -edge, 0);
	lv_label_set_text(r->text, d.text);
	lv_obj_set_style_text_color(r->text, text_color(&d), 0);
	lv_obj_set_style_text_color(r->sub, d.disabled ? ui_color_or(0x5a5a5a, ui_color_faint()) : ui_color_or(0x9a9a9a, ui_color_muted()), 0);
	bool empty = !d.icon && !d.text[0] && !d.sub[0] && !d.right[0] && !d.swatch;
	bool sky_hdr = d.header && ui_theme_is_opensky();
	const lv_font_t *tf = sky_hdr && !d.sub[0] ? app.font.s : app.font.m;
	lv_obj_set_style_text_font(r->text, tf, 0);
	lv_obj_set_height(r->text, lv_font_get_line_height(tf));
	if (sky_hdr && !d.icon)
		left = 14;
	lv_obj_set_state(r->obj, LV_STATE_DISABLED, d.disabled);
	lv_obj_set_clickable(r->obj, !empty);
	if (sky_hdr) {
		discui_opensky_style_vlist_header(r->obj, !d.sub[0]);
	} else if (d.header) {
		lv_obj_set_style_bg_color(r->obj, ui_color_or(0x1c1c1c, ui_color_surface()), 0);
		lv_obj_set_style_bg_opa(r->obj, LV_OPA_COVER, 0);
		lv_obj_set_style_border_side(r->obj, LV_BORDER_SIDE_FULL, 0);
		lv_obj_set_style_border_width(r->obj, 0, 0);
		lv_obj_set_style_radius(r->obj, 12, 0);
	} else if (!empty && ui_theme_is_opensky()) {
		if (d.accent_tint) {
			bool dark = ui_theme_is_dark();
			lv_obj_set_style_bg_color(r->obj, dark ? lv_color_mix(app.accent, ui_color_surface(), 70) : ui_color_accent_soft(), 0);
			lv_obj_set_style_bg_opa(r->obj, LV_OPA_80, 0);
			lv_obj_set_style_radius(r->obj, 16, 0);
			lv_obj_set_style_border_side(r->obj, LV_BORDER_SIDE_FULL, 0);
			lv_obj_set_style_border_width(r->obj, 1, 0);
			lv_obj_set_style_border_color(r->obj, app.accent, 0);
			lv_obj_set_style_border_opa(r->obj, dark ? LV_OPA_60 : LV_OPA_50, 0);
		} else {
			lv_obj_set_style_bg_color(r->obj, ui_color_surface(), 0);
			lv_obj_set_style_bg_opa(r->obj, LV_OPA_70, 0);
			lv_obj_set_style_radius(r->obj, 16, 0);
			lv_obj_set_style_border_side(r->obj, LV_BORDER_SIDE_FULL, 0);
			lv_obj_set_style_border_width(r->obj, 1, 0);
			lv_obj_set_style_border_color(r->obj, ui_color_border(), 0);
			lv_obj_set_style_border_opa(r->obj, LV_OPA_40, 0);
		}
	} else if (ui_theme_has(UI_THEME_MINIMAL_CHROME)) {
		if (d.header) {
			lv_obj_set_style_bg_color(r->obj, ui_color_surface(), 0);
			lv_obj_set_style_bg_opa(r->obj, LV_OPA_TRANSP, 0);
			lv_obj_set_style_radius(r->obj, 0, 0);
			lv_obj_set_style_border_side(r->obj, LV_BORDER_SIDE_BOTTOM, 0);
			lv_obj_set_style_border_width(r->obj, 1, 0);
			lv_obj_set_style_border_color(r->obj, ui_color_border(), 0);
			lv_obj_set_style_border_opa(r->obj, LV_OPA_80, 0);
		} else if (!empty && (d.active || d.accent_tint)) {
			lv_obj_set_style_bg_color(r->obj, ui_color_accent_soft(), 0);
			lv_obj_set_style_bg_opa(r->obj, LV_OPA_COVER, 0);
			lv_obj_set_style_radius(r->obj, 14, 0);
			lv_obj_set_style_border_side(r->obj, LV_BORDER_SIDE_FULL, 0);
			lv_obj_set_style_border_width(r->obj, 1, 0);
			lv_obj_set_style_border_color(r->obj, app.accent, 0);
			lv_obj_set_style_border_opa(r->obj, LV_OPA_80, 0);
		} else if (!empty) {
			lv_obj_set_style_bg_color(r->obj, ui_color_surface(), 0);
			lv_obj_set_style_bg_opa(r->obj, LV_OPA_TRANSP, 0);
			lv_obj_set_style_radius(r->obj, 12, 0);
			lv_obj_set_style_border_side(r->obj, LV_BORDER_SIDE_BOTTOM, 0);
			lv_obj_set_style_border_width(r->obj, 1, 0);
			lv_obj_set_style_border_color(r->obj, ui_color_border(), 0);
			lv_obj_set_style_border_opa(r->obj, LV_OPA_40, 0);
		} else {
			lv_obj_set_style_bg_opa(r->obj, LV_OPA_TRANSP, 0);
			lv_obj_set_style_border_width(r->obj, 0, 0);
		}
	} else if (ui_theme_has(UI_THEME_SMOKED_CARDS)) {
		cassette_style_vlist_row(r->obj, &d, empty);
	} else {
		lv_obj_set_style_bg_color(r->obj, ui_color_surface(), 0);
		lv_obj_set_style_bg_opa(r->obj, LV_OPA_TRANSP, 0);
		lv_obj_set_style_border_side(r->obj, LV_BORDER_SIDE_FULL, 0);
		lv_obj_set_style_border_width(r->obj, 0, 0);
		lv_obj_set_style_radius(r->obj, 12, 0);
	}
	lv_label_set_text(r->sub, d.sub);
	lv_obj_set_hidden(r->sub, !d.sub[0]);
	r->left = left;
	r->right_w = right_w;
	fit(r, width);
	if (d.sub[0]) {
		lv_obj_align(r->text, LV_ALIGN_TOP_LEFT, 0, 4);
		lv_obj_align(r->sub, LV_ALIGN_BOTTOM_LEFT, 0, -4);
	} else if (sky_hdr) {
		lv_obj_align(r->text, LV_ALIGN_BOTTOM_LEFT, 0, -6);
	} else {
		lv_obj_align(r->text, LV_ALIGN_LEFT_MID, 0, 0);
	}
	if (r->dragging)
		drag_restore(r);
}

static void layout(struct vl *vl, bool force)
{
	lv_area_t c;
	int sy = lv_obj_get_scroll_y(vl->scroller), h, cw, w, x0, bot_lim, first;
	bool has_strip = vl->n_letters > 1 && !lv_obj_is_hidden(vl->strip);

	lv_obj_get_coords(vl->scroller, &c);
	h = lv_area_get_height(&c);
	cw = lv_area_get_width(&c);
	if (has_strip) {
		int strip_x = SCR_R + STRIP_RIGHT - STRIP_W - c.x1;
		int strip_y = SCR_R - STRIP_H / 2 - c.y1;
		if (h >= STRIP_H && strip_y >= 0 && strip_y + STRIP_H <= h)
			lv_obj_align(vl->strip, LV_ALIGN_TOP_LEFT, strip_x, strip_y);
		else
			lv_obj_align(vl->strip, LV_ALIGN_RIGHT_MID, -(SCR_R - STRIP_RIGHT), 0);
	}
	w = cw - 12 < COL_W ? cw - 12 : COL_W;
	x0 = SCR_R - w / 2 - c.x1;
	if (x0 < 6)
		x0 = 6;
	if (x0 + w > cw - 6)
		x0 = cw - w - 6;
	bot_lim = c.y2 < BOT_LIMIT ? c.y2 : BOT_LIMIT;

	first = sy / ROW_PITCH;
	if (first < 0)
		first = 0;
	for (int k = 0; k < POOL; k++) {
		int idx = first + k;
		struct row *r = &vl->rows[idx % POOL];
		if (idx >= vl->count || idx * ROW_PITCH - sy > h) {
			lv_obj_set_hidden(r->obj, true);
			continue;
		}
		int y = idx * ROW_PITCH;
		int top = c.y1 + y - sy + 2;
		int bot = top + ROW_PITCH - 4;
		if (bot >= bot_lim || top <= c.y1 - EDGE_FADE_PX) {
			lv_obj_set_hidden(r->obj, true);
			continue;
		}
		int opa = LV_OPA_COVER;
		if (top < c.y1) {
			int top_opa = (top - (c.y1 - EDGE_FADE_PX)) * LV_OPA_COVER / EDGE_FADE_PX;
			if (top_opa < opa)
				opa = top_opa;
		}
		if (bot > bot_lim - EDGE_FADE_PX) {
			int bot_opa = (bot_lim - bot) * LV_OPA_COVER / EDGE_FADE_PX;
			if (bot_opa < opa)
				opa = bot_opa;
		}
		if (opa <= 0) {
			lv_obj_set_hidden(r->obj, true);
			continue;
		}
		lv_obj_set_pos(r->obj, x0, y + 2);
		lv_obj_set_width(r->obj, w);
		lv_obj_set_style_opa(r->obj, opa, 0);
		lv_obj_set_hidden(r->obj, false);
		if (force || r->idx != idx)
			render(vl, r, idx, w);
		else if (r->width != w)
			fit(r, w);
	}
}

static void on_scroll(lv_event_t *e)
{
	layout(lv_event_get_user_data(e), false);
}

static void build_letters(struct vl *vl)
{
	vl->n_letters = 0;
	if (!vl->ops->letter || vl->count < MIN_FOR_INDEX || !set_get_bool("ui.index"))
		return;
	uint32_t prev = 0;
	for (int i = 0; i < vl->count && vl->n_letters < MAX_LETTERS; i++) {
		uint32_t l = vl->ops->letter(vl->ctx, i);
		if (!l || l == prev)
			continue;
		bool seen = false;
		for (int j = 0; j < vl->n_letters; j++)
			if (vl->letters[j] == l)
				seen = true;
		if (!seen) {
			vl->letters[vl->n_letters] = l;
			vl->letter_first[vl->n_letters++] = i;
		}
		prev = l;
	}
	for (int i = 1; i < vl->n_letters; i++) {
		uint32_t l = vl->letters[i];
		int f = vl->letter_first[i], j = i - 1;
		while (j >= 0 && vl->letters[j] > l) {
			vl->letters[j + 1] = vl->letters[j];
			vl->letter_first[j + 1] = vl->letter_first[j];
			j--;
		}
		vl->letters[j + 1] = l;
		vl->letter_first[j + 1] = f;
	}
	vl->extra_start = vl->n_letters;
	for (int i = 0; i < vl->n_letters; i++) {
		if (vl->letters[i] > 'Z') {
			vl->extra_start = i;
			break;
		}
	}
}

static int anchor_y(int k, bool has_extra)
{
	int n = has_extra ? STRIP_ANCHORS + 1 : STRIP_ANCHORS;

	return STRIP_PAD + k * (STRIP_H - 2 * STRIP_PAD) / (n - 1);
}

static void strip_text(struct vl *vl)
{
	bool extra = vl->extra_start < vl->n_letters;
	int n = extra ? STRIP_ANCHORS + 1 : STRIP_ANCHORS;

	for (int k = 0; k < STRIP_ANCHORS + 1; k++) {
		bool vis = k < n;
		lv_obj_set_hidden(vl->strip_lbl[k], !vis);
		if (vis)
			lv_obj_align(vl->strip_lbl[k], LV_ALIGN_CENTER, 0, anchor_y(k, extra) - STRIP_H / 2);
	}
	for (int d = 0; d < STRIP_ANCHORS - 2; d++) {
		int mid = (anchor_y(d + 1, extra) + anchor_y(d + 2, extra)) / 2;
		lv_obj_align(vl->strip_dot[d], LV_ALIGN_CENTER, 0, mid - STRIP_H / 2);
	}
}

static int strip_target(const struct vl *vl, int rel_y, uint32_t *letter_out)
{
	static const uint8_t az[STRIP_ANCHORS - 1] = { 0, 4, 8, 12, 17, 21, 25 };
	bool extra = vl->extra_start < vl->n_letters;
	int y0 = anchor_y(0, extra), y1 = anchor_y(1, extra);
	int yz = anchor_y(STRIP_ANCHORS - 1, extra);
	uint32_t target;

	if (rel_y <= (y0 + y1) / 2) {
		target = '#';
	} else if (extra && rel_y > (yz + anchor_y(STRIP_ANCHORS, extra)) / 2) {
		int split = (yz + anchor_y(STRIP_ANCHORS, extra)) / 2 + 1;
		int n_ext = vl->n_letters - vl->extra_start;
		int span = STRIP_H - split;
		int e = span > 0 ? (rel_y - split) * n_ext / span : 0;
		if (e < 0)
			e = 0;
		if (e >= n_ext)
			e = n_ext - 1;
		int k = vl->extra_start + e;
		*letter_out = vl->letters[k];
		return vl->letter_first[k];
	} else {
		if (rel_y < y1)
			rel_y = y1;
		if (rel_y > yz)
			rel_y = yz;
		int s = 1;
		while (s < STRIP_ANCHORS - 2 && rel_y > anchor_y(s + 1, extra))
			s++;
		int ya = anchor_y(s, extra), yb = anchor_y(s + 1, extra), dy = yb - ya;
		int da = az[s] - az[s - 1];
		int off = dy > 0 ? ((rel_y - ya) * da + dy / 2) / dy : 0;
		target = 'A' + az[s - 1] + off;
	}
	*letter_out = target;
	int k = 0;
	while (k < vl->n_letters - 1 && vl->letters[k] < target)
		k++;
	return vl->letter_first[k];
}

static void strip_touch(lv_event_t *e)
{
	struct vl *vl = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	lv_point_t p;
	lv_area_t a;
	uint32_t target;
	char buf[8];
	int row_idx;

	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		lv_obj_set_hidden(vl->bubble, true);
		vl->strip_last = 0;
		vl->strip_last_row = -1;
		return;
	}
	if (!vl->n_letters)
		return;
	lv_indev_get_point(lv_indev_active(), &p);
	lv_obj_get_coords(vl->strip, &a);
	row_idx = strip_target(vl, p.y - a.y1, &target);
	if (target == vl->strip_last)
		return;
	vl->strip_last = target;
	buf[utf8_put(buf, target)] = 0;
	lv_label_set_text(lv_obj_get_child(vl->bubble, 0), buf);
	lv_obj_set_hidden(vl->bubble, false);
	if (row_idx != vl->strip_last_row) {
		vl->strip_last_row = row_idx;
		vlist_scroll_to(vl->root, row_idx, false);
	}
}

static void on_delete(lv_event_t *e)
{
	struct vl *vl = lv_event_get_user_data(e);

	for (struct vl **p = &lists; *p; p = &(*p)->next)
		if (*p == vl) {
			*p = vl->next;
			break;
		}
	free(vl);
}

lv_obj_t *vlist_create(lv_obj_t *parent, const struct vlist_ops *ops, void *ctx)
{
	struct vl *vl = calloc(1, sizeof(*vl));

	vl->ops = ops;
	vl->ctx = ctx;
	vl->next = lists;
	lists = vl;
	vl->root = lv_obj_create(parent);
	lv_obj_remove_style_all(vl->root);
	lv_obj_set_scrollable(vl->root, false);
	lv_obj_set_user_data(vl->root, vl);
	lv_obj_add_event_cb(vl->root, on_delete, LV_EVENT_DELETE, vl);

	vl->scroller = lv_obj_create(vl->root);
	lv_obj_remove_style_all(vl->scroller);
	lv_obj_set_size(vl->scroller, LV_PCT(100), LV_PCT(100));
	lv_obj_set_scroll_dir(vl->scroller, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(vl->scroller, LV_SCROLLBAR_MODE_OFF);
	lv_obj_add_event_cb(vl->scroller, on_scroll, LV_EVENT_SCROLL, vl);
	vl->spacer = lv_obj_create(vl->scroller);
	lv_obj_remove_style_all(vl->spacer);
	lv_obj_set_width(vl->spacer, 1);
	lv_obj_set_clickable(vl->spacer, false);
	for (int i = 0; i < POOL; i++)
		build_row(vl, &vl->rows[i]);

	vl->empty = ui_label(vl->root, app.font.m, "");
	lv_obj_set_style_text_color(vl->empty, ui_color_or(0x8a8a8a, ui_color_muted()), 0);
	lv_obj_align(vl->empty, LV_ALIGN_TOP_MID, 0, 60);
	lv_obj_set_hidden(vl->empty, true);

	static const char *const sym[STRIP_ANCHORS + 1] = { "#", "A", "E", "I", "M", "R", "V", "Z", "+" };
	vl->strip = lv_obj_create(vl->root);
	lv_obj_remove_style_all(vl->strip);
	lv_obj_set_size(vl->strip, STRIP_W, STRIP_H);
	lv_obj_align(vl->strip, LV_ALIGN_RIGHT_MID, -(SCR_R - STRIP_RIGHT), 0);
	lv_obj_set_style_bg_color(vl->strip, ui_color_or(0x303030, ui_color_raised()), 0);
	lv_obj_set_style_bg_opa(vl->strip, LV_OPA_60, 0);
	lv_obj_set_style_radius(vl->strip, 17, 0);
	lv_obj_add_event_cb(vl->strip, strip_touch, LV_EVENT_PRESSED, vl);
	lv_obj_add_event_cb(vl->strip, strip_touch, LV_EVENT_PRESSING, vl);
	lv_obj_add_event_cb(vl->strip, strip_touch, LV_EVENT_RELEASED, vl);
	lv_obj_add_event_cb(vl->strip, strip_touch, LV_EVENT_PRESS_LOST, vl);
	for (int k = 0; k < STRIP_ANCHORS + 1; k++) {
		lv_obj_t *l = mk_label(vl->strip, &lv_font_montserrat_14);
		lv_obj_set_style_text_color(l, ui_color_text(), 0);
		lv_label_set_text(l, sym[k]);
		vl->strip_lbl[k] = l;
	}
	for (int d = 0; d < STRIP_ANCHORS - 2; d++) {
		lv_obj_t *dot = lv_obj_create(vl->strip);
		lv_obj_remove_style_all(dot);
		lv_obj_set_size(dot, 3, 3);
		lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_color(dot, ui_color_or(0x9a9a9a, ui_color_muted()), 0);
		lv_obj_set_style_bg_opa(dot, LV_OPA_70, 0);
		lv_obj_set_clickable(dot, false);
		vl->strip_dot[d] = dot;
	}
	vl->strip_last_row = -1;
	lv_obj_set_hidden(vl->strip, true);

	vl->bubble = lv_obj_create(vl->root);
	lv_obj_remove_style_all(vl->bubble);
	lv_obj_set_size(vl->bubble, 96, 96);
	lv_obj_set_style_radius(vl->bubble, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(vl->bubble, app.accent, 0);
	lv_obj_set_style_bg_opa(vl->bubble, LV_OPA_90, 0);
	lv_obj_center(vl->bubble);
	lv_obj_set_clickable(vl->bubble, false);
	lv_obj_t *bl = lv_label_create(vl->bubble);
	lv_obj_set_style_text_font(bl, app.font.clock, 0);
	lv_obj_set_style_text_color(bl, ui_color_on_accent(), 0);
	lv_obj_center(bl);
	lv_obj_set_hidden(vl->bubble, true);
	return vl->root;
}

void vlist_set_empty(lv_obj_t *root, const char *text)
{
	lv_label_set_text(get(root)->empty, tr(text));
}

void vlist_reload(lv_obj_t *root)
{
	struct vl *vl = get(root);

	vl->count = vl->ops->count(vl->ctx);
	lv_obj_set_height(vl->spacer, vl->count * ROW_PITCH + TAIL_PAD);
	for (int i = 0; i < POOL; i++) {
		vl->rows[i].idx = -1;
		lv_obj_set_style_opa(vl->rows[i].obj, LV_OPA_COVER, 0);
		lv_obj_set_hidden(vl->rows[i].obj, true);
	}
	vl->strip_last = 0;
	vl->strip_last_row = -1;
	build_letters(vl);
	lv_obj_set_hidden(vl->strip, vl->n_letters < 2);
	if (vl->n_letters >= 2)
		strip_text(vl);
	lv_obj_set_hidden(vl->empty, vl->count > 0 || !lv_label_get_text(vl->empty)[0]);
	lv_obj_update_layout(root);
	layout(vl, true);
}

void vlist_refresh(lv_obj_t *root)
{
	layout(get(root), true);
}

void vlist_scroll_to(lv_obj_t *root, int idx, bool center)
{
	struct vl *vl = get(root);
	int h = lv_obj_get_height(vl->scroller), y = idx * ROW_PITCH;

	if (center)
		y -= h / 2 - ROW_PITCH / 2;
	if (y < 0)
		y = 0;
	lv_obj_update_layout(root);
	lv_obj_scroll_to_y(vl->scroller, y, LV_ANIM_OFF);
	layout(vl, false);
}

int vlist_first(lv_obj_t *root)
{
	int f = lv_obj_get_scroll_y(get(root)->scroller) / ROW_PITCH;
	return f < 0 ? 0 : f;
}

int vlist_count(lv_obj_t *root)
{
	return get(root)->count;
}

static bool under(const lv_obj_t *o, const lv_obj_t *ancestor)
{
	for (; o; o = lv_obj_get_parent(o))
		if (o == ancestor)
			return true;
	return false;
}

lv_obj_t *vlist_top(void)
{
	lv_obj_t *modal = ui_modal_top(NULL, NULL);

	for (struct vl *vl = lists; vl; vl = vl->next) {
		if (modal ? !under(vl->root, modal) : lv_obj_get_screen(vl->root) != lv_screen_active())
			continue;
		if (lv_obj_is_visible(vl->root))
			return vl->root;
	}
	return NULL;
}

void vlist_get_row(lv_obj_t *root, int idx, struct vrow *r)
{
	struct vl *vl = get(root);

	memset(r, 0, sizeof(*r));
	vl->ops->row(vl->ctx, idx, r);
}

bool vlist_has_hold(lv_obj_t *root)
{
	return get(root)->ops->hold != NULL;
}

lv_obj_t *vlist_row_obj(lv_obj_t *root, int idx)
{
	struct row *r = &get(root)->rows[idx % POOL];

	lv_obj_update_layout(root);
	return r->idx == idx && !lv_obj_is_hidden(r->obj) ? r->obj : NULL;
}

int vlist_row_of(const lv_obj_t *obj)
{
	for (struct vl *vl = lists; vl; vl = vl->next)
		for (int i = 0; i < POOL; i++)
			if (vl->rows[i].obj == obj)
				return vl->rows[i].idx;
	return -1;
}

bool vlist_is_part(const lv_obj_t *obj)
{
	for (struct vl *vl = lists; vl; vl = vl->next)
		if (obj == vl->root || obj == vl->scroller || obj == vl->spacer)
			return true;
	return false;
}
