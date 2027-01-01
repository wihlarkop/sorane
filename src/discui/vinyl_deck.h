/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <lvgl/lvgl.h>

lv_obj_t *vinyl_np_create(void);
void vinyl_np_shown(lv_obj_t *scr);
lv_obj_t *vinyl_home_create(void);
void vinyl_lock_background(lv_obj_t *root);
void vinyl_saver_content(lv_obj_t *root);

void vinyl_player_menu(lv_event_t *e);
void vinyl_player_favorite_changed(lv_obj_t *scr);
void vinyl_record_create(lv_obj_t *parent);
