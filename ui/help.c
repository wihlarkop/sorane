/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 diskOS contributors */
/* Compact reference for navigation gestures that already exist in diskOS. */
#include "screens.h"
#include "theme.h"
#include "theme_kit.h"
#include "i18n.h"

enum { HELP_SWIPE_H, HELP_APPS, HELP_SWIPE_DOWN, HELP_BACK, HELP_HOME, HELP_NOW_PLAYING };
static lv_obj_t *g_body;

static lv_point_t line_lr[][2] = {{{4,18},{32,18}},{{4,18},{11,11}},{{4,18},{11,25}},
                                  {{32,18},{25,11}},{{32,18},{25,25}}};
static lv_point_t line_down[][2] = {{{18,4},{18,31}},{{18,31},{11,24}},{{18,31},{25,24}}};
static lv_point_t line_left[][2] = {{{31,18},{5,18}},{{5,18},{13,10}},{{5,18},{13,26}}};
static lv_point_t line_right[][2] = {{{5,18},{31,18}},{{31,18},{23,10}},{{31,18},{23,26}}};
static lv_point_t line_home[][2] = {{{4,17},{18,5}},{{18,5},{32,17}},{{9,16},{9,31}},
                                    {{9,31},{27,31}},{{27,31},{27,16}}};

static void gesture_line(lv_obj_t *parent, lv_point_t points[2]){
    lv_obj_t *line = lv_line_create(parent);
    lv_line_set_points(line, points, 2);
    lv_obj_set_style_line_color(line, TC(ACCENT_PRIMARY), 0);
    lv_obj_set_style_line_width(line, 2, 0);
    lv_obj_set_style_line_rounded(line, true, 0);
    lv_obj_clear_flag(line, LV_OBJ_FLAG_CLICKABLE);
}

static void help_icon(lv_obj_t *row, int kind){
    lv_obj_t *icon = lv_obj_create(row);
    lv_obj_remove_style_all(icon);
    lv_obj_clear_flag(icon, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(icon, 36, 36);
    lv_obj_align(icon, LV_ALIGN_LEFT_MID, 8, 0);
    if(kind == HELP_APPS){
        for(int y=0;y<2;y++) for(int x=0;x<2;x++){
            lv_obj_t *tile = lv_obj_create(icon);
            lv_obj_remove_style_all(tile);
            lv_obj_clear_flag(tile, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_set_size(tile, 10, 10);
            lv_obj_set_pos(tile, 5 + x*15, 5 + y*15);
            lv_obj_set_style_radius(tile, 2, 0);
            lv_obj_set_style_bg_color(tile, TC(ACCENT_PRIMARY), 0);
            lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
        }
    }else if(kind == HELP_SWIPE_H){
        for(unsigned i=0;i<5;i++) gesture_line(icon, line_lr[i]);
    }else if(kind == HELP_SWIPE_DOWN){
        for(unsigned i=0;i<3;i++) gesture_line(icon, line_down[i]);
    }else if(kind == HELP_BACK){
        for(unsigned i=0;i<3;i++) gesture_line(icon, line_right[i]);
    }else if(kind == HELP_NOW_PLAYING){
        for(unsigned i=0;i<3;i++) gesture_line(icon, line_left[i]);
    }else{
        for(unsigned i=0;i<5;i++) gesture_line(icon, line_home[i]);
    }
}

static void help_heading(lv_obj_t *body, const char *text){
    lv_obj_t *l = lv_label_create(body);
    lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_label_set_text(l, tr(text));
    lv_obj_set_width(l, 234);
    lv_obj_set_style_text_font(l, TF(UI_14), 0);
    lv_obj_set_style_text_color(l, TC(TEXT_MUTED), 0);
}

static void help_gesture(lv_obj_t *body, int icon_kind,
                         const char *gesture, const char *result){
    lv_obj_t *row = lv_obj_create(body);
    lv_obj_remove_style_all(row);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(row, 234, 64);
    lv_obj_set_style_radius(row, 16, 0);
    lv_obj_set_style_bg_color(row, TC(SURFACE), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_60, 0);
    lv_obj_set_style_pad_hor(row, 4, 0);
    help_icon(row, icon_kind);

    lv_obj_t *label = lv_label_create(row);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_label_set_text(label, tr(gesture));
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_size(label, 174, LV_SIZE_CONTENT);
    lv_obj_set_style_text_font(label, TF(UI_14), 0);
    lv_obj_set_style_text_color(label, TC(TEXT_PRIMARY), 0);
    lv_obj_set_pos(label, 48, 4);
    lv_obj_update_layout(label);

    lv_obj_t *destination = lv_label_create(row);
    lv_obj_clear_flag(destination, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_label_set_text(destination, tr(result));
    lv_label_set_long_mode(destination, LV_LABEL_LONG_WRAP);
    lv_obj_set_size(destination, 174, LV_SIZE_CONTENT);
    lv_obj_set_style_text_font(destination, TF(UI_12), 0);
    lv_obj_set_style_text_color(destination, TC(TEXT_MUTED), 0);
    int destination_y = 4 + lv_obj_get_height(label) + 2;
    lv_obj_set_pos(destination, 48, destination_y);
    lv_obj_update_layout(destination);
    int row_height = destination_y + lv_obj_get_height(destination) + 4;
    if(row_height > 64) lv_obj_set_height(row, row_height);
}

void help_create(lv_obj_t *root){
    ui_header(root, "Help & Gestures");

    lv_obj_t *body = g_body = lv_obj_create(root);
    lv_obj_remove_style_all(body);
    lv_obj_set_size(body, 250, 220);
    lv_obj_align(body, LV_ALIGN_TOP_MID, 0, 82);
    lv_obj_set_style_pad_hor(body, 0, 0);
    lv_obj_set_style_pad_bottom(body, 44, 0);
    lv_obj_set_style_pad_row(body, 5, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scroll_dir(body, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_OFF);

    help_heading(body, "Quick gestures");
    help_gesture(body, HELP_SWIPE_H,
                 "Swipe left or right on Home", "Browse Home shortcuts");
    help_gesture(body, HELP_APPS, "Tap Apps in the Home carousel", "Open Apps");
    help_gesture(body, HELP_SWIPE_DOWN, "Swipe down from the top edge", "Open Quick Settings");
    help_gesture(body, HELP_BACK, "Swipe right from the left edge", "Go back one page");
    help_gesture(body, HELP_HOME, "Swipe up from the bottom edge", "Go to Home");
    help_heading(body, "Now Playing");
    help_gesture(body, HELP_NOW_PLAYING, "Swipe left on Now Playing", "Track Actions and playback options");
}

void help_open(void){
    if(g_body && lv_obj_is_valid(g_body)) lv_obj_scroll_to_y(g_body, 0, LV_ANIM_OFF);
    screen_show(SCR_HELP);
}
