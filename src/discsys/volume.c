#include "discsys.h"

#include <disc/settings.h>
#include <errno.h>
#include <mpd/client.h>
#include <stdio.h>
#include <string.h>
#include <syslog.h>

#define HEADPHONE_DEFAULT 15
#define BALANCED_DEFAULT 10
#define SPDIF_DEFAULT 100
#define AVRCP_MAX 127
#define ECHO_MS 1000
#define RESTORE_MS 2000

static struct {
	bool active, verified, failed, inflight;
	int want, sent;
	unsigned generation, sent_generation;
	gint64 sent_at;
	char mac[24];
	guint restore_src, echo_src;
} av = { .want = -1 };

static bool ready;
static int mpd_level = -1;
static int abs_target = -1;
static bool abs_toast, abs_ramp;
static int sleep_restore;

bool volume_spdif(void)
{
	return sys.output == OUT_DAC && set_get_bool("audio.spdif");
}

static bool spdif_fixed(void)
{
	return volume_spdif() && (sys.mode == MODE_USBDAC || sys.mode == MODE_AIRPLAY || sys.mode == MODE_RTP);
}

static void state_key(char *key, size_t len)
{
	if (sys.mode == MODE_BTRX)
		snprintf(key, len, "vol.btrx");
	else if (sys.mode == MODE_AIRPLAY)
		snprintf(key, len, "vol.airplay");
	else if (sys.mode == MODE_RTP)
		snprintf(key, len, "vol.rtp");
	else if (sys.output == OUT_BT)
		snprintf(key, len, "vol.bt.%s", sys.bt_dev[0] ? sys.bt_dev : "any");
	else if (sys.output == OUT_USB)
		snprintf(key, len, "vol.usb.%s", sys.usbdac.id[0] ? sys.usbdac.id : "any");
	else if (sys.mode == MODE_PLAYER && volume_spdif())
		snprintf(key, len, "vol.spdif");
	else
		snprintf(key, len, "%s", sys.jack == 44 ? "vol.jack44" : "vol.jack35");
}

static int clamp_pct(int v)
{
	return CLAMP(v, 0, 100);
}

static int stored_key(const char *key)
{
	int def = !strcmp(key, "vol.spdif") ? SPDIF_DEFAULT
		: !strcmp(key, "vol.jack44") ? BALANCED_DEFAULT
					     : HEADPHONE_DEFAULT;

	return clamp_pct(state_get_int(key, def));
}

static int stored(void)
{
	char key[48];
	int v;

	state_key(key, sizeof(key));
	v = stored_key(key);
	if (sys.output == OUT_DAC && !volume_spdif() && sys.mode == MODE_PLAYER && hw_jack_overlap())
		v = MIN(v, MIN(stored_key("vol.jack35"), stored_key("vol.jack44")));
	return v;
}

static int to_avrcp(int pct)
{
	return (pct * AVRCP_MAX + 50) / 100;
}

static int from_avrcp(int level)
{
	return clamp_pct((level * 100 + AVRCP_MAX / 2) / AVRCP_MAX);
}

static bool pinned(void)
{
	return (sys.output == OUT_USB && sys.usbdac.hw) || (sys.output == OUT_BT && av.active && av.verified);
}

static bool apply_hw(int pct)
{
	if (sys.output == OUT_DAC && !volume_spdif())
		return hw_volpct(pct);
	if (sys.output == OUT_USB && sys.usbdac.hw && !strcmp(sys.usbdac.state, "ready"))
		return hw_usbvol(pct);
	return true;
}

static bool park_dac(void)
{
	char reply[256];

	if (sys.output == OUT_DAC || sys.fake_hw || !hw_request("off", reply, sizeof(reply)))
		return true;
	logmsg(LOG_WARNING, "discd off failed");
	return false;
}

static void announce(const char *src)
{
	struct kvbuf b;

	kv_init(&b);
	kv_raw(&b, "!vol");
	kv_int(&b, "pct", sys.volume);
	kv_str(&b, "out", output_name(sys.output));
	if (src)
		kv_str(&b, "src", src);
	if (sys.fake_hw && src)
		logmsg(LOG_INFO, "volume: %s %s jack=%d pct=%d mpd=%d", src, output_name(sys.output), sys.jack, sys.volume, mpd_level);
	ev_kv(&b);
}

static bool set_mpd(int pct)
{
	struct mpd_connection *c;

	if (sys.mode != MODE_PLAYER)
		return true;
	c = mpdc();
	if (c && mpd_run_set_volume(c, pct)) {
		mpd_level = pct;
		return true;
	}
	mpdc_report("setvol");
	return false;
}

static void remember(int pct)
{
	char key[48];

	state_key(key, sizeof(key));
	state_set_int(key, pct);
}

static void echo_cancel(void)
{
	if (av.echo_src)
		g_source_remove(av.echo_src);
	av.echo_src = 0;
}

static void abs_send(int level)
{
	echo_cancel();
	av.want = level;
	if (av.inflight)
		return;
	av.inflight = true;
	av.want = -1;
	av.sent = level;
	av.sent_generation = av.generation;
	av.sent_at = now_ms();
	bt_abs_set(level);
}

static void abs_enter(void)
{
	int level = to_avrcp(output_level());

	if (av.restore_src) {
		g_source_remove(av.restore_src);
		av.restore_src = 0;
	}
	av.active = true;
	av.verified = false;
	logmsg(LOG_INFO, "bluetooth: absolute volume: probing %s", sys.bt_dev);
	abs_send(level != bt_abs_level() ? level : level ? level - 1 : 1);
}

static gboolean restore_due(gpointer data)
{
	(void)data;
	av.restore_src = 0;
	if (!av.active && sys.output == OUT_BT && bt_abs_ready() && !strcmp(av.mac, sys.bt_dev))
		abs_send(AVRCP_MAX);
	return G_SOURCE_REMOVE;
}

static void abs_leave(bool restore)
{
	bool was_verified = av.verified;

	if (!av.active)
		return;
	av.generation++;
	av.active = false;
	av.verified = false;
	av.want = -1;
	echo_cancel();
	if (restore && was_verified && !av.restore_src)
		av.restore_src = g_timeout_add(RESTORE_MS, restore_due, NULL);
}

static bool abs_wanted(void)
{
	return sys.output == OUT_BT && set_get_bool("bt.abs_volume") && !av.failed && bt_abs_ready();
}

static void abs_device(void)
{
	if (strcmp(av.mac, sys.bt_dev)) {
		abs_leave(false);
		snprintf(av.mac, sizeof(av.mac), "%s", sys.bt_dev);
		av.failed = false;
	}
}

static bool abs_prepare(int target, bool show, bool ramp)
{
	if (!set_mpd(0))
		return false;
	sys.volume = 0;
	announce("handoff");
	abs_target = target;
	abs_toast = show;
	abs_ramp = ramp;
	abs_enter();
	return true;
}

void volume_abs_sync(void)
{
	if (sys.mode == MODE_AIRPLAY || sys.mode == MODE_RTP)
		return;
	if (sys.mode == MODE_BTRX) {
		if (bt_abs_ready())
			abs_send(to_avrcp(sys.volume));
		return;
	}
	if (!ready || sys.output != OUT_BT)
		return;
	abs_device();
	if (abs_wanted()) {
		if (!av.active) {
			int target;
			bool show = volume_ramp_take(&target);

			if (!abs_prepare(target, show, true))
				volume_route_abort();
		}
	} else if (av.active) {
		int target;
		bool show = volume_ramp_take(&target);

		if (abs_target >= 0) {
			target = abs_target;
			show = abs_toast;
		}
		abs_target = -1;
		abs_leave(!set_get_bool("bt.abs_volume") && bt_abs_ready());
		volume_ramp_start(target, show, true);
	}
}

static gboolean echo_due(gpointer data)
{
	(void)data;
	av.echo_src = 0;
	if (av.active && !av.verified)
		abs_send(to_avrcp(output_level()));
	return G_SOURCE_REMOVE;
}

void volume_abs_done(int err)
{
	char msg[96];

	av.inflight = false;
	if (av.sent_generation != av.generation) {
		if (av.want >= 0)
			abs_send(av.want);
		return;
	}
	if (sys.mode == MODE_BTRX) {
		if (err)
			logmsg(LOG_WARNING, "bluetooth: phone volume: %s", err == -ENOTSUP ? "not supported" : "failed");
		else if (av.want >= 0)
			abs_send(av.want);
		return;
	}
	if (err) {
		int pending = abs_target;

		logmsg(LOG_WARNING, "bluetooth: absolute volume on %s %s", sys.bt_dev, err == -ENOTSUP ? "not supported" : "failed");
		if (err == -ENOTSUP && av.active && !av.failed) {
			av.failed = true;
			snprintf(msg, sizeof(msg), "%s: no absolute volume", sys.bt_name[0] ? sys.bt_name : "Headphones");
			ev_toast(msg);
		}
		av.want = -1;
		abs_target = -1;
		if (!av.active)
			return;
		abs_leave(false);
		if (err == -ENOTSUP && pending >= 0)
			volume_ramp_start(pending, abs_toast, abs_ramp);
		else
			volume_route_abort();
		return;
	}
	if (av.want >= 0) {
		abs_send(av.want);
		return;
	}
	if (av.active && !av.verified) {
		if (av.sent != to_avrcp(output_level())) {
			if (bt_abs_level() == av.sent)
				abs_send(to_avrcp(output_level()));
			else
				av.echo_src = g_timeout_add(ECHO_MS, echo_due, NULL);
			return;
		}
		av.verified = true;
		logmsg(LOG_INFO, "bluetooth: absolute volume on for %s", sys.bt_dev);
		if (abs_target >= 0) {
			int target = abs_target;

			abs_target = -1;
			volume_ramp_start(target, abs_toast, abs_ramp);
		}
	}
}

void volume_on_headset(int level)
{
	if (sys.mode == MODE_BTRX) {
		if ((level == av.sent && now_ms() - av.sent_at < ECHO_MS) || level == to_avrcp(sys.volume))
			return;
		volume_fade_set(-1);
		volume_ramp_cancel();
		if (volume_apply_level(from_avrcp(level), "phone"))
			remember(sys.volume);
		return;
	}
	if (av.echo_src && level == av.sent) {
		abs_send(to_avrcp(output_level()));
		return;
	}
	if (!ready || sys.output != OUT_BT || !pinned() || av.inflight ||
	    (level == av.sent && now_ms() - av.sent_at < ECHO_MS) || level == to_avrcp(sys.volume))
		return;
	volume_fade_set(-1);
	bool show = volume_ramp_cancel();
	sys.volume = from_avrcp(level);
	remember(sys.volume);
	announce("headset");
	if (show)
		volume_switch_toast();
}

const char *volume_abs_status(void)
{
	if (!set_get_bool("bt.abs_volume"))
		return "off";
	if (av.failed)
		return "unsupported";
	if (sys.output == OUT_BT && pinned())
		return "on";
	return av.active ? "probing" : "unavailable";
}

void volume_init(void)
{
	int legacy = clamp_pct(state_get_int("vol.dac", HEADPHONE_DEFAULT));

	if (!state_get_str("vol.jack35"))
		state_set_int("vol.jack35", MIN(legacy, HEADPHONE_DEFAULT));
	if (!state_get_str("vol.jack44"))
		state_set_int("vol.jack44", MIN(legacy, BALANCED_DEFAULT));
}

static bool unplugged(void)
{
	return sys.output == OUT_DAC && !volume_spdif() && hw_jack_unplugged();
}

bool volume_apply_level(int pct, const char *src)
{
	pct = unplugged() ? 0 : clamp_pct(pct);
	if (!apply_hw(pct) || !set_mpd(pinned() && pct > 0 ? 100 : pct))
		return false;
	sys.volume = pct;
	if (sys.output == OUT_BT && av.verified && to_avrcp(pct) != av.sent)
		abs_send(to_avrcp(pct));
	announce(src);
	return true;
}

bool volume_route_begin(void)
{
	bool mpd_ok, hw_ok;

	volume_ramp_cancel();
	abs_target = -1;
	abs_leave(false);
	if (av.restore_src)
		g_source_remove(av.restore_src);
	av.restore_src = 0;
	ready = false;
	mpd_ok = set_mpd(0);
	hw_ok = apply_hw(0);
	sys.volume = 0;
	announce("quiet");
	return mpd_ok && hw_ok;
}

void volume_route_abort(void)
{
	struct mpd_connection *c;
	struct mpd_status *s;

	volume_route_begin();
	c = sys.mode == MODE_PLAYER ? mpdc() : NULL;
	s = c ? mpd_run_status(c) : NULL;
	if (s) {
		bool playing = mpd_status_get_state(s) == MPD_STATE_PLAY;

		mpd_status_free(s);
		if (playing && !mpd_run_pause(c, true))
			mpdc_report("pause after failed handoff");
	}
	logmsg(LOG_WARNING, "volume handoff stopped");
}

bool volume_route_finish(bool show, bool ramp)
{
	bool toast = show && !unplugged();
	int target;

	if (!eq_apply_active() || !park_dac() || (!spdif_fixed() && !volume_apply_level(0, "handoff"))) {
		volume_route_abort();
		return false;
	}
	ready = true;
	if (spdif_fixed()) {
		sys.volume = 100;
		announce("handoff");
		if (show)
			volume_switch_toast();
		return true;
	}
	target = unplugged() ? 0 : volume_spdif() ? stored() : volume_connect_target(stored());
	if (volume_fading())
		sleep_restore = target;
	target = volume_fade_limit(target);
	abs_device();
	if (abs_wanted()) {
		if (!abs_prepare(target, toast, ramp)) {
			volume_route_abort();
			return false;
		}
	} else {
		volume_ramp_start(target, toast, ramp && !volume_spdif());
	}
	return ready;
}

void volume_mpd_lost(void)
{
	volume_ramp_cancel();
	abs_target = -1;
	abs_leave(false);
	ready = false;
	mpd_level = -1;
}

void volume_on_mixer(int pct)
{
	if (pct == mpd_level)
		return;
	if (!ready) {
		set_mpd(0);
		return;
	}
	volume_set(pct);
}

bool volume_set(int pct)
{
	if (spdif_fixed()) {
		ev_toast("S/PDIF has a fixed level in this mode");
		return true;
	}
	if (!ready || sys.shutting_down)
		return false;
	pct = clamp_pct(pct);
	volume_fade_set(-1);
	if (av.active && !av.verified) {
		abs_target = pct;
		abs_ramp = false;
	} else {
		bool show = volume_ramp_cancel();

		if (!volume_apply_level(pct, "user")) {
			volume_route_abort();
			return false;
		}
		if (sys.mode == MODE_BTRX && bt_abs_ready())
			abs_send(to_avrcp(sys.volume));
		if (show)
			volume_switch_toast();
	}
	if (!unplugged())
		remember(pct);
	return true;
}

bool volume_step(int delta)
{
	return volume_set(sys.volume + CLAMP(delta, -100, 100));
}

bool volume_temporary(int pct)
{
	if (pct < 0) {
		if (!volume_fading())
			return true;
		volume_fade_set(-1);
		if (!ready || spdif_fixed() || sys.shutting_down)
			return false;
		if (av.active && !av.verified) {
			abs_target = unplugged() ? 0 : sleep_restore;
			return true;
		}
		volume_ramp_start(unplugged() ? 0 : sleep_restore, false, !volume_spdif());
		return ready;
	}
	if (!ready || spdif_fixed() || volume_spdif())
		return false;
	bool show = volume_ramp_cancel();

	if (!volume_fading())
		sleep_restore = av.active && !av.verified ? abs_target : sys.volume;
	volume_fade_set(clamp_pct(pct));
	if (av.active && !av.verified) {
		abs_target = volume_fade_limit(abs_target);
		return true;
	}
	if (!volume_apply_level(volume_fade_limit(sys.volume), "temporary")) {
		volume_route_abort();
		return false;
	}
	if (show)
		volume_switch_toast();
	return true;
}

void volume_fade(int gain)
{
	if (gain >= 100)
		volume_temporary(-1);
	else
		volume_temporary((sys.volume * gain + 50) / 100);
}
