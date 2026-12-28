/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Standalone unit tests for Sorane Next theme tokens, presets, WCAG contrast,
 * and round-screen safe-area geometry helper.
 * Pure ISO C11, zero LVGL dependencies.
 */
#include <sorane/theme.h>

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void test_presets_and_accents(void)
{
	const struct sor_theme_tokens *dfw;
	const struct sor_theme_tokens *osl;
	const struct sor_theme_tokens *osd;
	struct sor_theme_tokens copy;

	assert(sor_theme_preset_count() == 17);
	assert(sor_theme_preset_at(17) == NULL);
	assert(sor_theme_preset_find(NULL) == NULL);
	assert(sor_theme_preset_find("") == NULL);
	assert(sor_theme_preset_find("nonexistent") == NULL);

	dfw = sor_theme_preset_find("discfw-dark");
	osl = sor_theme_preset_find("opensky-light");
	osd = sor_theme_preset_find("opensky-dark");
	assert(dfw && dfw->is_dark && dfw->bg == 0x000000 && dfw->bg_grad_top == 0x000000);
	assert(osl && !osl->is_dark && osl->bg_grad_top != osl->bg);
	assert(osd && osd->is_dark && osd->bg_grad_top != osd->bg);
	assert(sor_theme_preset_find("something-dark") && sor_theme_preset_find("something-dark")->is_dark);
	assert(sor_theme_preset_find("something-light") && !sor_theme_preset_find("something-light")->is_dark);
	assert(sor_theme_preset_find("hifi-dark") && sor_theme_preset_find("hifi-light"));
	assert(sor_theme_preset_find("terminal-dark") && sor_theme_preset_find("terminal-light"));
	assert(sor_theme_preset_find("bauhaus-dark") && sor_theme_preset_find("bauhaus-light"));
	assert(sor_theme_preset_find("blueprint-dark") && sor_theme_preset_find("blueprint-light"));
	assert(sor_theme_preset_find("stone-dark") && sor_theme_preset_find("stone-light"));
	assert(sor_theme_preset_find("zine-dark") && sor_theme_preset_find("zine-light"));

	/* Only Open Sky presets carry a vertical gradient. */
	for (size_t i = 0; i < sor_theme_preset_count(); i++) {
		const struct sor_theme_tokens *t = sor_theme_preset_at(i);
		bool is_sky = strcmp(t->id, "opensky-light") == 0 ||
			      strcmp(t->id, "opensky-dark") == 0;
		assert((t->bg_grad_top != t->bg) == is_sky);
	}

	assert(dfw->screen_w == 360 && dfw->screen_h == 360);
	assert(dfw->screen_cx == 180 && dfw->screen_cy == 180);
	assert(dfw->screen_radius == 180);
	assert(dfw->min_touch_px == 44);

	/* Verify all 9 discui accents. */
	assert(sor_theme_accent_count() == 9);
	assert(sor_theme_accent_at(9) == NULL);
	assert(sor_theme_accent_find("teal")->rgb24 == 0x009688);
	assert(sor_theme_accent_find("cyan")->rgb24 == 0x00BCD4);
	assert(sor_theme_accent_find("blue")->rgb24 == 0x2196F3);
	assert(sor_theme_accent_find("purple")->rgb24 == 0x9C27B0);
	assert(sor_theme_accent_find("pink")->rgb24 == 0xE91E63);
	assert(sor_theme_accent_find("red")->rgb24 == 0xFF2A2A);
	assert(sor_theme_accent_find("orange")->rgb24 == 0xFF8000);
	assert(sor_theme_accent_find("amber")->rgb24 == 0xFFC400);
	assert(sor_theme_accent_find("green")->rgb24 == 0x4CAF50);
	assert(sor_theme_accent_find("magenta") == NULL);

	/* Accent override updates accent and derives a soft tint. */
	copy = *dfw;
	assert(!sor_theme_apply_accent(NULL, 0x2196F3));
	assert(!sor_theme_apply_accent(&copy, 0x1000000U));
	assert(!sor_theme_apply_accent_index(&copy, -1));
	assert(!sor_theme_apply_accent_index(&copy, 9));
	assert(sor_theme_apply_accent_index(&copy, 2)); /* Blue */
	assert(copy.accent == 0x2196F3);
	assert(copy.accent_soft != dfw->accent_soft);
	assert(copy.accent_soft != copy.accent);
	assert(copy.accent_soft != copy.surface);
	assert(sor_color_contrast(copy.on_accent, copy.accent) >= 4.5);

	assert(sor_theme_apply_accent_index(&copy, 7)); /* Amber needs dark text */
	assert(copy.on_accent == 0x000000U);
	assert(sor_color_contrast(copy.on_accent, copy.accent) >= 4.5);

	assert(sor_theme_apply_accent_index(&copy, 3)); /* Purple needs white text */
	assert(copy.on_accent == 0xFFFFFFU);
	assert(sor_color_contrast(copy.on_accent, copy.accent) >= 4.5);
}

static void test_wcag_contrast(void)
{
	/* Classic anchors: black=0.0, white=1.0, contrast=21.0. */
	assert(fabs(sor_color_luminance(0x000000) - 0.0) < 1e-6);
	assert(fabs(sor_color_luminance(0xFFFFFF) - 1.0) < 1e-6);
	assert(fabs(sor_color_contrast(0xFFFFFF, 0x000000) - 21.0) < 1e-4);
	assert(fabs(sor_color_contrast(0x000000, 0xFFFFFF) - 21.0) < 1e-4);
	assert(fabs(sor_color_contrast(0x777777, 0x777777) - 1.0) < 1e-6);

	/* Every built-in preset must meet WCAG AA (4.5:1) for primary and muted text
	 * on bg and surface, and keep on_accent legible over accent. */
	for (size_t i = 0; i < sor_theme_preset_count(); i++) {
		const struct sor_theme_tokens *t = sor_theme_preset_at(i);
		double cp_bg = sor_color_contrast(t->text_primary, t->bg);
		double cp_sf = sor_color_contrast(t->text_primary, t->surface);
		double cm_bg = sor_color_contrast(t->text_muted, t->bg);
		double cm_sf = sor_color_contrast(t->text_muted, t->surface);
		double co_ac = sor_color_contrast(t->on_accent, t->accent);

		assert(cp_bg >= 4.5);
		assert(cp_sf >= 4.5);
		assert(cm_bg >= 4.5);
		assert(cm_sf >= 4.5);
		assert(co_ac >= 4.0);
		assert(t->text_faint != t->bg);
		assert(t->text_faint != t->surface);
	}
}

static void test_round_screen_safe_area(void)
{
	double pr74_dist;

	/* Invalid parameters. */
	assert(!sor_rect_in_round_screen(100, 100, 0, 50, 180, 0));
	assert(!sor_rect_in_round_screen(100, 100, 50, -5, 180, 0));
	assert(!sor_rect_in_round_screen(100, 100, 50, 50, 0, 0));
	assert(!sor_rect_in_round_screen(100, 100, 50, 50, 180, -1));
	assert(!sor_rect_in_round_screen(100, 100, 50, 50, 180, 180));
	assert(sor_rect_max_corner_dist(100, 100, 0, 10, 180, 180) < 0.0);

	/* PR #74 regression: 70x34 button at (263, 47) clips top-right corner
	 * (333, 47), which is ~202.7 px from center (180, 180) > 180 px radius. */
	pr74_dist = sor_rect_max_corner_dist(263, 47, 70, 34, 180, 180);
	assert(pr74_dist > 202.0 && pr74_dist < 204.0);
	assert(!sor_rect_in_round_screen(263, 47, 70, 34, 180, 0));
	assert(!sor_rect_in_round_screen(263, 47, 70, 34, 180, 10));

	/* Open Sky Home mini-player card: (70, 234, 220, 76).
	 * Bottom-right corner (290, 310): dx=110, dy=130 -> dist=170.29 px.
	 * Fits inside r=180 (margin 0), clipped at margin 10 (eff_r=170). */
	assert(sor_rect_in_round_screen(70, 234, 220, 76, 180, 0));
	assert(sor_rect_in_round_screen(70, 234, 220, 76, 180, 9));
	assert(!sor_rect_in_round_screen(70, 234, 220, 76, 180, 10));

	/* Centered 230x230 square: half-diag = 115 * sqrt(2) = 162.6 px <= 170 px. */
	assert(sor_rect_in_round_screen(65, 65, 230, 230, 180, 10));

	/* discui Home grid (270x260 centered at 180,190 -> (45, 60, 270, 260)):
	 * Bottom-right corner (315, 320): dx=135, dy=140 -> ~194.5 px > 180 (outer
	 * box extends outside even though rounded buttons inside fit). */
	assert(!sor_rect_in_round_screen(45, 60, 270, 260, 180, 0));
	/* Center-aligned Open Sky Home nav target (108, 143, 144, 88) fits comfortably. */
	assert(sor_rect_in_round_screen(108, 143, 144, 88, 180, 10));
}

int main(void)
{
	test_presets_and_accents();
	test_wcag_contrast();
	test_round_screen_safe_area();
	puts("test_theme: ok");
	return 0;
}
