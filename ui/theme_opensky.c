/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 diskOS contributors */
/* Open Sky is an additive Sorane kit: its drawing stays local, while ui.c owns every action and gesture. */
#include "theme.h"
#include "theme_kit.h"

void ui_np_backdrop_enabled(int on); /* ui.c */
void ui_glyph_center_ink(lv_obj_t *label); /* ui.c */

static lv_obj_t *opensky_beam_button;

static uint32_t opensky_glyph_codepoint(const lv_obj_t *label){
    const unsigned char *t = (const unsigned char *)lv_label_get_text(label);
    if(!t || (t[0] & 0xF0) != 0xE0 || (t[1] & 0xC0) != 0x80 || (t[2] & 0xC0) != 0x80) return 0;
    return ((uint32_t)(t[0] & 0x0F) << 12) | ((uint32_t)(t[1] & 0x3F) << 6) | (t[2] & 0x3F);
}

/* kit_pass calls this after its final layout/style traversal. Center the actual glyph ink,
 * not its advance box, within the unchanged 44 px Beam circle. */
static void opensky_center_beam_ink(void){
    if(!opensky_beam_button || !lv_obj_is_valid(opensky_beam_button) || !lv_obj_get_child_count(opensky_beam_button)) return;
    lv_obj_t *glyph = lv_obj_get_child(opensky_beam_button, 0);
    if(!glyph || !lv_obj_check_type(glyph, &lv_label_class)) return;

    lv_obj_set_size(glyph, 44, 44);
    lv_obj_center(glyph);
    lv_obj_set_style_border_width(glyph, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_left(glyph, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_right(glyph, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(glyph, 0, LV_PART_MAIN);
    lv_obj_set_style_text_align(glyph, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);

    const lv_font_t *font = lv_obj_get_style_text_font(glyph, LV_PART_MAIN);
    uint32_t codepoint = opensky_glyph_codepoint(glyph);
    lv_font_glyph_dsc_t dsc;
    if(!font || !codepoint || !lv_font_get_glyph_dsc(font, &dsc, codepoint, 0)) return;

    int line_height = lv_font_get_line_height(font);
    int top_pad = (44 - line_height) / 2;
    if(top_pad < 0) top_pad = 0;
    lv_obj_set_style_pad_top(glyph, top_pad, LV_PART_MAIN);

    int border = lv_obj_get_style_border_width(glyph, LV_PART_MAIN);
    int content_w = lv_obj_get_content_width(glyph);
    int text_left = border + lv_obj_get_style_pad_left(glyph, LV_PART_MAIN) + (content_w - dsc.adv_w) / 2;
    int ink_center_x = text_left + dsc.ofs_x + dsc.box_w / 2;
    lv_obj_set_style_translate_x(glyph, 22 - ink_center_x, LV_PART_MAIN);
    ui_glyph_center_ink(glyph);
}

static void opensky_nowplaying(const np_parts_t *p){
    if(!p || !p->root) return;

    /* A two-stop native LVGL gradient keeps the sky identity fixed and inexpensive on the Disc. */
    ui_np_backdrop_enabled(0);
    lv_obj_set_style_bg_color(p->root, TC(DECOR_1), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(p->root, TC(CANVAS), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(p->root, LV_GRAD_DIR_VER, LV_PART_MAIN);
    lv_obj_set_style_bg_main_stop(p->root, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_grad_stop(p->root, 255, LV_PART_MAIN);
    lv_obj_set_style_bg_grad_opa(p->root, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(p->root, LV_OPA_COVER, LV_PART_MAIN);

    /* The existing full-screen arc remains the seek surface; only its paint changes. */
    if(p->ring){
        lv_obj_set_style_arc_width(p->ring, 3, LV_PART_MAIN);
        lv_obj_set_style_arc_color(p->ring, TC(CONTROL_TRACK), LV_PART_MAIN);
        lv_obj_set_style_arc_opa(p->ring, LV_OPA_50, LV_PART_MAIN);
        lv_obj_set_style_arc_width(p->ring, 2, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(p->ring, TC(ACCENT_PRIMARY), LV_PART_INDICATOR);
        lv_obj_set_style_arc_opa(p->ring, LV_OPA_COVER, LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(p->ring, TC(CONTROL_KNOB), LV_PART_KNOB);
        lv_obj_set_style_bg_opa(p->ring, LV_OPA_COVER, LV_PART_KNOB);
        lv_obj_set_style_border_width(p->ring, 0, LV_PART_KNOB);
    }

    /* Artwork stays the visual focus, with no frame or cover-derived background. */
    if(p->cover){
        lv_obj_set_style_radius(p->cover, 16, LV_PART_MAIN);
        lv_obj_set_style_border_width(p->cover, 0, LV_PART_MAIN);
        lv_obj_set_style_clip_corner(p->cover, true, LV_PART_MAIN);
    }
    if(p->cover_note) lv_obj_set_style_text_color(p->cover_note, TC(ACCENT_PRIMARY), LV_PART_MAIN);

    /* Existing 44 px targets stay generous; the side actions use a low-cost glass tint. */
    lv_obj_t *glass[] = { p->fav, p->sleep, p->mode, p->beam };
    lv_obj_t *glyphs[] = { p->fav_icon, p->sleep_icon, p->mode_icon };
    for(unsigned i = 0; i < sizeof glass / sizeof glass[0]; i++){
        if(!glass[i]) continue;
        lv_obj_set_style_bg_color(glass[i], TC(SURFACE_RAISED), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(glass[i], LV_OPA_10, LV_PART_MAIN);
        lv_obj_set_style_border_width(glass[i], 0, LV_PART_MAIN);
        lv_obj_set_style_radius(glass[i], LV_RADIUS_CIRCLE, LV_PART_MAIN);
    }
    for(unsigned i = 0; i < sizeof glyphs / sizeof glyphs[0]; i++)
        if(glyphs[i]) lv_obj_set_style_text_color(glyphs[i], TC(TEXT_PRIMARY), LV_PART_MAIN);
    if(p->beam && lv_obj_get_child_count(p->beam))
        lv_obj_set_style_text_color(lv_obj_get_child(p->beam, 0), TC(TEXT_PRIMARY), LV_PART_MAIN);
    if(p->mode_one) lv_obj_set_style_text_color(p->mode_one, TC(TEXT_PRIMARY), LV_PART_MAIN);

    if(p->title){
        lv_obj_set_style_text_font(p->title, TF(USER_20), LV_PART_MAIN);
        lv_obj_set_style_text_color(p->title, TC(TEXT_PRIMARY), LV_PART_MAIN);
        lv_obj_set_width(p->title, 260);
    }
    if(p->artist){
        lv_obj_set_style_text_font(p->artist, TF(USER_14), LV_PART_MAIN);
        lv_obj_set_style_text_color(p->artist, TC(TEXT_SECONDARY), LV_PART_MAIN);
        lv_obj_set_width(p->artist, 238);
    }
    if(p->album){
        lv_obj_set_style_text_font(p->album, TF(USER_14), LV_PART_MAIN);
        lv_obj_set_style_text_color(p->album, TC(TEXT_MUTED), LV_PART_MAIN);
        lv_obj_set_width(p->album, 218);
    }
    /* Compact the three-line metadata block to open a deliberate gap above transport. */
    if(p->title)  lv_obj_set_y(p->title, 192);
    if(p->artist) lv_obj_set_y(p->artist, 216);
    if(p->album)  lv_obj_set_y(p->album, 234);

    /* Keep the upstream transport objects and callbacks; center all three controls on one row. */
    if(p->prev){
        lv_obj_set_size(p->prev, 44, 44);
        lv_obj_align(p->prev, LV_ALIGN_TOP_MID, -70, 268);
        lv_obj_set_style_text_align(p->prev, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_pad_top(p->prev, 5, LV_PART_MAIN);
        lv_obj_set_ext_click_area(p->prev, 4);
        lv_obj_set_style_text_color(p->prev, TC(TEXT_PRIMARY), LV_PART_MAIN);
    }
    if(p->next){
        lv_obj_set_size(p->next, 44, 44);
        lv_obj_align(p->next, LV_ALIGN_TOP_MID, 70, 268);
        lv_obj_set_style_text_align(p->next, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_pad_top(p->next, 5, LV_PART_MAIN);
        lv_obj_set_ext_click_area(p->next, 4);
        lv_obj_set_style_text_color(p->next, TC(TEXT_PRIMARY), LV_PART_MAIN);
    }
    if(p->pp){
        lv_obj_set_size(p->pp, 52, 52);
        lv_obj_align(p->pp, LV_ALIGN_TOP_MID, 0, 264);
        lv_obj_set_style_radius(p->pp, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        lv_obj_set_style_bg_color(p->pp, TC(ACCENT_PRIMARY), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(p->pp, LV_OPA_30, LV_PART_MAIN);
        lv_obj_set_style_border_width(p->pp, 0, LV_PART_MAIN);
        lv_obj_set_ext_click_area(p->pp, 0);
        lv_obj_set_style_text_color(p->pp, TC(TEXT_PRIMARY), LV_PART_MAIN);
        lv_obj_set_style_text_align(p->pp, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_pad_top(p->pp, 10, LV_PART_MAIN);
    }
    /* The book sleep button shares Favorite's slot; both stay 44 px and 8 px above Beam. */
    if(p->fav){
        lv_obj_set_size(p->fav, 44, 44);
        lv_obj_align(p->fav, LV_ALIGN_TOP_MID, 116, 126);
    }
    if(p->sleep){
        lv_obj_set_size(p->sleep, 44, 44);
        lv_obj_align(p->sleep, LV_ALIGN_TOP_MID, 116, 126);
    }
    if(p->beam){
        lv_obj_set_size(p->beam, 44, 44);
        lv_obj_align(p->beam, LV_ALIGN_TOP_MID, 116, 178);
        opensky_beam_button = p->beam;
    }
    if(p->elapsed) lv_obj_set_style_text_color(p->elapsed, TC(TEXT_SECONDARY), LV_PART_MAIN);
    if(p->remain) lv_obj_set_style_text_color(p->remain, TC(TEXT_SECONDARY), LV_PART_MAIN);
    if(p->sep) lv_obj_set_style_text_color(p->sep, TC(TEXT_MUTED), LV_PART_MAIN);
    if(p->sep) lv_obj_add_flag(p->sep, LV_OBJ_FLAG_HIDDEN);
    if(p->dots[0]) lv_obj_set_style_bg_color(p->dots[0], TC(ACCENT_PRIMARY), LV_PART_MAIN);
    if(p->dots[1]) lv_obj_set_style_bg_color(p->dots[1], TC(BORDER_STRONG), LV_PART_MAIN);
    if(p->elapsed) lv_obj_set_y(p->elapsed, 321);
    if(p->sep) lv_obj_set_y(p->sep, 321);
    if(p->remain) lv_obj_set_y(p->remain, 321);
    for(unsigned i = 0; i < 2; i++)
        if(p->dots[i]) lv_obj_align(p->dots[i], LV_ALIGN_BOTTOM_MID, i ? 8 : -8, -7);
}

const theme_kit_t theme_kit_opensky = {
    .id = "Open Sky",
    .nowplaying = opensky_nowplaying,
    .pass_end = opensky_center_beam_ink,
};
