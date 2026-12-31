/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sleep_fade.h"

#include <string.h>

static int clamp_vol(int v)
{
	return v < 0 ? 0 : v > 100 ? 100 : v;
}

void sleep_fade_init(struct sleep_fade_state *st)
{
	if (!st)
		return;
	memset(st, 0, sizeof(*st));
	st->orig_vol = -1;
	st->last_sent_vol = -1;
}

int sleep_fade_curve(int orig_vol, int left_s, int fade_s)
{
	int base = clamp_vol(orig_vol);
	int denom, num, v;

	if (fade_s <= 0 || left_s >= fade_s)
		return base;
	if (left_s <= 1)
		return 0;
	denom = fade_s > 1 ? fade_s - 1 : 1;
	num = base * (left_s - 1);
	v = (num + denom / 2) / denom;
	return v < 0 ? 0 : v > base ? base : v;
}

int sleep_fade_effective_left(const struct sleep_fade_state *st, int64_t now_ms)
{
	int64_t elaps_s, rem;

	if (!st || st->sync_left_s <= 0)
		return 0;
	elaps_s = now_ms > st->sync_ms ? (now_ms - st->sync_ms) / 1000 : 0;
	rem = (int64_t)st->sync_left_s - elaps_s;
	return rem > 1 ? (int)rem : 1;
}

static enum sleep_fade_action reset_and_maybe_restore(struct sleep_fade_state *st, int *vol_out,
						      enum sleep_fade_action act)
{
	bool had = st->active && st->orig_vol >= 0;
	int orig = st->orig_vol;

	st->active = false;
	st->orig_vol = -1;
	st->last_sent_vol = -1;
	if (had) {
		if (vol_out)
			*vol_out = orig;
		return act;
	}
	return SLEEP_FADE_NONE;
}

enum sleep_fade_action sleep_fade_sync_timer(struct sleep_fade_state *st, int server_left_s,
					     int64_t now_ms, int *restore_vol)
{
	if (!st)
		return SLEEP_FADE_NONE;
	st->sync_left_s = server_left_s > 0 ? server_left_s : 0;
	st->sync_ms = now_ms;
	if (st->sync_left_s <= 0 || st->sync_left_s > SLEEP_FADE_SECS) {
		st->aborted = false;
		st->pre_poweroff_done = false;
		return reset_and_maybe_restore(st, restore_vol, SLEEP_FADE_RESTORE_VOL);
	}
	return SLEEP_FADE_NONE;
}

enum sleep_fade_action sleep_fade_step(struct sleep_fade_state *st, bool enabled, bool playing,
				       bool vol_fixed, int cur_vol, int out,
				       bool poweroff_action, int64_t now_ms, int *target_vol)
{
	int left_s, want;

	if (!st)
		return SLEEP_FADE_NONE;
	if (vol_fixed) {
		st->aborted = false;
		st->active = false;
		st->orig_vol = -1;
		st->last_sent_vol = -1;
		return SLEEP_FADE_NONE;
	}
	if (!enabled) {
		st->aborted = false;
		return reset_and_maybe_restore(st, target_vol, SLEEP_FADE_RESTORE_VOL);
	}
	if (st->active && out != st->last_out) {
		st->active = false;
		st->orig_vol = -1;
		st->last_sent_vol = -1;
		st->last_out = out;
		return SLEEP_FADE_NONE;
	}
	if (st->sync_left_s <= 0)
		return reset_and_maybe_restore(st, target_vol, SLEEP_FADE_RESTORE_VOL);
	left_s = sleep_fade_effective_left(st, now_ms);
	if (left_s > SLEEP_FADE_SECS)
		return reset_and_maybe_restore(st, target_vol, SLEEP_FADE_RESTORE_VOL);
	if (st->aborted || st->pre_poweroff_done)
		return SLEEP_FADE_NONE;
	if (!playing)
		return reset_and_maybe_restore(st, target_vol, SLEEP_FADE_RESTORE_VOL);

	if (!st->active) {
		int clamped = clamp_vol(cur_vol);
		if (clamped <= 0)
			return SLEEP_FADE_NONE;
		st->active = true;
		st->orig_vol = clamped;
		st->last_sent_vol = clamped;
		st->last_out = out;
		st->last_step_ms = 0;
		st->pre_poweroff_done = false;
	}

	if (poweroff_action && left_s <= 1 && !st->pre_poweroff_done) {
		st->pre_poweroff_done = true;
		return reset_and_maybe_restore(st, target_vol, SLEEP_FADE_PRE_POWEROFF);
	}

	if (st->last_step_ms > 0 && now_ms - st->last_step_ms < SLEEP_FADE_STEP_MIN_MS)
		return SLEEP_FADE_NONE;

	want = sleep_fade_curve(st->orig_vol, left_s, SLEEP_FADE_SECS);
	if (st->last_sent_vol >= 0 && want > st->last_sent_vol)
		want = st->last_sent_vol;
	if (want == st->last_sent_vol || want == clamp_vol(cur_vol)) {
		st->last_sent_vol = want;
		return SLEEP_FADE_NONE;
	}
	st->last_sent_vol = want;
	st->last_step_ms = now_ms;
	if (target_vol)
		*target_vol = want;
	return SLEEP_FADE_SET_VOL;
}

bool sleep_fade_on_external_vol(struct sleep_fade_state *st, int new_vol, bool from_user_input)
{
	if (!st || !st->active)
		return false;
	if (!from_user_input && clamp_vol(new_vol) == st->last_sent_vol)
		return false;
	st->aborted = true;
	st->active = false;
	st->orig_vol = -1;
	st->last_sent_vol = -1;
	return true;
}

enum sleep_fade_action sleep_fade_on_shutdown(struct sleep_fade_state *st, int *restore_vol)
{
	if (!st)
		return SLEEP_FADE_NONE;
	return reset_and_maybe_restore(st, restore_vol, SLEEP_FADE_RESTORE_VOL);
}
