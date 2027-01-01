/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include "ui.h"

extern const struct screen_ops scr_gif_picker;

bool gif_saver_selected(void);
void gif_saver_start(lv_obj_t *parent);
