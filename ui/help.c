/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 diskOS contributors */
/* Compact reference for navigation gestures that already exist in diskOS. */
#include "screens.h"
#include "theme.h"
#include "theme_kit.h"
#include "i18n.h"

static void help_heading(lv_obj_t *body, const char *text){
    lv_obj_t *l = lv_label_create(body);
    lv_label_set_text(l, tr(text));
    lv_obj_set_width(l, 270);
    lv_obj_set_style_text_font(l, TF(UI_14), 0);
    lv_obj_set_style_text_color(l, TC(TEXT_MUTED), 0);
}

static void help_gesture(lv_obj_t *body, const char *symbol,
                         const char *gesture, const char *result){
    lv_obj_t *row = lv_obj_create(body);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, 270, 44);
    lv_obj_set_style_radius(row, 16, 0);
    lv_obj_set_style_bg_color(row, TC(SURFACE), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_60, 0);
    lv_obj_set_style_pad_hor(row, 10, 0);

    lv_obj_t *icon = lv_label_create(row);
    lv_label_set_text(icon, symbol);
    lv_obj_set_style_text_font(icon, TF(ICON_28), 0);
    lv_obj_set_style_text_color(icon, TC(ACCENT_PRIMARY), 0);
    lv_obj_align(icon, LV_ALIGN_LEFT_MID, 1, 0);

    lv_obj_t *label = lv_label_create(row);
    lv_label_set_text_fmt(label, "%s\n%s", tr(gesture), tr(result));
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(label, 202);
    lv_obj_set_style_text_font(label, TF(UI_14), 0);
    lv_obj_set_style_text_color(label, TC(TEXT_PRIMARY), 0);
    lv_obj_align(label, LV_ALIGN_LEFT_MID, 48, 0);
}

void help_create(lv_obj_t *root){
    ui_header(root, "Help & Gestures");

    lv_obj_t *body = lv_obj_create(root);
    lv_obj_remove_style_all(body);
    lv_obj_set_size(body, 290, 268);
    lv_obj_align(body, LV_ALIGN_TOP_MID, 0, 78);
    lv_obj_set_style_pad_hor(body, 10, 0);
    lv_obj_set_style_pad_bottom(body, 44, 0);
    lv_obj_set_style_pad_row(body, 5, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scroll_dir(body, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_OFF);

    help_heading(body, "Quick gestures");
    help_gesture(body, LV_SYMBOL_LEFT " " LV_SYMBOL_RIGHT,
                 "Swipe left or right on Home", "Browse Home shortcuts");
    help_gesture(body, LV_SYMBOL_BARS, "Tap Apps in the Home carousel", "Open Apps");
    help_gesture(body, LV_SYMBOL_DOWN, "Swipe down from the top edge", "Open Quick Settings");
    help_gesture(body, LV_SYMBOL_RIGHT, "Swipe right from the left edge", "Go back one page");
    help_gesture(body, LV_SYMBOL_UP, "Swipe up from the bottom edge", "Go to Home");
    help_heading(body, "Now Playing");
    help_gesture(body, LV_SYMBOL_LEFT, "Swipe left on Now Playing", "Track Actions and playback options");
}
