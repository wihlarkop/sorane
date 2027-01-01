/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <lvgl/lvgl.h>

lv_obj_t *chrono_home_create(void);
void chrono_home_shown(lv_obj_t *scr);

lv_obj_t *chrono_np_create(void);
void chrono_np_shown(lv_obj_t *scr);
void chrono_np_favorite_changed(lv_obj_t *scr);
void chrono_np_menu(lv_event_t *e);

void chrono_lock_init(void);
void chrono_lock_update(void);
int chrono_lock_cover_px(int *y);

void chrono_saver_content(lv_obj_t *root);

void chrono_style_focus(lv_obj_t *obj, int pad);
