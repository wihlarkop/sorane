/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "lang.h"
#include "ui.h"

#include <disc/paths.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SPLASH_BG_HEX         0x0B192CU
#define SPLASH_ARC_CORE_HEX   0xCCF3FFU
#define SPLASH_ARC_MID_HEX    0xB6ECFFU
#define SPLASH_ARC_HEX        0xA8E6FFU
#define SPLASH_GLOW_IN_HEX    0x8AD8FAU
#define SPLASH_GLOW_MID_HEX   0x6EC6F0U
#define SPLASH_GLOW_OUT_HEX   0x4EAEE0U
#define SPLASH_MOON_HEX       0xFFE199U

#define SPLASH_TICK_MS        25
#define SPLASH_BG_ENTER_MS    300
#define SPLASH_ARC_MS         700
#define SPLASH_MOON_START_MS  300
#define SPLASH_MOON_END_MS    1000
#define SPLASH_MOON_FADE_MS   340
#define SPLASH_WORD_START_MS  650
#define SPLASH_WORD_END_MS    1300
#define SPLASH_EXIT_FG_START  1800
#define SPLASH_EXIT_FG_END    2000
#define SPLASH_EXIT_BG_START  2000
#define SPLASH_EXIT_BG_END    2250
#define SPLASH_TOTAL_MS       2250

#define SHUTDOWN_STAR_START_MS   150
#define SHUTDOWN_STAR_STAGGER_MS 20
#define SHUTDOWN_STAR_FADE_MS    380
#define SHUTDOWN_LABEL_START_MS  150
#define SHUTDOWN_LABEL_END_MS    650
#define SHUTDOWN_LABEL_Y_START   194
#define SHUTDOWN_LABEL_Y_END     200
#define SHUTDOWN_MOON_START_MS   250
#define SHUTDOWN_MOON_END_MS     900
#define SHUTDOWN_MOON_Y_END      153
#define SHUTDOWN_ARC_START_MS    500
#define SHUTDOWN_ARC_END_MS      1250
#define SHUTDOWN_ARC_FADE_START  1100
#define SHUTDOWN_TOTAL_MS        1350

#define ARC_D                 520
#define ARC_X                 ((SCR_W - ARC_D) / 2)
#define ARC_PEAK_Y            148
#define ARC_CENTER_DEG        270
#define ARC_MAX_SWEEP         29
#define ARC_LAYERS            8

#define MOON_LIT_D            20
#define MOON_CUT_D            17
#define MOON_X                ((SCR_W - MOON_LIT_D) / 2)
#define MOON_Y_START          114
#define MOON_Y_END            95
#define MOON_CUT_DX           5
#define MOON_CUT_DY           (-3)

#define WORD_Y_START          195
#define WORD_Y_END            188

#define STAR_COUNT            7
#define STAR_FADE_MS          360
#define STAR_TWINKLE_MS       960

struct arc_layer_def {
	int8_t y_off;
	uint8_t width;
	uint8_t max_sweep;
	uint8_t max_opa;
	uint32_t color;
};

struct star_def {
	int16_t cx, cy;
	uint8_t size;
	uint8_t max_opa;
	uint16_t start_ms;
	uint16_t phase_ms;
	uint32_t color;
};

struct star_obj {
	lv_obj_t *parts[3];
	uint8_t n_parts;
};

struct splash {
	lv_obj_t *root;
	lv_obj_t *arcs[ARC_LAYERS];
	lv_obj_t *arc_mask;
	lv_obj_t *moon_clip;
	lv_obj_t *moon_lit;
	lv_obj_t *moon_cut;
	struct star_obj stars[STAR_COUNT];
	lv_obj_t *wordmark;
	lv_timer_t *timer;
	int64_t start_ms;
	bool shutdown;
};

/*
 * Glow bands sit behind/above the horizon arc; `arc_mask` trims anything below
 * the inner edge of the horizon so only a smooth upward atmospheric glow shows.
 */
static const struct arc_layer_def arc_defs[ARC_LAYERS] = {
	{ -7, 16, 25,  14, SPLASH_GLOW_OUT_HEX },
	{ -5, 12, 26,  22, SPLASH_GLOW_MID_HEX },
	{ -3,  8, 27,  36, SPLASH_GLOW_IN_HEX  },
	{ -1,  5, 28,  56, SPLASH_GLOW_IN_HEX  },
	{  0,  2, 29, 255, SPLASH_ARC_HEX      },
	{  0,  3, 24, 255, SPLASH_ARC_HEX      },
	{  0,  4, 17, 255, SPLASH_ARC_MID_HEX  },
	{  0,  5, 10, 255, SPLASH_ARC_CORE_HEX },
};

static const struct star_def star_defs[STAR_COUNT] = {
	{  78,  98, 3, 225, 500,   0, 0xE8F4FFU },
	{ 108, 122, 9, 255, 600, 120, 0xBFEAFFU },
	{ 136,  70, 7, 240, 720, 260, 0xDCEEFFU },
	{ 196,  56, 3, 225, 820, 410, 0xCCE8FFU },
	{ 232,  82, 9, 255, 560, 190, 0xBFEAFFU },
	{ 284,  98, 7, 235, 680, 340, 0xDCEEFFU },
	{ 264, 126, 3, 240, 860,  80, 0xA8E6FFU },
};

static struct splash *cur_splash;
static struct splash *cur_shutdown;

static uint32_t frac_255(int64_t t, int64_t start, int64_t end)
{
	if (t <= start)
		return 0;
	if (t >= end || end <= start)
		return 255;
	return (uint32_t)(((t - start) * 255) / (end - start));
}

static uint32_t ease_out_quad_255(uint32_t t)
{
	uint32_t inv = 255 - t;

	return 255 - (inv * inv + 127) / 255;
}

static uint32_t ease_out_cubic_255(uint32_t t)
{
	uint32_t inv = 255 - t;

	return 255 - (inv * inv * inv + 32512) / (255 * 255);
}

static uint32_t ease_in_out_quad_255(uint32_t t)
{
	if (t < 128)
		return (t * t * 2 + 127) / 255;
	uint32_t inv = 255 - t;
	return 255 - (inv * inv * 2 + 127) / 255;
}

static uint32_t scale_opa(uint32_t opa, uint32_t mul)
{
	return (opa * mul + 127) / 255;
}

static uint32_t star_twinkle_mod(int64_t t, const struct star_def *d)
{
	uint32_t cyc = (uint32_t)((t + d->phase_ms) % STAR_TWINKLE_MS);
	uint32_t half = STAR_TWINKLE_MS / 2;
	uint32_t tri = cyc < half ? (cyc * 255) / half : ((STAR_TWINKLE_MS - cyc) * 255) / half;

	return 200 + (55 * tri + 127) / 255;
}

static lv_obj_t *make_circle(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color)
{
	lv_obj_t *o = lv_obj_create(parent);

	lv_obj_remove_style_all(o);
	lv_obj_set_clickable(o, false);
	lv_obj_set_scrollable(o, false);
	lv_obj_set_pos(o, x, y);
	lv_obj_set_size(o, w, h);
	lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
	lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
	return o;
}

static lv_obj_t *make_arc_obj(lv_obj_t *parent, int y_off, int width, uint32_t color, bool rounded)
{
	lv_obj_t *a = lv_arc_create(parent);

	lv_obj_remove_style(a, NULL, LV_PART_KNOB);
	lv_obj_set_size(a, ARC_D, ARC_D);
	lv_obj_set_pos(a, ARC_X, ARC_PEAK_Y + y_off);
	lv_obj_set_clickable(a, false);
	lv_obj_set_style_arc_opa(a, LV_OPA_TRANSP, LV_PART_INDICATOR);
	lv_obj_set_style_arc_width(a, width, LV_PART_MAIN);
	lv_obj_set_style_arc_color(a, lv_color_hex(color), LV_PART_MAIN);
	lv_obj_set_style_arc_rounded(a, rounded, LV_PART_MAIN);
	lv_obj_set_hidden(a, true);
	return a;
}

static void create_star(lv_obj_t *parent, struct star_obj *st, const struct star_def *d)
{
	int r = d->size / 2;

	if (d->size <= 3) {
		st->parts[0] = make_circle(parent, d->cx - r, d->cy - r, d->size, d->size, d->color);
		st->n_parts = 1;
	} else {
		st->parts[0] = make_circle(parent, d->cx - r, d->cy, d->size, 1, d->color);
		st->parts[1] = make_circle(parent, d->cx, d->cy - r, 1, d->size, d->color);
		st->parts[2] = make_circle(parent, d->cx - 1, d->cy - 1, 3, 3, d->color);
		st->n_parts = 3;
	}
	for (uint8_t i = 0; i < st->n_parts; i++)
		lv_obj_set_hidden(st->parts[i], true);
}

static void set_star_opa(struct star_obj *st, uint32_t opa)
{
	bool hide = opa == 0;

	for (uint8_t i = 0; i < st->n_parts; i++) {
		lv_obj_set_hidden(st->parts[i], hide);
		if (!hide)
			lv_obj_set_style_bg_opa(st->parts[i], (lv_opa_t)opa, 0);
	}
}

static void apply_horizon(struct splash *s, int sweep, uint32_t opa_mul, bool show_mask)
{
	for (int i = 0; i < ARC_LAYERS; i++) {
		int layer_sweep = sweep < arc_defs[i].max_sweep ? sweep : arc_defs[i].max_sweep;
		uint32_t opa = scale_opa(arc_defs[i].max_opa, opa_mul);

		if (layer_sweep < 1 || opa == 0) {
			lv_obj_set_hidden(s->arcs[i], true);
		} else {
			lv_obj_set_hidden(s->arcs[i], false);
			lv_arc_set_bg_angles(s->arcs[i], ARC_CENTER_DEG - layer_sweep, ARC_CENTER_DEG + layer_sweep);
			lv_obj_set_style_arc_opa(s->arcs[i], (lv_opa_t)opa, LV_PART_MAIN);
		}
	}
	if (sweep < 1 || !show_mask) {
		lv_obj_set_hidden(s->arc_mask, true);
	} else {
		lv_obj_set_hidden(s->arc_mask, false);
		lv_arc_set_bg_angles(s->arc_mask, ARC_CENTER_DEG - sweep - 1, ARC_CENTER_DEG + sweep + 1);
	}
}

static void splash_apply(struct splash *s, int64_t t)
{
	uint32_t bg_in = ease_out_quad_255(frac_255(t, 0, SPLASH_BG_ENTER_MS));
	lv_color_t bg = lv_color_hex((scale_opa((SPLASH_BG_HEX >> 16) & 0xFF, bg_in) << 16) |
				     (scale_opa((SPLASH_BG_HEX >> 8) & 0xFF, bg_in) << 8) |
				     scale_opa(SPLASH_BG_HEX & 0xFF, bg_in));
	uint32_t fg_mul = 255 - ease_out_quad_255(frac_255(t, SPLASH_EXIT_FG_START, SPLASH_EXIT_FG_END));
	uint32_t bg_opa = 255 - ease_out_quad_255(frac_255(t, SPLASH_EXIT_BG_START, SPLASH_EXIT_BG_END));

	lv_obj_set_style_bg_color(s->root, bg, 0);
	lv_obj_set_style_bg_opa(s->root, (lv_opa_t)bg_opa, 0);
	lv_obj_set_style_arc_color(s->arc_mask, bg, LV_PART_MAIN);
	lv_obj_set_style_bg_color(s->moon_cut, bg, 0);

	/* Horizon arc + upward soft glow band (0..700 ms). */
	uint32_t arc_p = ease_out_quad_255(frac_255(t, 0, SPLASH_ARC_MS));
	uint32_t arc_fade = ease_out_quad_255(frac_255(t, 0, 140));
	int sweep = (int)((ARC_MAX_SWEEP * arc_p + 127) / 255);
	if (t > 20 && sweep < 1)
		sweep = 1;
	apply_horizon(s, sweep, scale_opa(arc_fade, fg_mul), fg_mul > 0);

	/* Rising crescent moon (300..1000 ms). */
	if (t < SPLASH_MOON_START_MS || fg_mul == 0) {
		lv_obj_set_hidden(s->moon_lit, true);
		lv_obj_set_hidden(s->moon_cut, true);
	} else {
		uint32_t rise = ease_out_cubic_255(frac_255(t, SPLASH_MOON_START_MS, SPLASH_MOON_END_MS));
		uint32_t fade = ease_out_quad_255(frac_255(t, SPLASH_MOON_START_MS, SPLASH_MOON_START_MS + SPLASH_MOON_FADE_MS));
		int y = MOON_Y_START - (int)(((MOON_Y_START - MOON_Y_END) * rise + 127) / 255);
		uint32_t opa = scale_opa(fade, fg_mul);

		lv_obj_set_hidden(s->moon_lit, false);
		lv_obj_set_hidden(s->moon_cut, false);
		lv_obj_set_y(s->moon_lit, y);
		lv_obj_set_y(s->moon_cut, y + MOON_CUT_DY);
		lv_obj_set_style_bg_opa(s->moon_lit, (lv_opa_t)opa, 0);
	}

	/* Staggered twinkling stars (500..1300 ms + gentle hold shimmer). */
	for (int i = 0; i < STAR_COUNT; i++) {
		const struct star_def *d = &star_defs[i];
		uint32_t fade = ease_out_quad_255(frac_255(t, d->start_ms, d->start_ms + STAR_FADE_MS));
		uint32_t mod = (fade > 0 && fg_mul > 0) ? star_twinkle_mod(t, d) : 255;

		set_star_opa(&s->stars[i], scale_opa(scale_opa(d->max_opa, fade), scale_opa(mod, fg_mul)));
	}

	/* Wordmark "Sorane" (650..1300 ms). */
	if (t < SPLASH_WORD_START_MS || fg_mul == 0) {
		lv_obj_set_hidden(s->wordmark, true);
	} else {
		uint32_t wp = ease_out_cubic_255(frac_255(t, SPLASH_WORD_START_MS, SPLASH_WORD_END_MS));
		int y = WORD_Y_START - (int)(((WORD_Y_START - WORD_Y_END) * wp + 127) / 255);
		uint32_t opa = scale_opa(wp, fg_mul);

		lv_obj_set_hidden(s->wordmark, false);
		lv_obj_set_y(s->wordmark, y);
		lv_obj_set_style_text_opa(s->wordmark, (lv_opa_t)opa, 0);
	}
}

static void shutdown_apply(struct splash *s, int64_t t)
{
	/* Horizon arc + upward glow shrink inward toward center (500..1250 ms). */
	uint32_t arc_shrunk = ease_in_out_quad_255(frac_255(t, SHUTDOWN_ARC_START_MS, SHUTDOWN_ARC_END_MS));
	uint32_t arc_fade = 255 - ease_out_quad_255(frac_255(t, SHUTDOWN_ARC_FADE_START, SHUTDOWN_ARC_END_MS));
	int sweep = (int)((ARC_MAX_SWEEP * (255 - arc_shrunk) + 127) / 255);
	if (t < SHUTDOWN_ARC_END_MS - 30 && sweep < 1)
		sweep = 1;
	apply_horizon(s, sweep, arc_fade, arc_fade > 0);

	/* Crescent moon settles gently down behind the horizon arc (250..900 ms). */
	if (t >= SHUTDOWN_MOON_END_MS) {
		lv_obj_set_hidden(s->moon_lit, true);
		lv_obj_set_hidden(s->moon_cut, true);
	} else {
		uint32_t fall = ease_in_out_quad_255(frac_255(t, SHUTDOWN_MOON_START_MS, SHUTDOWN_MOON_END_MS));
		int y = MOON_Y_END + (int)(((SHUTDOWN_MOON_Y_END - MOON_Y_END) * fall + 127) / 255);

		lv_obj_set_hidden(s->moon_lit, false);
		lv_obj_set_hidden(s->moon_cut, false);
		lv_obj_set_y(s->moon_lit, y);
		lv_obj_set_y(s->moon_cut, y + MOON_CUT_DY);
		lv_obj_set_style_bg_opa(s->moon_lit, LV_OPA_COVER, 0);
	}

	/* 7 asymmetric stars fade out softly (150..650 ms). */
	for (int i = 0; i < STAR_COUNT; i++) {
		const struct star_def *d = &star_defs[i];
		int64_t s_start = SHUTDOWN_STAR_START_MS + i * SHUTDOWN_STAR_STAGGER_MS;
		uint32_t fade = 255 - ease_in_out_quad_255(frac_255(t, s_start, s_start + SHUTDOWN_STAR_FADE_MS));
		uint32_t mod = fade > 0 ? star_twinkle_mod(t, d) : 255;

		set_star_opa(&s->stars[i], scale_opa(scale_opa(d->max_opa, fade), mod));
	}

	/* Clean white status label fades out softly (150..650 ms). */
	uint32_t lp = ease_in_out_quad_255(frac_255(t, SHUTDOWN_LABEL_START_MS, SHUTDOWN_LABEL_END_MS));
	uint32_t l_opa = 255 - lp;
	if (l_opa == 0) {
		lv_obj_set_hidden(s->wordmark, true);
	} else {
		int y = SHUTDOWN_LABEL_Y_START + (int)(((SHUTDOWN_LABEL_Y_END - SHUTDOWN_LABEL_Y_START) * lp + 127) / 255);

		lv_obj_set_hidden(s->wordmark, false);
		lv_obj_set_y(s->wordmark, y);
		lv_obj_set_style_text_opa(s->wordmark, (lv_opa_t)l_opa, 0);
	}
}

static void splash_tick(lv_timer_t *t)
{
	struct splash *s = lv_timer_get_user_data(t);
	int64_t elapsed;

	if (!s || (s != cur_splash && s != cur_shutdown))
		return;
	elapsed = mono_ms() - s->start_ms;
	if (s->shutdown) {
		if (elapsed >= SHUTDOWN_TOTAL_MS) {
			shutdown_apply(s, SHUTDOWN_TOTAL_MS);
			lv_timer_delete(s->timer);
			s->timer = NULL;
			return;
		}
		shutdown_apply(s, elapsed);
		return;
	}
	if (elapsed >= SPLASH_TOTAL_MS) {
		lv_obj_delete(s->root);
		return;
	}
	splash_apply(s, elapsed);
}

static void on_release(lv_event_t *e)
{
	struct splash *s = lv_event_get_user_data(e);

	if (s && !s->shutdown && s == cur_splash)
		lv_obj_delete(s->root);
}

static void on_delete(lv_event_t *e)
{
	struct splash *s = lv_event_get_user_data(e);

	if (!s)
		return;
	if (s->timer) {
		lv_timer_delete(s->timer);
		s->timer = NULL;
	}
	if (cur_splash == s)
		cur_splash = NULL;
	if (cur_shutdown == s)
		cur_shutdown = NULL;
	free(s);
}

static struct splash *splash_create(bool shutdown, bool reboot)
{
	struct splash *s;
	const lv_font_t *font;

	s = calloc(1, sizeof(*s));
	if (!s)
		return NULL;
	s->shutdown = shutdown;
	s->start_ms = mono_ms();
	s->root = lv_obj_create(lv_layer_top());
	lv_obj_remove_style_all(s->root);
	lv_obj_set_size(s->root, SCR_W, SCR_H);
	lv_obj_set_pos(s->root, 0, 0);
	lv_obj_set_scrollable(s->root, false);
	lv_obj_set_clickable(s->root, true);
	lv_obj_set_style_bg_color(s->root, lv_color_hex(SPLASH_BG_HEX), 0);
	lv_obj_set_style_bg_opa(s->root, LV_OPA_COVER, 0);
	if (!shutdown)
		lv_obj_add_event_cb(s->root, on_release, LV_EVENT_RELEASED, s);
	lv_obj_add_event_cb(s->root, on_delete, LV_EVENT_DELETE, s);

	for (int i = 0; i < 4; i++)
		s->arcs[i] = make_arc_obj(s->root, arc_defs[i].y_off, arc_defs[i].width, arc_defs[i].color, true);
	/* Trim downward glow bleed below the horizon arc before drawing the crisp arc. */
	s->arc_mask = make_arc_obj(s->root, 11, 18, SPLASH_BG_HEX, false);
	lv_obj_set_style_arc_opa(s->arc_mask, LV_OPA_COVER, LV_PART_MAIN);

	/* Clip the moon cleanly behind the horizon arc as it descends during shutdown. */
	s->moon_clip = lv_obj_create(s->root);
	lv_obj_remove_style_all(s->moon_clip);
	lv_obj_set_clickable(s->moon_clip, false);
	lv_obj_set_scrollable(s->moon_clip, false);
	lv_obj_set_pos(s->moon_clip, 0, 0);
	lv_obj_set_size(s->moon_clip, SCR_W, ARC_PEAK_Y + 2);
	s->moon_lit = make_circle(s->moon_clip, MOON_X, MOON_Y_START, MOON_LIT_D, MOON_LIT_D, SPLASH_MOON_HEX);
	s->moon_cut = make_circle(s->moon_clip, MOON_X + MOON_CUT_DX, MOON_Y_START + MOON_CUT_DY,
				  MOON_CUT_D, MOON_CUT_D, SPLASH_BG_HEX);
	lv_obj_set_style_bg_opa(s->moon_cut, LV_OPA_COVER, 0);

	for (int i = 4; i < ARC_LAYERS; i++)
		s->arcs[i] = make_arc_obj(s->root, arc_defs[i].y_off, arc_defs[i].width, arc_defs[i].color, true);

	for (int i = 0; i < STAR_COUNT; i++)
		create_star(s->root, &s->stars[i], &star_defs[i]);

	if (shutdown) {
		font = app.font.l ? app.font.l : &lv_font_montserrat_20;
		s->wordmark = ui_label(s->root, font, tr(reboot ? "Restarting…" : "Powering off…"));
		lv_obj_set_style_text_align(s->wordmark, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_align(s->wordmark, LV_ALIGN_TOP_MID, 0, SHUTDOWN_LABEL_Y_START);
	} else {
		font = app.font.big ? app.font.big : &lv_font_montserrat_40;
		s->wordmark = ui_label(s->root, font, "Sorane");
		lv_obj_set_style_text_letter_space(s->wordmark, 2, 0);
		lv_obj_align(s->wordmark, LV_ALIGN_TOP_MID, 0, WORD_Y_START);
	}
	lv_obj_set_clickable(s->wordmark, false);
	lv_obj_set_style_text_color(s->wordmark, lv_color_white(), 0);
	return s;
}

void opensky_splash_start(void)
{
	struct splash *s;

	if (cur_shutdown) {
		lv_obj_move_foreground(cur_shutdown->root);
		return;
	}
	if (cur_splash) {
		lv_obj_move_foreground(cur_splash->root);
		return;
	}
	s = splash_create(false, false);
	if (!s)
		return;
	cur_splash = s;
	splash_apply(s, 0);
	s->timer = lv_timer_create(splash_tick, SPLASH_TICK_MS, s);
}

void opensky_shutdown_start(bool reboot)
{
	struct splash *s;

	opensky_splash_skip();
	if (cur_shutdown) {
		lv_obj_move_foreground(cur_shutdown->root);
		lv_refr_now(NULL);
		return;
	}
	s = splash_create(true, reboot);
	if (!s)
		return;
	cur_shutdown = s;
	shutdown_apply(s, 0);
	lv_refr_now(NULL);
	s->timer = lv_timer_create(splash_tick, SPLASH_TICK_MS, s);
}

void opensky_splash_boot(bool reopen)
{
	const char *env;
	const char *marker;
	int fd;

	if (reopen || app.safe_mode || !ui_theme_is_opensky())
		return;
	env = getenv("DISCUI_SPLASH");
	if (env && !strcmp(env, "0"))
		return;
	if (!env && app.host)
		return;
	marker = disc_run_path("opensky.splash");
	if (access(marker, F_OK) == 0)
		return;
	fd = open(marker, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
	if (fd >= 0)
		close(fd);
	opensky_splash_start();
}

bool opensky_splash_active(void)
{
	return cur_splash != NULL;
}

void opensky_splash_skip(void)
{
	if (cur_splash)
		lv_obj_delete(cur_splash->root);
}
