/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "discsys.h"

#include <disc/settings.h>
#include <stdio.h>
#include <syslog.h>

#define RAMP_STEP_MS 80
#define RAMP_STEPS 5

static guint ramp_src;
static int ramp_from, ramp_to, ramp_step;
static bool ramp_toast;
static int sleep_ceiling = -1;

int volume_connect_target(int remembered)
{
	if (set_get_bool("audio.safe_volume"))
		remembered = MIN(remembered, set_get_int("audio.safe_volume_max"));
	return remembered;
}

int volume_fade_limit(int pct)
{
	return sleep_ceiling < 0 ? pct : MIN(pct, sleep_ceiling);
}

bool volume_fading(void)
{
	return sleep_ceiling >= 0;
}

void volume_fade_set(int pct)
{
	sleep_ceiling = pct < 0 ? -1 : volume_fade_limit(MIN(pct, sys.volume));
}

void volume_switch_toast(void)
{
	struct kvbuf b;
	const char *out = volume_spdif() ? "spdif" : sys.output == OUT_DAC ? (sys.jack == 44 ? "jack44" : "jack35")
								: output_name(sys.output);
	const char *label = volume_spdif() ? "S/PDIF"
			  : sys.output == OUT_DAC ? (sys.jack == 44 ? "4.4 mm" : "3.5 mm")
			  : sys.output == OUT_BT ? (sys.bt_name[0] ? sys.bt_name : "Bluetooth")
			  : (sys.usbdac.name[0] ? sys.usbdac.name : "USB DAC");
	const char *eq = eq_active_name();
	char text[192];

	snprintf(text, sizeof(text), "%s · %d%% · EQ %s", label, sys.volume, eq[0] ? eq : "Off");
	kv_init(&b);
	kv_raw(&b, "!toast");
	kv_str(&b, "kind", "output");
	kv_str(&b, "out", out);
	kv_int(&b, "pct", sys.volume);
	kv_str(&b, "eq", eq);
	kv_str(&b, "text", text);
	ev_kv(&b);
}

bool volume_ramp_cancel(void)
{
	bool show = ramp_src && ramp_toast;

	if (ramp_src)
		g_source_remove(ramp_src);
	ramp_src = 0;
	return show;
}

bool volume_ramp_take(int *target)
{
	*target = ramp_src ? ramp_to : sys.volume;
	return volume_ramp_cancel();
}

static gboolean ramp_tick(gpointer data)
{
	int pct;

	(void)data;
	if (sys.shutting_down) {
		ramp_src = 0;
		return G_SOURCE_REMOVE;
	}
	/* Give an already-open ALSA EQ plugin time to reload while quiet. */
	if (++ramp_step == 0)
		return G_SOURCE_CONTINUE;
	pct = ramp_from + (ramp_to - ramp_from) * ramp_step / RAMP_STEPS;
	if (!volume_apply_level(volume_fade_limit(pct), "handoff")) {
		ramp_src = 0;
		volume_route_abort();
		return G_SOURCE_REMOVE;
	}
	if (ramp_step < RAMP_STEPS)
		return G_SOURCE_CONTINUE;
	ramp_src = 0;
	if (ramp_toast)
		volume_switch_toast();
	return G_SOURCE_REMOVE;
}

void volume_ramp_start(int target, bool show, bool ramp)
{
	volume_ramp_cancel();
	target = volume_fade_limit(target);
	if (!ramp || target <= sys.volume) {
		if (!volume_apply_level(target, "handoff"))
			volume_route_abort();
		else if (show)
			volume_switch_toast();
		return;
	}
	ramp_from = sys.volume;
	ramp_to = target;
	ramp_step = -1;
	ramp_toast = show;
	ramp_src = g_timeout_add(RAMP_STEP_MS, ramp_tick, NULL);
}
