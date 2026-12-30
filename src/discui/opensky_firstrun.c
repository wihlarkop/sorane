/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Open Sky First-Run Welcome overlay.
 * Shown once on first launch of a fresh data directory when an Open Sky theme
 * is active. Persists completion via a lightweight marker file
 * (`disc_data_path("ui.welcomed")`) instead of settings_schema.c.
 */
#include "lang.h"
#include "ui.h"

#include <disc/paths.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FR_BG_HEX          0x0B192CU
#define FR_RING_HEX        0x8AD8FAU
#define FR_RING_OUT_HEX    0x6EC6F0U
#define FR_CARD_FILL_HEX   0x94CBEBU
#define FR_CARD_BORDER_HEX 0xB8E6FFU
#define FR_MOON_HEX        0xFFE199U
#define FR_TITLE_HEX       0xF2FAFFU
#define FR_SUB_HEX         0xB4D4ECU
#define FR_BODY_HEX        0xE4F3FFU
#define FR_ACCENT_HEX      0x51CEE3U
#define FR_ON_ACCENT_HEX   0x071B42U
#define FR_SKIP_HEX        0x9ABBD6U
#define FR_BADGE_ICON_HEX  0x7EE2F5U

#define FR_CARD_W          276
#define FR_CARD_H          214
#define FR_CARD_X          ((SCR_W - FR_CARD_W) / 2)
#define FR_CARD_Y          73
#define FR_CARD_R          30

#define FR_MOON_D          20
#define FR_MOON_CUT_D      17
#define FR_MOON_X          ((SCR_W - FR_MOON_D) / 2)
#define FR_MOON_Y          33

#define FR_SWIPE_MIN_PX    36
#define FR_DOT_Y           300
#define FR_STEP_COUNT      2

struct star_pt {
	int16_t cx, cy;
	uint8_t size;
	uint8_t opa;
	uint32_t color;
};

struct firstrun {
	lv_obj_t *root;
	lv_obj_t *steps[FR_STEP_COUNT];
	lv_obj_t *dots[FR_STEP_COUNT];
	lv_obj_t *skip_btn;
	int step;
	int press_x;
	int press_y;
};

static struct firstrun *cur_fr;

static const struct star_pt stars[] = {
	{  74,  54, 3, 210, 0xE8F4FFU },
	{ 116,  40, 7, 235, 0xBFEAFFU },
	{ 148,  30, 2, 180, 0xDCEEFFU },
	{ 212,  30, 2, 180, 0xDCEEFFU },
	{ 244,  40, 7, 235, 0xBFEAFFU },
	{ 286,  54, 3, 210, 0xE8F4FFU },
	{  24, 148, 2, 175, 0xCCE8FFU },
	{  22, 212, 3, 195, 0xBFEAFFU },
	{ 336, 148, 2, 175, 0xCCE8FFU },
	{ 338, 212, 3, 195, 0xBFEAFFU },
	{  96, 304, 2, 165, 0xDCEEFFU },
	{ 264, 304, 2, 165, 0xDCEEFFU },
};

static bool lock_visible(void)
{
	return app.sys.locked && app.sys.screen_on && app.sys.connected;
}

static void write_marker(void)
{
	const char *path = disc_data_path("ui.welcomed");
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);

	if (fd < 0)
		return;
	if (write(fd, "1\n", 2) < 0) {
		/* Best-effort marker write. */
	}
	close(fd);
}

static lv_obj_t *make_obj(lv_obj_t *parent, int x, int y, int w, int h)
{
	lv_obj_t *o = lv_obj_create(parent);

	lv_obj_remove_style_all(o);
	lv_obj_set_clickable(o, false);
	lv_obj_set_scrollable(o, false);
	lv_obj_set_pos(o, x, y);
	lv_obj_set_size(o, w, h);
	return o;
}

static lv_obj_t *make_ring(lv_obj_t *parent, int d, uint32_t color, lv_opa_t opa)
{
	lv_obj_t *o = make_obj(parent, (SCR_W - d) / 2, (SCR_H - d) / 2, d, d);

	lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(o, 1, 0);
	lv_obj_set_style_border_color(o, lv_color_hex(color), 0);
	lv_obj_set_style_border_opa(o, opa, 0);
	return o;
}

static lv_obj_t *make_circle(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, lv_opa_t opa)
{
	lv_obj_t *o = make_obj(parent, x, y, w, h);

	lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
	lv_obj_set_style_bg_opa(o, opa, 0);
	return o;
}

static void add_stars(lv_obj_t *parent)
{
	for (size_t i = 0; i < sizeof(stars) / sizeof(stars[0]); i++) {
		const struct star_pt *st = &stars[i];
		int r = st->size / 2;

		if (st->size <= 3) {
			make_circle(parent, st->cx - r, st->cy - r, st->size, st->size, st->color, st->opa);
		} else {
			make_circle(parent, st->cx - r, st->cy, st->size, 1, st->color, st->opa);
			make_circle(parent, st->cx, st->cy - r, 1, st->size, st->color, st->opa);
			make_circle(parent, st->cx - 1, st->cy - 1, 3, 3, st->color, st->opa);
		}
	}
}

static void add_moon(lv_obj_t *parent)
{
	make_circle(parent, FR_MOON_X, FR_MOON_Y, FR_MOON_D, FR_MOON_D, FR_MOON_HEX, LV_OPA_COVER);
	make_circle(parent, FR_MOON_X + 5, FR_MOON_Y - 3, FR_MOON_CUT_D, FR_MOON_CUT_D, FR_BG_HEX, LV_OPA_COVER);
}

static lv_obj_t *make_pill_btn(lv_obj_t *parent, const char *text, int w, int h, lv_event_cb_t cb, void *ud)
{
	lv_obj_t *btn = lv_button_create(parent);
	lv_obj_t *lbl = ui_label(btn, app.font.m ? app.font.m : &lv_font_montserrat_16, tr(text));

	lv_obj_set_size(btn, w, h);
	lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(btn, lv_color_hex(FR_ACCENT_HEX), 0);
	lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_color(btn, lv_color_hex(0x7DE2F3U), LV_STATE_PRESSED);
	lv_obj_set_style_border_width(btn, 0, 0);
	lv_obj_set_style_shadow_width(btn, 0, 0);
	lv_obj_set_style_pad_all(btn, 0, 0);
	lv_obj_set_style_text_color(lbl, lv_color_hex(FR_ON_ACCENT_HEX), 0);
	lv_obj_center(lbl);
	lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, ud);
	return btn;
}

static void add_gesture_row(lv_obj_t *parent, int y, const char *sym, const char *text)
{
	const lv_font_t *font = &lv_font_montserrat_14;
	lv_obj_t *row = make_obj(parent, 12, y, FR_CARD_W - 24, 30);
	lv_obj_t *badge = make_circle(row, 0, 3, 24, 24, FR_ACCENT_HEX, 36);
	lv_obj_t *icon = ui_label(badge, &lv_font_montserrat_14, sym);
	lv_obj_t *lbl = ui_label(row, font, tr(text));

	lv_obj_set_clickable(icon, false);
	lv_obj_set_style_text_color(icon, lv_color_hex(FR_BADGE_ICON_HEX), 0);
	lv_obj_center(icon);

	lv_obj_set_clickable(lbl, false);
	lv_obj_set_width(lbl, FR_CARD_W - 54);
	lv_label_set_long_mode(lbl, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_color(lbl, lv_color_hex(FR_BODY_HEX), 0);
	lv_obj_set_style_text_line_space(lbl, 1, 0);
	lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 30, 0);
}

static void show_step(struct firstrun *f, int step)
{
	if (step < 0)
		step = 0;
	if (step >= FR_STEP_COUNT)
		step = FR_STEP_COUNT - 1;
	f->step = step;

	for (int i = 0; i < FR_STEP_COUNT; i++) {
		bool active = (i == step);

		lv_obj_set_hidden(f->steps[i], !active);
		lv_obj_set_size(f->dots[i], active ? 16 : 6, 6);
		lv_obj_set_style_bg_color(f->dots[i], lv_color_hex(active ? FR_ACCENT_HEX : 0xCFE8FFU), 0);
		lv_obj_set_style_bg_opa(f->dots[i], active ? 240 : 95, 0);
	}
	/* Keep total width of [dot0, gap=8, dot1] (16+8+6 = 30) centered on SCR_W/2. */
	if (step == 0) {
		lv_obj_set_pos(f->dots[0], SCR_R - 15, FR_DOT_Y);
		lv_obj_set_pos(f->dots[1], SCR_R + 9, FR_DOT_Y);
	} else {
		lv_obj_set_pos(f->dots[0], SCR_R - 15, FR_DOT_Y);
		lv_obj_set_pos(f->dots[1], SCR_R - 1, FR_DOT_Y);
	}
	lv_obj_set_hidden(f->skip_btn, step != 0);
}

static void on_next(lv_event_t *e)
{
	struct firstrun *f = lv_event_get_user_data(e);

	if (f && f == cur_fr)
		show_step(f, 1);
}

static void on_finish(lv_event_t *e)
{
	struct firstrun *f = lv_event_get_user_data(e);

	if (f && f == cur_fr)
		opensky_firstrun_dismiss();
}

static void on_root_touch(lv_event_t *e)
{
	struct firstrun *f = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *in = lv_indev_active();
	lv_point_t p;

	if (!f || f != cur_fr || !in)
		return;
	lv_indev_get_point(in, &p);
	if (code == LV_EVENT_PRESSED) {
		f->press_x = p.x;
		f->press_y = p.y;
	} else if (code == LV_EVENT_RELEASED) {
		int dx = p.x - f->press_x;
		int dy = p.y - f->press_y;

		if (abs(dx) >= FR_SWIPE_MIN_PX && abs(dx) > abs(dy)) {
			if (dx < 0 && f->step == 0)
				show_step(f, 1);
			else if (dx > 0 && f->step == 1)
				show_step(f, 0);
		}
	}
}

static void on_delete(lv_event_t *e)
{
	struct firstrun *f = lv_event_get_user_data(e);

	if (!f)
		return;
	if (cur_fr == f)
		cur_fr = NULL;
	free(f);
}

static void build_step1(struct firstrun *f, lv_obj_t *card)
{
	const lv_font_t *title_font = app.font.l ? app.font.l : &lv_font_montserrat_20;
	const lv_font_t *sub_font = app.font.s ? app.font.s : &lv_font_montserrat_16;
	lv_obj_t *step = make_obj(card, 0, 0, FR_CARD_W, FR_CARD_H);
	lv_obj_t *title = ui_label(step, title_font, tr("Welcome to Sorane"));
	lv_obj_t *sub = ui_label(step, sub_font, tr("Custom Open Sky UI for Snowsky Disc"));
	lv_obj_t *next = make_pill_btn(step, "Next", 136, 42, on_next, f);

	lv_obj_set_clickable(title, false);
	lv_obj_set_width(title, FR_CARD_W - 28);
	lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(title, lv_color_hex(FR_TITLE_HEX), 0);
	lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 34);

	lv_obj_set_clickable(sub, false);
	lv_obj_set_width(sub, FR_CARD_W - 44);
	lv_label_set_long_mode(sub, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(sub, lv_color_hex(FR_SUB_HEX), 0);
	lv_obj_set_style_text_line_space(sub, 4, 0);
	lv_obj_align(sub, LV_ALIGN_TOP_MID, 0, 74);

	lv_obj_align(next, LV_ALIGN_TOP_MID, 0, 148);
	f->steps[0] = step;
}

static void build_step2(struct firstrun *f, lv_obj_t *card)
{
	const lv_font_t *title_font = app.font.l ? app.font.l : &lv_font_montserrat_20;
	lv_obj_t *step = make_obj(card, 0, 0, FR_CARD_W, FR_CARD_H);
	lv_obj_t *title = ui_label(step, title_font, tr("Quick gestures"));
	lv_obj_t *start = make_pill_btn(step, "Get started", 152, 42, on_finish, f);

	lv_obj_set_clickable(title, false);
	lv_obj_set_width(title, FR_CARD_W - 28);
	lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(title, lv_color_hex(FR_TITLE_HEX), 0);
	lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 18);

	add_gesture_row(step, 54, LV_SYMBOL_DOWN, "Swipe down: quick controls");
	add_gesture_row(step, 88, LV_SYMBOL_UP, "Swipe up on lock to unlock");
	add_gesture_row(step, 122, LV_SYMBOL_AUDIO, "Tap Library > Songs to play");

	lv_obj_align(start, LV_ALIGN_TOP_MID, 0, 158);
	f->steps[1] = step;
}

void opensky_firstrun_open(void)
{
	struct firstrun *f;
	lv_obj_t *card;
	lv_obj_t *skip_lbl;

	if (!ui_theme_is_opensky() || app.sys.shutting_down)
		return;
	if (cur_fr) {
		lv_obj_move_foreground(cur_fr->root);
		status_set_visible(false);
		return;
	}

	f = calloc(1, sizeof(*f));
	if (!f)
		return;

	f->root = make_obj(lv_layer_top(), 0, 0, SCR_W, SCR_H);
	lv_obj_set_clickable(f->root, true);
	lv_obj_set_style_bg_color(f->root, lv_color_hex(FR_BG_HEX), 0);
	lv_obj_set_style_bg_opa(f->root, LV_OPA_COVER, 0);
	lv_obj_add_event_cb(f->root, on_root_touch, LV_EVENT_PRESSED, f);
	lv_obj_add_event_cb(f->root, on_root_touch, LV_EVENT_RELEASED, f);
	lv_obj_add_event_cb(f->root, on_delete, LV_EVENT_DELETE, f);

	/* Calm midnight sky ring, stars, and crescent moon framing the glass card. */
	make_ring(f->root, 340, FR_RING_HEX, 36);
	make_ring(f->root, 326, FR_RING_OUT_HEX, 16);
	add_stars(f->root);
	add_moon(f->root);

	/* Centered frosted glass card inside the 360x360 round bezel. */
	card = make_obj(f->root, FR_CARD_X, FR_CARD_Y, FR_CARD_W, FR_CARD_H);
	lv_obj_set_style_radius(card, FR_CARD_R, 0);
	lv_obj_set_style_bg_color(card, lv_color_hex(FR_CARD_FILL_HEX), 0);
	lv_obj_set_style_bg_opa(card, 26, 0);
	lv_obj_set_style_border_width(card, 1, 0);
	lv_obj_set_style_border_color(card, lv_color_hex(FR_CARD_BORDER_HEX), 0);
	lv_obj_set_style_border_opa(card, 62, 0);
	lv_obj_set_style_shadow_width(card, 0, 0);

	build_step1(f, card);
	build_step2(f, card);

	for (int i = 0; i < FR_STEP_COUNT; i++)
		f->dots[i] = make_circle(f->root, SCR_R, FR_DOT_Y, 6, 6, 0xCFE8FFU, 95);

	f->skip_btn = lv_button_create(f->root);
	lv_obj_remove_style_all(f->skip_btn);
	lv_obj_set_size(f->skip_btn, 72, 26);
	lv_obj_align(f->skip_btn, LV_ALIGN_TOP_MID, 0, 314);
	lv_obj_set_style_radius(f->skip_btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(f->skip_btn, lv_color_hex(FR_CARD_FILL_HEX), LV_STATE_PRESSED);
	lv_obj_set_style_bg_opa(f->skip_btn, 28, LV_STATE_PRESSED);
	lv_obj_add_event_cb(f->skip_btn, on_finish, LV_EVENT_CLICKED, f);
	skip_lbl = ui_label(f->skip_btn, &lv_font_montserrat_14, tr("Skip"));
	lv_obj_set_style_text_color(skip_lbl, lv_color_hex(FR_SKIP_HEX), 0);
	lv_obj_center(skip_lbl);

	cur_fr = f;
	show_step(f, 0);
	status_set_visible(false);
	lv_obj_move_foreground(f->root);
}

void opensky_firstrun_boot(bool reopen)
{
	const char *env;

	if (reopen || app.safe_mode || !ui_theme_is_opensky())
		return;
	env = getenv("DISCUI_FIRSTRUN");
	if (env && !strcmp(env, "0"))
		return;
	if (!env && app.host)
		return;
	if (access(disc_data_path("ui.welcomed"), F_OK) == 0)
		return;
	opensky_firstrun_open();
}

void opensky_firstrun_dismiss(void)
{
	write_marker();
	if (!cur_fr)
		return;
	lv_obj_delete(cur_fr->root);
	status_set_visible(!lock_visible());
}

bool opensky_firstrun_active(void)
{
	return cur_fr != NULL;
}
