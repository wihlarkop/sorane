/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdbool.h>

enum opensky_ab_mode { AB_OFF, AB_A_SET, AB_LOOPING };

struct opensky_ab {
	enum opensky_ab_mode mode;
	int song_id;
	unsigned a_ms, b_ms;
};

struct opensky_bookmark {
	char uri[1024];
	unsigned position_ms;
};

void opensky_ab_track(struct opensky_ab *loop, bool active, int song_id);
bool opensky_ab_cycle(struct opensky_ab *loop, int song_id, unsigned elapsed, unsigned total);
bool opensky_ab_target(const struct opensky_ab *loop, unsigned elapsed, unsigned *target);
bool opensky_bookmark_read(const char *path, struct opensky_bookmark *mark);
bool opensky_bookmark_write(const char *path, const char *uri, unsigned position_ms);

#ifndef OPENSKY_V12_HOST_TEST
#include <lvgl/lvgl.h>
void opensky_ab_controls(lv_obj_t *screen, lv_obj_t **label);
void opensky_ab_refresh(lv_obj_t *label);
void opensky_ab_scrubbing(bool active);
#endif
