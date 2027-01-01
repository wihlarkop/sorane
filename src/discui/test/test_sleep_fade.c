/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "check.h"
#include "sleep_fade.h"

int main(void)
{
	struct sleep_fade_state st;
	int vol = -1;
	int64_t t = 10000;

	/* Volume fade curve clamping & monotonicity */
	CHECK(sleep_fade_curve(-5, 20, 20) == 0);
	CHECK(sleep_fade_curve(150, 20, 20) == 100);
	CHECK(sleep_fade_curve(60, 25, 20) == 60);
	CHECK(sleep_fade_curve(60, 20, 20) == 60);
	CHECK(sleep_fade_curve(60, 1, 20) == 0);
	CHECK(sleep_fade_curve(60, 0, 20) == 0);
	{
		int prev = 100;
		for (int s = 20; s >= 1; s--) {
			int v = sleep_fade_curve(60, s, 20);
			CHECK(v >= 0 && v <= 60);
			CHECK(v <= prev);
			prev = v;
		}
		CHECK(prev == 0);
	}

	/* Before final 20s window: no fade */
	sleep_fade_init(&st);
	CHECK(sleep_fade_sync_timer(&st, 60, t, &vol) == SLEEP_FADE_NONE);
	CHECK(sleep_fade_effective_left(&st, t + 10000) == 50);
	CHECK(sleep_fade_step(&st, true, true, false, 60, 0, false, t + 10000, &vol) == SLEEP_FADE_NONE);
	CHECK(!st.active && st.orig_vol == -1);

	/* Enter fade window at left=20s, step down at most ~1/s, then restore on cancel */
	t += 40000;
	CHECK(sleep_fade_effective_left(&st, t) == 20);
	CHECK(sleep_fade_step(&st, true, true, false, 60, 0, false, t, &vol) == SLEEP_FADE_NONE);
	CHECK(st.active && st.orig_vol == 60);

	t += 1000; /* left=19 */
	CHECK(sleep_fade_step(&st, true, true, false, 60, 0, false, t, &vol) == SLEEP_FADE_SET_VOL);
	CHECK(vol < 60 && vol > 50);
	/* Throttled within 900ms */
	CHECK(sleep_fade_step(&st, true, true, false, vol, 0, false, t + 400, &vol) == SLEEP_FADE_NONE);

	/* Server echo matching last_sent_vol does not abort fade */
	CHECK(!sleep_fade_on_external_vol(&st, st.last_sent_vol, false));
	CHECK(st.active);

	/* Cancel sleep timer restores original volume 60 */
	CHECK(sleep_fade_sync_timer(&st, 0, t + 500, &vol) == SLEEP_FADE_RESTORE_VOL);
	CHECK(vol == 60 && !st.active && st.orig_vol == -1);

	/* Pause/stop mid-fade restores original volume */
	sleep_fade_init(&st);
	CHECK(sleep_fade_sync_timer(&st, 15, t, &vol) == SLEEP_FADE_NONE);
	CHECK(sleep_fade_step(&st, true, true, false, 45, 1, false, t, &vol) == SLEEP_FADE_SET_VOL);
	CHECK(st.active && st.orig_vol == 45 && vol < 45);
	CHECK(sleep_fade_step(&st, true, false, false, vol, 1, false, t + 1000, &vol) == SLEEP_FADE_RESTORE_VOL);
	CHECK(vol == 45 && !st.active);

	/* Manual user volume adjustment aborts fade without snapping back */
	sleep_fade_init(&st);
	CHECK(sleep_fade_sync_timer(&st, 15, t, &vol) == SLEEP_FADE_NONE);
	CHECK(sleep_fade_step(&st, true, true, false, 50, 1, false, t, &vol) == SLEEP_FADE_SET_VOL);
	CHECK(sleep_fade_on_external_vol(&st, 70, true));
	CHECK(!st.active && st.aborted);
	CHECK(sleep_fade_step(&st, true, true, false, 70, 1, false, t + 1000, &vol) == SLEEP_FADE_NONE);

	/* Output switch mid-fade drops fade state safely without blasting new output */
	sleep_fade_init(&st);
	CHECK(sleep_fade_sync_timer(&st, 15, t, &vol) == SLEEP_FADE_NONE);
	CHECK(sleep_fade_step(&st, true, true, false, 50, 1, false, t, &vol) == SLEEP_FADE_SET_VOL);
	CHECK(sleep_fade_step(&st, true, true, false, 30, 0, false, t + 1000, &vol) == SLEEP_FADE_NONE);
	CHECK(!st.active);

	/* S/PDIF fixed mode is untouched */
	sleep_fade_init(&st);
	CHECK(sleep_fade_sync_timer(&st, 10, t, &vol) == SLEEP_FADE_NONE);
	CHECK(sleep_fade_step(&st, true, true, true, 100, 0, false, t, &vol) == SLEEP_FADE_NONE);

	/* Poweroff action pre-restores before poweroff at left <= 1 and stays inactive */
	sleep_fade_init(&st);
	CHECK(sleep_fade_sync_timer(&st, 10, t, &vol) == SLEEP_FADE_NONE);
	CHECK(sleep_fade_step(&st, true, true, false, 72, 0, true, t, &vol) == SLEEP_FADE_SET_VOL);
	CHECK(sleep_fade_step(&st, true, true, false, vol, 0, true, t + 9000, &vol) == SLEEP_FADE_PRE_POWEROFF);
	CHECK(vol == 72 && !st.active && st.pre_poweroff_done);
	CHECK(sleep_fade_step(&st, true, true, false, 72, 0, true, t + 10000, &vol) == SLEEP_FADE_NONE);

	/* Shutdown mid-fade restores original volume */
	sleep_fade_init(&st);
	CHECK(sleep_fade_sync_timer(&st, 12, t, &vol) == SLEEP_FADE_NONE);
	CHECK(sleep_fade_step(&st, true, true, false, 64, 0, false, t, &vol) == SLEEP_FADE_SET_VOL);
	CHECK(sleep_fade_on_shutdown(&st, &vol) == SLEEP_FADE_RESTORE_VOL);
	CHECK(vol == 64 && !st.active);

	CHECK_DONE();
}
