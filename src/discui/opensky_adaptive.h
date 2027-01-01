/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum opensky_preset { SKY_DEFAULT, SKY_TOKYO_DUSK, SKY_ALPINE_DAWN, SKY_NORDIC_SNOW };

enum opensky_preset opensky_adaptive_read(const char *path);
bool opensky_adaptive_sample(const uint8_t *bgra, size_t bytes, unsigned w,
                             unsigned h, unsigned stride, uint32_t *rgb);
uint32_t opensky_adaptive_blend(uint32_t base, uint32_t tint);

#ifndef OPENSKY_V12_HOST_TEST
#include <lvgl/lvgl.h>
void opensky_adaptive_apply(lv_color_t *top, lv_color_t *mid, lv_color_t *bot);
#endif
