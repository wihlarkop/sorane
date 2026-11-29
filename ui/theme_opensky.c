/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 diskOS contributors */
/* Open Sky is an additive Sorane kit: its drawing stays local, while ui.c owns every action and gesture. */
#include "theme.h"
#include "theme_kit.h"
#include "screens.h"
#include "i18n.h"

void ui_np_backdrop_enabled(int on); /* ui.c */
void ui_glyph_center_ink(lv_obj_t *label); /* ui.c */

static lv_obj_t *opensky_beam_button;

static void opensky_home(const home_parts_t *p){
    if(!p || !p->root) return;
    home_set_backdrop_enabled(0);

    /* The same static two-stop sky used by Open Sky Now Playing. */
    lv_obj_set_style_bg_color(p->root, TC(DECOR_1), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(p->root, TC(CANVAS), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(p->root, LV_GRAD_DIR_VER, LV_PART_MAIN);
    lv_obj_set_style_bg_main_stop(p->root, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_grad_stop(p->root, 255, LV_PART_MAIN);
    lv_obj_set_style_bg_grad_opa(p->root, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(p->root, LV_OPA_COVER, LV_PART_MAIN);

    /* Open Sky keeps the existing Quick Settings top-edge gesture and removes only the weather glance. */
    lv_obj_add_flag(p->weather, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(p->search, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(p->library, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(p->hint, LV_OBJ_FLAG_HIDDEN);

    lv_obj_set_pos(p->status, 0, 21);
    lv_obj_set_width(p->status, 360);
    lv_obj_set_style_text_font(p->status, TF(UI_14), 0);
    lv_obj_set_style_text_color(p->status, TC(TEXT_PRIMARY), 0);
    lv_obj_set_pos(p->clock, 0, 53);
    lv_obj_set_width(p->clock, 360);
    lv_obj_set_style_text_color(p->clock, TC(TEXT_PRIMARY), 0);
    lv_obj_set_pos(p->date, 0, 111);
    lv_obj_set_width(p->date, 360);
    lv_obj_set_style_text_font(p->date, TF(DATE), 0);
    lv_obj_set_style_text_color(p->date, TC(TEXT_SECONDARY), 0);
    lv_obj_set_style_text_letter_space(p->date, 1, 0);

    /* Only the selected destination is shown. Arrows are directional, tappable hints; a horizontal swipe in
     * this central zone uses the same wrapping selector. */
    lv_obj_set_pos(p->nav_action, 108, 143);
    lv_obj_set_size(p->nav_action, 144, 88);
    lv_obj_clear_flag(p->nav_action, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_opa(p->nav_action, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(p->nav_action, LV_OPA_10, LV_STATE_PRESSED);
    lv_obj_set_style_radius(p->nav_action, 18, 0);
    lv_obj_set_pos(p->nav_content, 128, 154);
    lv_obj_set_size(p->nav_content, 104, 72);
    lv_obj_clear_flag(p->nav_content, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(p->nav_icon, LV_SYMBOL_DIRECTORY);
    lv_obj_set_width(p->nav_icon, 104);
    lv_obj_set_style_text_font(p->nav_icon, TF(UI_32), 0);
    lv_obj_set_style_text_color(p->nav_icon, TC(ACCENT_PRIMARY), 0);
    lv_obj_align(p->nav_icon, LV_ALIGN_TOP_MID, 0, 0);
    lv_label_set_text(p->nav_label, tr("Library"));
    lv_obj_set_width(p->nav_label, 136);
    lv_obj_set_style_text_font(p->nav_label, TF(UI_14), 0);
    lv_obj_set_style_text_color(p->nav_label, TC(TEXT_PRIMARY), 0);
    lv_obj_align(p->nav_label, LV_ALIGN_BOTTOM_MID, 0, -1);
    lv_obj_set_pos(p->nav_prev, 68, 171);
    lv_obj_set_pos(p->nav_next, 252, 171);
    lv_obj_set_style_text_color(lv_obj_get_child(p->nav_prev, 0), TC(TEXT_SECONDARY), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(p->nav_next, 0), TC(TEXT_SECONDARY), 0);
    lv_obj_clear_flag(p->nav_prev, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(p->nav_next, LV_OBJ_FLAG_HIDDEN);

    /* The mini-player is Home's sole glass card. Its 42px source artwork remains live and is shown 1:1. */
    /* Keep the full rounded card inside the 360px circular panel safe area. */
    lv_obj_set_pos(p->np, 70, 234);
    lv_obj_set_size(p->np, 220, 76);
    lv_obj_set_style_radius(p->np, 22, 0);
    lv_obj_set_style_bg_color(p->np, theme_variant() ? TC(SURFACE_RAISED) : TC(SURFACE), 0);
    lv_obj_set_style_bg_opa(p->np, theme_variant() ? LV_OPA_70 : LV_OPA_60, 0);
    lv_obj_set_style_border_color(p->np, TC(OUTLINE_BRIGHT), 0);
    lv_obj_set_style_border_opa(p->np, LV_OPA_20, 0);
    lv_obj_set_style_border_width(p->np, 1, 0);
    lv_obj_set_pos(p->np_thumb, 10, 10);
    lv_obj_set_size(p->np_thumb, 48, 48);
    lv_obj_set_style_radius(p->np_thumb, 12, 0);
    lv_obj_set_style_clip_corner(p->np_thumb, true, 0);
    lv_obj_set_style_bg_color(p->np_thumb, TC(ART_PLACEHOLDER), 0);
    lv_obj_set_style_bg_opa(p->np_thumb, LV_OPA_COVER, 0);
    lv_obj_set_size(p->np_art, 42, 42);
    lv_obj_center(p->np_art);
    lv_obj_set_style_text_font(p->np_glyph, TF(UI_20), 0);
    lv_obj_set_style_text_color(p->np_glyph, TC(TEXT_PRIMARY), 0);
    lv_obj_center(p->np_glyph);
    lv_obj_set_pos(p->np_title, 68, 13);
    lv_obj_set_size(p->np_title, 92, 24);
    lv_label_set_long_mode(p->np_title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(p->np_title, TF(USER_16), 0);
    lv_obj_set_style_text_color(p->np_title, TC(TEXT_PRIMARY), 0);
    lv_obj_set_pos(p->np_artist, 68, 38);
    lv_obj_set_size(p->np_artist, 92, 20);
    lv_label_set_long_mode(p->np_artist, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(p->np_artist, TF(USER_14), 0);
    lv_obj_set_style_text_color(p->np_artist, TC(TEXT_SECONDARY), 0);
    lv_obj_set_pos(p->pp, 164, 13);
    lv_obj_set_size(p->pp, 42, 42);
    lv_obj_set_style_radius(p->pp, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(p->pp, TC(ACCENT_PRIMARY), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(p->pp, LV_OPA_30, LV_STATE_PRESSED);
    lv_obj_set_style_text_color(p->pp_label, TC(TEXT_PRIMARY), 0);
    lv_obj_set_style_text_font(p->pp_label, TF(UI_20), 0);
    lv_obj_center(p->pp_label);
    lv_obj_set_pos(p->np_progress, 12, 68);
    lv_obj_set_size(p->np_progress, 196, 2);
    lv_obj_set_style_radius(p->np_progress, 1, LV_PART_MAIN);
    lv_obj_set_style_bg_color(p->np_progress, TC(CONTROL_TRACK), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(p->np_progress, LV_OPA_70, LV_PART_MAIN);
    lv_obj_set_style_border_width(p->np_progress, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(p->np_progress, 1, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(p->np_progress, TC(ACCENT_PRIMARY), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(p->np_progress, LV_OPA_COVER, LV_PART_INDICATOR);
}

/* The reviewed R06b/c/d surfaces share the same uninterrupted Open Sky background.
 * Keep this limited to those roots so accepted R01-R06a screens retain their own layouts. */
static void opensky_screen_root(lv_obj_t *root, int screen){
    switch(screen){
    case SCR_SETTINGS: case SCR_SETTING_DETAIL: case SCR_SETLIST: case SCR_QUICK: case SCR_QSCONFIG:
    case SCR_COLORPICK: case SCR_DATETIME: case SCR_DEBUG: case SCR_DEVICE_NAMES:
    case SCR_WIFI: case SCR_WIFI_INFO: case SCR_BT: case SCR_BT_INFO: case SCR_WORKMODE:
    case SCR_APPS: case SCR_WEATHER: case SCR_LASTFM: case SCR_HELP:
        break;
    default:
        return;
    }
    if(!root) return;
    lv_obj_set_style_bg_color(root, TC(DECOR_1), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(root, TC(CANVAS), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(root, LV_GRAD_DIR_VER, LV_PART_MAIN);
    lv_obj_set_style_bg_main_stop(root, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_grad_stop(root, 255, LV_PART_MAIN);
    lv_obj_set_style_bg_grad_opa(root, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, LV_PART_MAIN);
}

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
    .home = opensky_home,
    .nowplaying = opensky_nowplaying,
    .pass_end = opensky_center_beam_ink,
    .screen_root = opensky_screen_root,
};
