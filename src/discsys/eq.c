#include "discsys.h"

#include <disc/eq.h>
#include <disc/kv.h>
#include <disc/paths.h>
#include <disc/settings.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>
#include <unistd.h>

#define SAVE_DELAY_MS 2000
#define TEXT_MAX 8192
#define BT_PREFIX "eq.btname."

static const char *const outputs[] = { "dac", "spdif", "bt", "usb" };
static const char *const keys[] = { "eq.jack35", "eq.jack44", "eq.spdif", "eq.bt", "eq.usb" };
static char *written[G_N_ELEMENTS(outputs)];
static char written_names[G_N_ELEMENTS(outputs)][EQ_NAME_MAX];
static char written_fx[64];

static struct eq_preset dirty;
static char dirty_name[EQ_NAME_MAX];
static guint save_src;

/* Snapshot the live baseline. The normal output file, balance and mixer
 * remain the source of truth when the separate audition lease ends. */
static struct {
	gint64 expires;
	int song, jack, balance, volume;
	struct eq_preset base;
	double preamp;
	bool has_eq;
} quiz;

static bool quiz_remove(void)
{
	if (!unlink(disc_run_path(EQ_QUIZ_FILE)) || errno == ENOENT)
		return true;
	logmsg(LOG_ERR, "eq: cannot remove quiz preview: %m");
	return false;
}

void eq_quiz_cancel(void)
{
	if (!quiz.expires)
		return;
	quiz.expires = 0;
	quiz_remove();
	ev_send("!quiz status=ended\n");
}

static bool quiz_playing(void)
{
	return mpdc_connected() && sys.play == PS_PLAY && sys.song_id >= 0;
}

static bool quiz_output(void)
{
	return sys.mode == MODE_PLAYER && sys.output == OUT_DAC && sys.outputs_enabled == 1 &&
	       !set_get_bool("audio.spdif") && !sys.locked && sys.screen != SCR_OFF && !sys.shutting_down;
}

void eq_quiz_tick(void)
{
	if (quiz.expires && (now_ms() >= quiz.expires || !quiz_playing() || !quiz_output() ||
			     quiz.song != sys.song_id || quiz.jack != sys.jack || quiz.volume != sys.volume ||
			     quiz.balance != set_get_int("audio.balance")))
		eq_quiz_cancel();
}

static void bt_key(char *key, size_t len)
{
	size_t n = snprintf(key, len, BT_PREFIX);

	for (const unsigned char *p = (const unsigned char *)sys.bt_name; *p && n + 4 < len; p++)
		n += *p <= ' ' || *p == '=' || *p == '%' || *p == 0x7f ? (size_t)snprintf(key + n, len - n, "%%%02X", *p)
								      : (size_t)snprintf(key + n, len - n, "%c", *p);
}

static bool bt_device_active(void)
{
	return set_get_bool("eq.bt_per_device") && sys.bt_name[0];
}

static const char *bt_device_id(void)
{
	char key[256];

	if (!bt_device_active())
		return NULL;
	bt_key(key, sizeof(key));
	return state_get_str(key);
}

static const char *resolve(const char *out)
{
	const char *dev = !strcmp(out, "bt") ? bt_device_id() : NULL;
	char key[16];

	if (dev)
		return dev;
	if (!strcmp(out, "dac"))
		return set_get(sys.jack == 44 ? "eq.jack44" : "eq.jack35");
	snprintf(key, sizeof(key), "eq.%s", out);
	return set_get(key);
}

static bool is_dirty(const char *id)
{
	return save_src && !strncmp(id, "my:", 3) && !strcmp(id + 3, dirty_name);
}

static int load(const char *id, struct eq_preset *p)
{
	if (is_dirty(id)) {
		*p = dirty;
		return 0;
	}
	return eq_store_load(id, p);
}

static bool apply_output(size_t i)
{
	const char *id = resolve(outputs[i]);
	char file[16], text[4096] = "";
	struct eq_preset p;
	bool loaded = id && id[0] && !load(id, &p);

	if (loaded && eq_format(&p, text, sizeof(text)) < 0)
		return false;
	if (!written[i] || strcmp(written[i], text)) {
		snprintf(file, sizeof(file), "eq.%s", outputs[i]);
		if (eq_write_atomic(disc_run_path(file), text)) {
			logmsg(LOG_ERR, "eq: writing %s failed", file);
			return false;
		}
		free(written[i]);
		written[i] = strdup(text);
	}
	written_names[i][0] = 0;
	if (loaded)
		eq_id_name(id, written_names[i], sizeof(written_names[i]));
	return true;
}

static size_t active_output(void)
{
	return sys.output == OUT_USB ? 3 : sys.output == OUT_BT ? 2 : volume_spdif() ? 1 : 0;
}

bool eq_apply_active(void)
{
	return apply_output(active_output());
}

const char *eq_active_name(void)
{
	return written_names[active_output()];
}

static const char *quiz_begin(const char *line)
{
	const char *id = resolve("dac");
	struct eq_filter filters[EQ_MAX_FILTERS];
	int n;

	if (!quiz_playing() || kv_get_int(line, "song", -1) != sys.song_id)
		return "track";
	if (!quiz_output())
		return "output";
	eq_preset_init(&quiz.base);
	if (id && id[0] && load(id, &quiz.base)) {
		/* Missing profiles already resolve to flat in eq_apply. */
		eq_preset_init(&quiz.base);
	}
	n = eq_flatten(&quiz.base, true, true, filters);
	quiz.has_eq = n > 0;
	quiz.preamp = fmin(eq_preamp_db(&quiz.base), eq_auto_preamp(filters, n));
	if (kv_get_int(line, "ab", 0) && !quiz.has_eq)
		return "profile";
	/* The preset format cannot represent more attenuation safely. */
	if (quiz.preamp < EQ_PREAMP_MIN)
		return "headroom";
	quiz.jack = sys.jack;
	quiz.song = sys.song_id;
	quiz.balance = set_get_int("audio.balance");
	quiz.volume = sys.volume;
	quiz.expires = now_ms() + EQ_QUIZ_LEASE_MS;
	return "ok";
}

static bool quiz_preview(const char *line)
{
	char kind[16], text[EQ_QUIZ_BUFFER];
	long gain = kv_get_int(line, "gain", 0), band = kv_get_int(line, "band", -1);
	static const unsigned bands[] = { 125, 1000, 8000 };
	struct eq_preset p;
	double preamp = quiz.preamp;
	int left = 0, right = 0, header;

	if (!kv_get(line, "kind", kind, sizeof(kind)))
		return false;
	eq_preset_init(&p);
	if (!strcmp(kind, "active") || !strcmp(kind, "center") || !strcmp(kind, "tilt")) {
		p = quiz.base;
		if (!strcmp(kind, "active") && !quiz.has_eq)
			return false;
		if (!strcmp(kind, "tilt")) {
			if (gain != 300 && gain != -300 && gain != 150 && gain != -150 && gain != 75 && gain != -75)
				return false;
			left = gain > 0 ? (int)gain : 0;
			right = gain < 0 ? (int)-gain : 0;
		}
	} else if (!strcmp(kind, "boost") || !strcmp(kind, "reference")) {
		if ((gain != 600 && gain != -600 && gain != 300 && gain != -300 && gain != 150 && gain != -150) ||
		    band < 0 || band >= (long)G_N_ELEMENTS(bands))
			return false;
		/* Both clips use the same preamp so level is not the answer. */
		preamp -= fabs(gain / 100.0) + 1;
		if (!strcmp(kind, "boost")) {
			p.nparam = 1;
			p.param[0] = (struct eq_filter){ .type = EQ_PK, .on = true, .fc = bands[band],
							.gain = gain / 100.0, .q = 1.0 };
		}
	} else if (strcmp(kind, "flat")) {
		return false;
	}
	if (preamp < EQ_PREAMP_MIN)
		return false;
	p.auto_preamp = false;
	p.preamp = preamp;
	quiz.expires = now_ms() + EQ_QUIZ_LEASE_MS;
	header = snprintf(text, sizeof(text), EQ_QUIZ_HEADER "%lld %d %d\n", (long long)quiz.expires, left, right);
	return header > 0 && header < (int)sizeof(text) &&
	       eq_format(&p, text + header, sizeof(text) - header) >= 0 &&
	       !eq_write_atomic(disc_run_path(EQ_QUIZ_FILE), text);
}

const char *eq_quiz_command(const char *verb, const char *line)
{
	if (!strcmp(verb, "clear")) {
		quiz.expires = 0;
		return quiz_remove() ? "ok" : "error";
	}
	eq_quiz_tick();
	if (!strcmp(verb, "begin")) {
		quiz.expires = 0;
		if (!quiz_remove())
			return "error";
		return quiz_begin(line);
	}
	if (!quiz.expires)
		return "ended";
	if (!strcmp(verb, "play") && quiz_preview(line))
		return "ok";
	if (!strcmp(verb, "neutral") && quiz_remove()) {
		quiz.expires = now_ms() + EQ_QUIZ_LEASE_MS;
		return "ok";
	}
	quiz.expires = 0;
	quiz_remove();
	return "error";
}

void eq_apply(void)
{
	eq_quiz_cancel();
	for (size_t i = 0; i < G_N_ELEMENTS(outputs); i++)
		apply_output(i);
}

static void announce(void)
{
	ev_send("!eq\n");
}

static gboolean save_now(gpointer data)
{
	(void)data;
	save_src = 0;
	if (eq_store_save(dirty_name, &dirty))
		logmsg(LOG_ERR, "eq: saving preset %s failed", dirty_name);
	return G_SOURCE_REMOVE;
}

void eq_flush(void)
{
	if (save_src) {
		g_source_remove(save_src);
		save_now(NULL);
	}
}

void eq_bt_changed(void)
{
	eq_apply();
	announce();
}

static bool exists(const char *name)
{
	char id[EQ_NAME_MAX + 4];
	struct eq_preset p;

	snprintf(id, sizeof(id), "my:%s", name);
	return is_dirty(id) || !eq_store_load(id, &p);
}

static void reassign(const char *old_id, const char *new_id)
{
	for (int i = 0; i < (int)G_N_ELEMENTS(keys); i++)
		if (!strcmp(set_get(keys[i]), old_id))
			cfg_set(keys[i], new_id ? new_id : "");
	state_rewrite(BT_PREFIX, old_id, new_id);
}

static int put(const char *line, char *e, size_t elen)
{
	char name[EQ_NAME_MAX], *text = malloc(TEXT_MAX);
	struct eq_preset p;
	bool fresh;

	if (!text)
		return -1;
	if (!kv_get(line, "name", name, sizeof(name)) || !eq_name_valid(name)) {
		snprintf(e, elen, "invalid preset name");
		free(text);
		return -1;
	}
	if (!kv_get(line, "text", text, TEXT_MAX)) {
		snprintf(e, elen, "missing preset");
		free(text);
		return -1;
	}
	eq_parse(text, &p);
	free(text);
	if (save_src && strcmp(dirty_name, name))
		eq_flush();
	fresh = !exists(name);
	snprintf(dirty_name, sizeof(dirty_name), "%s", name);
	dirty = p;
	if (save_src)
		g_source_remove(save_src);
	save_src = g_timeout_add(SAVE_DELAY_MS, save_now, NULL);
	if (fresh)
		eq_flush();
	eq_apply();
	if (fresh)
		announce();
	return 0;
}

static int del(const char *line, char *e, size_t elen)
{
	char name[EQ_NAME_MAX], id[EQ_NAME_MAX + 4];

	if (!kv_get(line, "name", name, sizeof(name)) || !exists(name)) {
		snprintf(e, elen, "no such preset");
		return -1;
	}
	if (save_src && !strcmp(dirty_name, name)) {
		g_source_remove(save_src);
		save_src = 0;
	}
	if (eq_store_delete(name)) {
		snprintf(e, elen, "cannot delete");
		return -1;
	}
	snprintf(id, sizeof(id), "my:%s", name);
	reassign(id, NULL);
	eq_apply();
	announce();
	return 0;
}

static int rename_preset(const char *line, char *e, size_t elen)
{
	char from[EQ_NAME_MAX], to[EQ_NAME_MAX], old_id[EQ_NAME_MAX + 4], new_id[EQ_NAME_MAX + 4];
	struct eq_preset p;

	if (!kv_get(line, "name", from, sizeof(from)) || !kv_get(line, "to", to, sizeof(to)) || !eq_name_valid(to)) {
		snprintf(e, elen, "invalid preset name");
		return -1;
	}
	if (exists(to)) {
		snprintf(e, elen, "a preset with this name exists");
		return -1;
	}
	eq_flush();
	snprintf(old_id, sizeof(old_id), "my:%s", from);
	snprintf(new_id, sizeof(new_id), "my:%s", to);
	if (eq_store_load(old_id, &p) || eq_store_save(to, &p) || eq_store_delete(from)) {
		snprintf(e, elen, "cannot rename");
		return -1;
	}
	reassign(old_id, new_id);
	eq_apply();
	announce();
	return 0;
}

static int btdev(const char *line, char *e, size_t elen)
{
	char key[256], id[EQ_ID_MAX];

	if (!bt_device_active()) {
		snprintf(e, elen, "no Bluetooth headphones");
		return -1;
	}
	bt_key(key, sizeof(key));
	if (kv_get_int(line, "clear", 0))
		state_del(key);
	else if (kv_get(line, "id", id, sizeof(id)))
		state_set_str(key, id);
	else {
		snprintf(e, elen, "missing id");
		return -1;
	}
	eq_apply();
	announce();
	return 0;
}

static const char *active_output_name(void)
{
	if (sys.output == OUT_BT)
		return "bt";
	if (sys.output == OUT_USB)
		return "usb";
	return set_get_bool("audio.spdif") ? "spdif" : "dac";
}

static int select_active(const char *line, char *e, size_t elen)
{
	char id[EQ_ID_MAX] = "";
	const char *out_name = active_output_name();

	if (!kv_get(line, "id", id, sizeof(id))) {
		snprintf(e, elen, "missing id");
		return -1;
	}
	if (id[0] && (strncmp(id, "my:", 3) || !eq_name_valid(id + 3) || !exists(id + 3))) {
		snprintf(e, elen, "invalid preset");
		return -1;
	}
	if (!strcmp(out_name, "bt") && bt_device_active()) {
		char key[256];
		bt_key(key, sizeof(key));
		state_set_str(key, id);
		eq_apply();
		announce();
		return 0;
	}
	const char *key = !strcmp(out_name, "dac") ? (sys.jack == 44 ? "eq.jack44" : "eq.jack35")
			: !strcmp(out_name, "spdif") ? "eq.spdif"
			: !strcmp(out_name, "usb") ? "eq.usb" : "eq.bt";
	if (cfg_set(key, id)) {
		snprintf(e, elen, "cannot select preset");
		return -1;
	}
	announce();
	return 0;
}

int eq_command(const char *verb, const char *line, struct kvbuf *out, char *e, size_t elen)
{
	if (!strcmp(verb, "status")) {
		const char *dev = bt_device_id();
		kv_raw(out, "=eq");
		kv_str(out, "btname", bt_device_active() ? sys.bt_name : "");
		kv_int(out, "btset", dev != NULL);
		kv_str(out, "btdev", dev ? dev : "");
		kv_end(out);
		return 0;
	}
	if (!strcmp(verb, "active")) {
		const char *out_name = active_output_name();
		const char *id = resolve(out_name);
		kv_raw(out, "=eq");
		kv_str(out, "output", out_name);
		kv_str(out, "id", id ? id : "");
		kv_end(out);
		return 0;
	}
	if (!strcmp(verb, "select"))
		return select_active(line, e, elen);
	if (!strcmp(verb, "put"))
		return put(line, e, elen);
	if (!strcmp(verb, "delete"))
		return del(line, e, elen);
	if (!strcmp(verb, "rename"))
		return rename_preset(line, e, elen);
	if (!strcmp(verb, "btdev"))
		return btdev(line, e, elen);
	snprintf(e, elen, "unknown eq command");
	return -1;
}

void eq_fx_apply(void)
{
	char text[64];
	int cf = set_get_enum("audio.crossfeed");
	int nm = set_get_enum("audio.night_mode");

	if (cf < 0)
		cf = 0;
	if (nm < 0)
		nm = 0;
	snprintf(text, sizeof(text), "crossfeed=%d\nnight_mode=%d\n", cf, nm);
	if (!strcmp(written_fx, text))
		return;
	if (eq_write_atomic(disc_run_path("fx"), text)) {
		logmsg(LOG_ERR, "eq: writing fx failed");
		return;
	}
	snprintf(written_fx, sizeof(written_fx), "%s", text);
}

void eq_init(void)
{
	quiz_remove();
	eq_apply();
	eq_fx_apply();
}
