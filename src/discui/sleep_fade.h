/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define SLEEP_FADE_SECS 20
#define SLEEP_FADE_STEP_MIN_MS 900

enum sleep_fade_action {
	SLEEP_FADE_NONE = 0,
	SLEEP_FADE_SET_VOL,
	SLEEP_FADE_RESTORE_VOL,
	SLEEP_FADE_PRE_POWEROFF,
};

struct sleep_fade_state {
	bool active;
	bool aborted;
	bool pre_poweroff_done;
	int orig_vol;
	int last_sent_vol;
	int last_out;
	int sync_left_s;
	int64_t sync_ms;
	int64_t last_step_ms;
};

void sleep_fade_init(struct sleep_fade_state *st);
int sleep_fade_curve(int orig_vol, int left_s, int fade_s);
int sleep_fade_effective_left(const struct sleep_fade_state *st, int64_t now_ms);
enum sleep_fade_action sleep_fade_sync_timer(struct sleep_fade_state *st, int server_left_s,
					     int64_t now_ms, int *restore_vol);
enum sleep_fade_action sleep_fade_step(struct sleep_fade_state *st, bool enabled, bool playing,
				       bool vol_fixed, int cur_vol, int out,
				       bool poweroff_action, int64_t now_ms, int *target_vol);
bool sleep_fade_on_external_vol(struct sleep_fade_state *st, int new_vol, bool from_user_input);
enum sleep_fade_action sleep_fade_on_shutdown(struct sleep_fade_state *st, int *restore_vol);
