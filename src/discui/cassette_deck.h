/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <lvgl/lvgl.h>
#include <stdbool.h>

struct vrow;

lv_obj_t *cassette_np_create(void);
void cassette_np_shown(lv_obj_t *scr);
void cassette_np_favorite_changed(lv_obj_t *scr);

lv_obj_t *cassette_home_create(void);
void cassette_home_shown(lv_obj_t *scr);

void cassette_lock_background(lv_obj_t *root);
void cassette_saver_content(lv_obj_t *root);

void cassette_style_focus_ring(lv_obj_t *obj, int pad);
void cassette_style_card(lv_obj_t *obj, int radius);
void cassette_style_dialog_btn(lv_obj_t *btn, bool primary);
void cassette_style_vlist_row(lv_obj_t *obj, const struct vrow *d, bool empty);
void cassette_style_text_input(lv_obj_t *ta, lv_obj_t *kb);
