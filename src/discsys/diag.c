/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Read-only diagnostics collector and secret-free bug report exporter.
 *
 * Privacy & safety invariants:
 *   - Allowlist only safe telemetry (version, kernel, uptime, memory, RSS,
 *     statvfs storage, read-only battery/thermal, service up/down, redacted warnings).
 *   - Never read or emit Wi-Fi PSKs/SSIDs, MPD/SSH passwords, authorized_keys,
 *     scrobble.conf, tokens, PINs, MAC addresses (mtd6), raw settings, or SD
 *     music directory listings / song filenames.
 *   - Never write sysfs, touch mtd0..mtd7, touch /dev/cs43131*, or invoke a shell.
 */
#include "discsys.h"

#include <disc/cardio.h>
#include <disc/conn.h>
#include <disc/paths.h>
#include <disc/release.h>
#include <disc/settings.h>

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#define DIAG_WARN_CAP          24
#define DIAG_WARN_LEN          192
#define DIAG_MAX_REPORT_BYTES  (64 * 1024)
#define DIAG_MIN_FREE_BYTES    (256 * 1024ULL)
#define DIAG_SYSLOG_TAIL_BYTES (32 * 1024)

struct diag_warn_ring {
	char lines[DIAG_WARN_CAP][DIAG_WARN_LEN];
	unsigned head;
	unsigned count;
};

static struct diag_warn_ring warn_ring;

static bool is_hex_char(char c)
{
	return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

/* Match XX:XX:XX:XX:XX:XX or XX-XX-XX-XX-XX-XX MAC address at p. */
static bool match_mac(const char *p, size_t *consumed)
{
	char sep;

	if (!is_hex_char(p[0]) || !is_hex_char(p[1]))
		return false;
	sep = p[2];
	if (sep != ':' && sep != '-')
		return false;
	for (int i = 1; i < 6; i++) {
		const char *q = p + i * 3;
		if (!is_hex_char(q[0]) || !is_hex_char(q[1]))
			return false;
		if (i < 5 && q[2] != sep)
			return false;
	}
	if (is_hex_char(p[17]) || p[17] == sep)
		return false;
	*consumed = 17;
	return true;
}

static bool is_key_boundary(char c)
{
	return c == '\0' || (!isalnum((unsigned char)c) && c != '_');
}

static bool match_secret_kv(const char *in, size_t pos, size_t *skip_len)
{
	static const char *const keys[] = {
		"authorized_keys", "wpa_psk", "apssid", "rtpssid", "password", "passwd",
		"api_key", "apikey", "scrobble", "secret", "bearer", "token",
		"ssid", "pass", "psk", "auth", "pin", "key"
	};

	if (pos > 0 && !is_key_boundary(in[pos - 1]))
		return false;

	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
		size_t klen = strlen(keys[i]);
		if (strncasecmp(in + pos, keys[i], klen) != 0)
			continue;
		const char *p = in + pos + klen;
		while (*p == ' ' || *p == '\t')
			p++;
		if (*p == '=' || *p == ':') {
			p++;
			while (*p == ' ' || *p == '\t')
				p++;
			if (*p == '"' || *p == '\'') {
				char q = *p++;
				while (*p && *p != q)
					p++;
				if (*p == q)
					p++;
			} else {
				while (*p && !isspace((unsigned char)*p) && *p != ',' && *p != ';')
					p++;
			}
			*skip_len = (size_t)(p - (in + pos));
			return true;
		}
		if (!strcasecmp(keys[i], "bearer") && (*p == ' ' || *p == '\t' || in[pos + klen] == ' ')) {
			p = in + pos + klen;
			while (*p == ' ' || *p == '\t')
				p++;
			while (*p && !isspace((unsigned char)*p) && *p != ',' && *p != ';')
				p++;
			*skip_len = (size_t)(p - (in + pos));
			return true;
		}
	}
	return false;
}

static size_t append_lit(char *out, size_t out_sz, size_t o, const char *lit)
{
	size_t n = strlen(lit);

	if (o + 1 >= out_sz)
		return o;
	if (n > out_sz - 1 - o)
		n = out_sz - 1 - o;
	memcpy(out + o, lit, n);
	return o + n;
}

/*
 * Strict redaction filter for warning/log lines:
 *   - Masks MAC addresses -> [MAC]
 *   - Masks secret/PII key=value pairs (psk, pass, ssid, token, pin, key, etc.)
 *   - Masks URL userinfo (scheme://user:pass@host) -> scheme://[REDACTED]@host
 *   - Masks SD card music paths (/media/sd/<non-.discfw>) -> <sd>/[PATH]
 *   - Normalizes control characters to space
 */
static void diag_redact_line(const char *in, char *out, size_t out_sz)
{
	const char *sd_root = disc_music_root();
	size_t sd_len = strlen(sd_root);
	size_t o = 0;

	if (!out || out_sz == 0)
		return;
	if (!in) {
		out[0] = '\0';
		return;
	}

	for (size_t i = 0; in[i] && o + 1 < out_sz; ) {
		size_t skip = 0;

		if (match_mac(in + i, &skip)) {
			o = append_lit(out, out_sz, o, "[MAC]");
			i += skip;
			continue;
		}
		if (match_secret_kv(in, i, &skip)) {
			/* Preserve the key name up to '=' or ':' if present, redact value. */
			const char *p = in + i;
			const char *sep = p;
			while (sep < p + skip && *sep != '=' && *sep != ':' && *sep != ' ')
				sep++;
			size_t klen = (size_t)(sep - p);
			if (klen > 0 && o + klen + 1 < out_sz) {
				memcpy(out + o, p, klen);
				o += klen;
				out[o++] = (*sep == ':' || *sep == '=') ? *sep : ' ';
			}
			o = append_lit(out, out_sz, o, "[REDACTED]");
			i += skip;
			continue;
		}
		if (!strncmp(in + i, "://", 3)) {
			const char *after = in + i + 3;
			const char *at = after;
			while (*at && *at != '@' && *at != '/' && !isspace((unsigned char)*at))
				at++;
			o = append_lit(out, out_sz, o, "://");
			if (*at == '@') {
				o = append_lit(out, out_sz, o, "[REDACTED]@");
				i = (size_t)(at + 1 - in);
			} else {
				i += 3;
			}
			continue;
		}
		if (sd_len > 1 && !strncmp(in + i, sd_root, sd_len) &&
		    (in[i + sd_len] == '/' || in[i + sd_len] == '\0')) {
			const char *rest = in + i + sd_len;
			if (strncmp(rest, "/.discfw", 8) != 0) {
				o = append_lit(out, out_sz, o, "<sd>/[PATH]");
				while (*rest && !isspace((unsigned char)*rest))
					rest++;
				i = (size_t)(rest - in);
				continue;
			}
		}

		unsigned char ch = (unsigned char)in[i++];
		out[o++] = (ch < 0x20 || ch == 0x7f) ? ' ' : (char)ch;
	}
	out[o] = '\0';
}

void diag_log_record(int prio, const char *msg)
{
	char redacted[DIAG_WARN_LEN];

	if (prio > LOG_WARNING || !msg || !*msg)
		return;
	diag_redact_line(msg, redacted, sizeof(redacted));
	snprintf(warn_ring.lines[warn_ring.head], DIAG_WARN_LEN, "%s", redacted);
	warn_ring.head = (warn_ring.head + 1) % DIAG_WARN_CAP;
	if (warn_ring.count < DIAG_WARN_CAP)
		warn_ring.count++;
}

struct diag_snapshot {
	char version[96];
	char kernel[64];
	long uptime_s;
	char mode[24];

	bool mem_ok;
	unsigned long mem_total_kb;
	unsigned long mem_avail_kb;
	unsigned long mem_free_kb;
	unsigned long high_atomic_kb;
	unsigned long usable_kb;

	long rss_mpd_kb;
	long rss_discd_kb;
	long rss_discsys_kb;
	long rss_discui_kb;

	bool data_ok;
	unsigned long long data_free;
	unsigned long long data_total;

	bool sd_mounted;
	bool sd_ok;
	unsigned long long sd_free;
	unsigned long long sd_total;

	bool bat_valid;
	int bat_cap;
	int bat_mv;
	int bat_ma;
	int bat_temp;
	char bat_state[16];
	char bat_vbus[16];
	char bat_stage[16];
	bool powered;
	char profile[24];

	bool mpd_up;
	bool discd_up;
	bool discsys_up;
	bool discui_up;
	bool wifi_up;
	bool bt_enabled;
	bool bt_connected;

	char warns[DIAG_WARN_CAP][DIAG_WARN_LEN];
	int warn_count;
};

static void read_version(char *out, size_t len)
{
	const char *env = getenv("DISC_RELEASE");
	const char *path = (env && *env) ? env : "/etc/discfw-release";
	struct disc_build b;
	FILE *f;
	char line[128] = "";

	if (release_read(path, &b)) {
		release_label(&b, out, len);
		return;
	}
	if ((f = fopen(path, "r"))) {
		if (fgets(line, sizeof(line), f))
			line[strcspn(line, "\r\n")] = '\0';
		fclose(f);
	}
	snprintf(out, len, "%s", line[0] ? line : "unknown");
}

static bool is_all_digits(const char *s)
{
	if (!s || !*s)
		return false;
	for (; *s; s++)
		if (!isdigit((unsigned char)*s))
			return false;
	return true;
}

static void read_proc_rss(struct diag_snapshot *s)
{
	DIR *d = opendir("/proc");
	struct dirent *de;

	s->rss_mpd_kb = -1;
	s->rss_discd_kb = -1;
	s->rss_discsys_kb = -1;
	s->rss_discui_kb = -1;
	if (!d)
		return;

	while ((de = readdir(d)) != NULL) {
		char path[128], comm[32] = "", line[128];
		long *target = NULL;
		FILE *f;

		if (!is_all_digits(de->d_name))
			continue;
		snprintf(path, sizeof(path), "/proc/%s/comm", de->d_name);
		f = fopen(path, "r");
		if (!f)
			continue;
		if (fgets(comm, sizeof(comm), f))
			comm[strcspn(comm, "\r\n")] = '\0';
		fclose(f);

		if (!strcmp(comm, "mpd"))
			target = &s->rss_mpd_kb;
		else if (!strcmp(comm, "discd"))
			target = &s->rss_discd_kb;
		else if (!strcmp(comm, "discsys"))
			target = &s->rss_discsys_kb;
		else if (!strcmp(comm, "discui"))
			target = &s->rss_discui_kb;
		else
			continue;

		snprintf(path, sizeof(path), "/proc/%s/status", de->d_name);
		f = fopen(path, "r");
		if (!f)
			continue;
		while (fgets(line, sizeof(line), f)) {
			unsigned long rss = 0;
			if (sscanf(line, "VmRSS: %lu kB", &rss) == 1) {
				*target = (long)rss;
				break;
			}
		}
		fclose(f);
	}
	closedir(d);
}

static void read_mem(struct diag_snapshot *s)
{
	FILE *f = fopen("/proc/meminfo", "r");
	char line[256];
	bool has_avail = false;
	unsigned long buffers = 0, cached = 0;

	if (f) {
		s->mem_ok = true;
		while (fgets(line, sizeof(line), f)) {
			unsigned long v = 0;
			if (sscanf(line, "MemTotal: %lu kB", &v) == 1)
				s->mem_total_kb = v;
			else if (sscanf(line, "MemFree: %lu kB", &v) == 1)
				s->mem_free_kb = v;
			else if (sscanf(line, "MemAvailable: %lu kB", &v) == 1) {
				s->mem_avail_kb = v;
				has_avail = true;
			} else if (sscanf(line, "Buffers: %lu kB", &v) == 1)
				buffers = v;
			else if (sscanf(line, "Cached: %lu kB", &v) == 1)
				cached = v;
		}
		fclose(f);
		if (!has_avail)
			s->mem_avail_kb = s->mem_free_kb + buffers + cached;
	}

	f = fopen("/proc/pagetypeinfo", "r");
	if (f) {
		long page_sz = sysconf(_SC_PAGESIZE);
		unsigned long long page_bytes = page_sz > 0 ? (unsigned long long)page_sz : 4096ULL;
		unsigned long long total_pages = 0;

		while (fgets(line, sizeof(line), f)) {
			const char *p = strstr(line, "HighAtomic");
			if (!p)
				continue;
			p += 10;
			unsigned order = 0;
			while (*p && order < 20) {
				while (*p == ' ' || *p == '\t')
					p++;
				if (!*p || *p == '\n' || *p == '\r')
					break;
				char *end = NULL;
				unsigned long cnt = strtoul(p, &end, 10);
				if (end == p)
					break;
				total_pages += (unsigned long long)cnt * (1ULL << order);
				order++;
				p = end;
			}
		}
		fclose(f);
		s->high_atomic_kb = (unsigned long)((total_pages * page_bytes) / 1024ULL);
	}

	if (s->mem_ok) {
		s->usable_kb = s->mem_avail_kb > s->high_atomic_kb
			? s->mem_avail_kb - s->high_atomic_kb
			: 0;
	}
}

static void collect_warnings(struct diag_snapshot *s)
{
	unsigned n = warn_ring.count;
	unsigned start = (warn_ring.head + DIAG_WARN_CAP - n) % DIAG_WARN_CAP;

	s->warn_count = 0;
	for (unsigned i = 0; i < n && s->warn_count < DIAG_WARN_CAP; i++) {
		unsigned idx = (start + i) % DIAG_WARN_CAP;
		diag_redact_line(warn_ring.lines[idx],
				 s->warns[s->warn_count],
				 sizeof(s->warns[0]));
		s->warn_count++;
	}

	if (s->warn_count == 0) {
		FILE *f = fopen("/var/log/messages", "r");
		if (f) {
			if (fseek(f, 0, SEEK_END) == 0) {
				long sz = ftell(f);
				long off = sz > DIAG_SYSLOG_TAIL_BYTES ? sz - DIAG_SYSLOG_TAIL_BYTES : 0;
				if (fseek(f, off, SEEK_SET) == 0) {
					char line[256];
					if (off > 0)
						(void)fgets(line, sizeof(line), f);
					while (fgets(line, sizeof(line), f)) {
						if (!(strstr(line, "discsys") || strstr(line, "discd") ||
						      strstr(line, "discui") || strstr(line, "mpd")))
							continue;
						if (!(strcasestr(line, "warn") || strcasestr(line, "err") ||
						      strcasestr(line, "fail") || strcasestr(line, "oom")))
							continue;
						if (s->warn_count < DIAG_WARN_CAP) {
							diag_redact_line(line, s->warns[s->warn_count],
									 sizeof(s->warns[0]));
							s->warn_count++;
						}
					}
				}
			}
			fclose(f);
		}
	}
}

static void diag_collect(struct diag_snapshot *s, char *outcome, size_t outcome_len)
{
	struct utsname u;
	struct sysinfo si = { 0 };
	struct statvfs vs;
	char ssid[64] = "", ip[20] = "";
	bool partial = false;

	memset(s, 0, sizeof(*s));
	read_version(s->version, sizeof(s->version));
	if (uname(&u) == 0)
		snprintf(s->kernel, sizeof(s->kernel), "%s", u.release);
	else {
		snprintf(s->kernel, sizeof(s->kernel), "unknown");
		partial = true;
	}
	if (sysinfo(&si) == 0)
		s->uptime_s = si.uptime;
	else
		partial = true;
	snprintf(s->mode, sizeof(s->mode), "%s", mode_name());

	read_mem(s);
	if (!s->mem_ok)
		partial = true;
	read_proc_rss(s);

	if (statvfs(disc_data_path("."), &vs) == 0 && vs.f_blocks > 0) {
		s->data_ok = true;
		s->data_free = (unsigned long long)vs.f_bavail * vs.f_frsize;
		s->data_total = (unsigned long long)vs.f_blocks * vs.f_frsize;
	} else {
		partial = true;
	}

	s->sd_mounted = library_mounted();
	if (s->sd_mounted && statvfs(disc_music_root(), &vs) == 0 && vs.f_blocks > 0) {
		s->sd_ok = true;
		s->sd_free = (unsigned long long)vs.f_bavail * vs.f_frsize;
		s->sd_total = (unsigned long long)vs.f_blocks * vs.f_frsize;
	} else if (s->sd_mounted) {
		partial = true;
	}

	s->bat_valid = sys.bat.valid;
	if (s->bat_valid) {
		s->bat_cap = sys.bat.cap;
		s->bat_mv = sys.bat.mv;
		s->bat_ma = sys.bat.ma;
		s->bat_temp = sys.bat.temp;
		snprintf(s->bat_state, sizeof(s->bat_state), "%s", sys.bat.state);
		snprintf(s->bat_vbus, sizeof(s->bat_vbus), "%s", sys.bat.vbus);
		snprintf(s->bat_stage, sizeof(s->bat_stage), "%s", sys.bat.stage);
	} else {
		partial = true;
	}
	s->powered = sys.powered;
	snprintf(s->profile, sizeof(s->profile), "%s", power_profile());

	s->mpd_up = mpdc_connected();
	s->discd_up = sys.fake_hw ? false : (s->rss_discd_kb >= 0 || access(DISCD_SOCK, F_OK) == 0);
	s->discsys_up = true;
	s->discui_up = server_ui_connected();

	wifi_link(ssid, sizeof(ssid), ip, sizeof(ip));
	s->wifi_up = ip[0] != '\0';
	/* Scrub immediately; never retain SSID or IP in diagnostics snapshot. */
	memset(ssid, 0, sizeof(ssid));
	memset(ip, 0, sizeof(ip));

	s->bt_enabled = set_get_bool("bt.enabled");
	s->bt_connected = sys.bt_dev[0] != '\0';

	collect_warnings(s);
	snprintf(outcome, outcome_len, "%s", partial ? "PARTIAL" : "DONE");
}

static void emit_snapshot(const struct diag_snapshot *s, struct kvbuf *out)
{
	kv_raw(out, "= fw");
	kv_str(out, "version", s->version);
	kv_str(out, "kernel", s->kernel);
	kv_int(out, "uptime_s", s->uptime_s);
	kv_str(out, "mode", s->mode);
	kv_end(out);

	kv_raw(out, "= mem");
	kv_int(out, "ok", s->mem_ok);
	kv_int(out, "total_kb", (long)s->mem_total_kb);
	kv_int(out, "avail_kb", (long)s->mem_avail_kb);
	kv_int(out, "free_kb", (long)s->mem_free_kb);
	kv_int(out, "high_atomic_kb", (long)s->high_atomic_kb);
	kv_int(out, "usable_kb", (long)s->usable_kb);
	kv_end(out);

	kv_raw(out, "= rss");
	kv_int(out, "mpd_kb", s->rss_mpd_kb);
	kv_int(out, "discd_kb", s->rss_discd_kb);
	kv_int(out, "discsys_kb", s->rss_discsys_kb);
	kv_int(out, "discui_kb", s->rss_discui_kb);
	kv_end(out);

	kv_raw(out, "= storage");
	kv_int(out, "data_ok", s->data_ok);
	kv_int(out, "data_free_kb", (long)(s->data_free / 1024ULL));
	kv_int(out, "data_total_kb", (long)(s->data_total / 1024ULL));
	kv_int(out, "sd_mounted", s->sd_mounted);
	kv_int(out, "sd_ok", s->sd_ok);
	kv_int(out, "sd_free_kb", (long)(s->sd_free / 1024ULL));
	kv_int(out, "sd_total_kb", (long)(s->sd_total / 1024ULL));
	kv_end(out);

	kv_raw(out, "= bat");
	kv_int(out, "valid", s->bat_valid);
	kv_int(out, "cap", s->bat_cap);
	kv_int(out, "mv", s->bat_mv);
	kv_int(out, "ma", s->bat_ma);
	kv_int(out, "temp", s->bat_temp);
	kv_str(out, "state", s->bat_state);
	kv_str(out, "vbus", s->bat_vbus);
	kv_str(out, "stage", s->bat_stage);
	kv_int(out, "powered", s->powered);
	kv_str(out, "profile", s->profile);
	kv_end(out);

	kv_raw(out, "= svc");
	kv_int(out, "mpd", s->mpd_up);
	kv_int(out, "discd", s->discd_up);
	kv_int(out, "discsys", s->discsys_up);
	kv_int(out, "discui", s->discui_up);
	kv_int(out, "wifi", s->wifi_up);
	kv_int(out, "bt_enabled", s->bt_enabled);
	kv_int(out, "bt_connected", s->bt_connected);
	kv_end(out);

	kv_raw(out, "= warn");
	kv_int(out, "count", s->warn_count);
	kv_end(out);
	for (int i = 0; i < s->warn_count; i++) {
		kv_raw(out, "= warn_line");
		kv_int(out, "idx", i);
		kv_str(out, "text", s->warns[i]);
		kv_end(out);
	}
}

struct report_buf {
	char *data;
	size_t len;
	size_t cap;
	bool truncated;
};

static void rb_printf(struct report_buf *rb, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

static void rb_printf(struct report_buf *rb, const char *fmt, ...)
{
	va_list ap;
	size_t rem;
	int n;

	if (rb->truncated || rb->len >= rb->cap) {
		rb->truncated = true;
		return;
	}
	rem = rb->cap - rb->len;
	va_start(ap, fmt);
	n = vsnprintf(rb->data + rb->len, rem, fmt, ap);
	va_end(ap);
	if (n < 0)
		return;
	if ((size_t)n >= rem) {
		rb->len = rb->cap - 1;
		rb->data[rb->len] = '\0';
		rb->truncated = true;
	} else {
		rb->len += (size_t)n;
	}
}

static void format_report(const struct diag_snapshot *s, const char *outcome, struct report_buf *rb)
{
	long d = s->uptime_s / 86400;
	long h = (s->uptime_s / 3600) % 24;
	long m = (s->uptime_s / 60) % 60;
	static const char trunc_note[] = "\n[truncated at 64 KiB cap]\n";

	rb_printf(rb, "Sorane Diagnostics Report (Secret-Free)\n");
	rb_printf(rb, "=======================================\n");
	rb_printf(rb, "outcome: %s\n", outcome);
	rb_printf(rb, "version: %s\n", s->version);
	rb_printf(rb, "kernel: %s\n", s->kernel);
	rb_printf(rb, "mode: %s\n", s->mode);
	rb_printf(rb, "uptime: %ldd %ldh %02ldm (%lds)\n\n", d, h, m, s->uptime_s);

	rb_printf(rb, "[Battery & Thermal]\n");
	if (s->bat_valid) {
		rb_printf(rb, "charge: %d%%\n", s->bat_cap);
		rb_printf(rb, "voltage_mv: %d\n", s->bat_mv);
		rb_printf(rb, "current_ma: %+d\n", s->bat_ma);
		rb_printf(rb, "temp_c: %.1f\n", s->bat_temp / 10.0);
		rb_printf(rb, "state: %s\n", s->bat_state[0] ? s->bat_state : "unknown");
		rb_printf(rb, "vbus: %s\n", s->bat_vbus[0] ? s->bat_vbus : "none");
		rb_printf(rb, "stage: %s\n", s->bat_stage[0] ? s->bat_stage : "none");
	} else {
		rb_printf(rb, "status: unavailable\n");
	}
	rb_printf(rb, "powered: %s\n", s->powered ? "yes" : "no");
	rb_printf(rb, "profile: %s\n\n", s->profile[0] ? s->profile : "unknown");

	rb_printf(rb, "[Memory]\n");
	if (s->mem_ok) {
		rb_printf(rb, "MemTotal_kB: %lu\n", s->mem_total_kb);
		rb_printf(rb, "MemAvailable_kB: %lu\n", s->mem_avail_kb);
		rb_printf(rb, "MemFree_kB: %lu\n", s->mem_free_kb);
		rb_printf(rb, "HighAtomic_kB: %lu\n", s->high_atomic_kb);
		rb_printf(rb, "Usable_kB: %lu\n", s->usable_kb);
	} else {
		rb_printf(rb, "status: unavailable\n");
	}
	rb_printf(rb, "rss_kb: mpd=%ld discd=%ld discsys=%ld discui=%ld\n\n",
		  s->rss_mpd_kb, s->rss_discd_kb, s->rss_discsys_kb, s->rss_discui_kb);

	rb_printf(rb, "[Storage]\n");
	if (s->data_ok)
		rb_printf(rb, "internal_data: %llu MiB free / %llu MiB total\n",
			  s->data_free >> 20, s->data_total >> 20);
	else
		rb_printf(rb, "internal_data: unavailable\n");
	if (!s->sd_mounted)
		rb_printf(rb, "sd_card: not mounted\n\n");
	else if (s->sd_ok)
		rb_printf(rb, "sd_card: %llu MiB free / %llu MiB total\n\n",
			  s->sd_free >> 20, s->sd_total >> 20);
	else
		rb_printf(rb, "sd_card: mounted (statvfs unavailable)\n\n");

	rb_printf(rb, "[Services]\n");
	rb_printf(rb, "mpd: %s\n", s->mpd_up ? "up" : "down");
	rb_printf(rb, "discd: %s\n", s->discd_up ? "up" : "down");
	rb_printf(rb, "discsys: %s\n", s->discsys_up ? "up" : "down");
	rb_printf(rb, "discui: %s\n", s->discui_up ? "up" : "down");
	rb_printf(rb, "wifi: %s\n", s->wifi_up ? "connected" : "disconnected");
	rb_printf(rb, "bluetooth: %s\n\n",
		  s->bt_connected ? "connected" : (s->bt_enabled ? "on" : "off"));

	rb_printf(rb, "[Recent Warnings (%d)]\n", s->warn_count);
	if (s->warn_count == 0) {
		rb_printf(rb, "(none)\n");
	} else {
		for (int i = 0; i < s->warn_count; i++) {
			char safe[DIAG_WARN_LEN];
			diag_redact_line(s->warns[i], safe, sizeof(safe));
			rb_printf(rb, "- %s\n", safe);
		}
	}

	if (rb->truncated && rb->cap > sizeof(trunc_note)) {
		size_t pos = rb->cap - sizeof(trunc_note);
		memcpy(rb->data + pos, trunc_note, sizeof(trunc_note));
		rb->len = rb->cap - 1;
	}
}

static int write_all_fd(int fd, const char *buf, size_t len)
{
	size_t off = 0;

	while (off < len) {
		ssize_t n = write(fd, buf + off, len - off);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		off += (size_t)n;
	}
	return 0;
}

static int export_report(const struct diag_snapshot *s, struct kvbuf *out,
			 char *outcome, size_t outcome_len, char *err, size_t errlen)
{
	const char *root = disc_music_root();
	struct statvfs vs;
	struct tm tm;
	time_t now = time(NULL);
	char ts[32], name[64], tmp_name[80];
	char *dir = NULL, *tmp_path = NULL, *final_path = NULL;
	char *buf = NULL;
	struct report_buf rb;
	bool remounted;
	int fd = -1, dfd = -1, save_err = 0;

	if (!s->sd_mounted) {
		snprintf(outcome, outcome_len, "UNAVAILABLE");
		snprintf(err, errlen, "SD card not mounted");
		return -1;
	}

	buf = malloc(DIAG_MAX_REPORT_BYTES);
	if (!buf) {
		snprintf(outcome, outcome_len, "FAILED");
		snprintf(err, errlen, "Out of memory");
		return -1;
	}
	rb.data = buf;
	rb.len = 0;
	rb.cap = DIAG_MAX_REPORT_BYTES;
	rb.truncated = false;
	format_report(s, outcome, &rb);

	errno = 0;
	remounted = disc_card_writable();
	if (!remounted && errno) {
		save_err = errno;
		snprintf(outcome, outcome_len, "FAILED");
		snprintf(err, errlen, "SD card not writable: %s", strerror(save_err));
		free(buf);
		return -1;
	}

	if (statvfs(root, &vs) != 0 ||
	    (unsigned long long)vs.f_bavail * vs.f_frsize < DIAG_MIN_FREE_BYTES) {
		disc_card_restore(remounted);
		snprintf(outcome, outcome_len, "FAILED");
		snprintf(err, errlen, "Insufficient free space on SD card");
		free(buf);
		return -1;
	}

	if (localtime_r(&now, &tm) && tm.tm_year + 1900 >= 2024)
		strftime(ts, sizeof(ts), "%Y%m%d-%H%M%S", &tm);
	else
		snprintf(ts, sizeof(ts), "boot-%ld", s->uptime_s);

	snprintf(name, sizeof(name), "sorane-diag-%s.txt", ts);
	snprintf(tmp_name, sizeof(tmp_name), ".%s.tmp", name);

	dir = g_build_filename(root, ".discfw", "diag", NULL);
	if (g_mkdir_with_parents(dir, 0755) != 0) {
		save_err = errno;
		snprintf(outcome, outcome_len, "FAILED");
		snprintf(err, errlen, "mkdir %s: %s", dir, strerror(save_err));
		goto fail;
	}

	tmp_path = g_build_filename(dir, tmp_name, NULL);
	final_path = g_build_filename(dir, name, NULL);

	fd = open(tmp_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (fd < 0) {
		save_err = errno;
		snprintf(outcome, outcome_len, "FAILED");
		snprintf(err, errlen, "open %s: %s", tmp_name, strerror(save_err));
		goto fail;
	}
	if (write_all_fd(fd, rb.data, rb.len) != 0 || fsync(fd) != 0) {
		save_err = errno;
		close(fd);
		fd = -1;
		snprintf(outcome, outcome_len, "FAILED");
		snprintf(err, errlen, "write %s: %s", tmp_name, strerror(save_err));
		goto fail;
	}
	if (close(fd) != 0) {
		save_err = errno;
		fd = -1;
		snprintf(outcome, outcome_len, "FAILED");
		snprintf(err, errlen, "close %s: %s", tmp_name, strerror(save_err));
		goto fail;
	}
	fd = -1;

	if (rename(tmp_path, final_path) != 0) {
		save_err = errno;
		snprintf(outcome, outcome_len, "FAILED");
		snprintf(err, errlen, "rename %s: %s", name, strerror(save_err));
		goto fail;
	}
	dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (dfd >= 0) {
		(void)fsync(dfd);
		close(dfd);
	}

	disc_card_restore(remounted);
	kv_raw(out, "= export");
	kv_str(out, "path", final_path);
	kv_str(out, "name", name);
	kv_int(out, "bytes", (long)rb.len);
	kv_int(out, "truncated", rb.truncated ? 1 : 0);
	kv_str(out, "outcome", outcome);
	kv_end(out);

	g_free(dir);
	g_free(tmp_path);
	g_free(final_path);
	free(buf);
	return 0;

fail:
	if (tmp_path)
		unlink(tmp_path);
	disc_card_restore(remounted);
	g_free(dir);
	g_free(tmp_path);
	g_free(final_path);
	free(buf);
	return -1;
}

int diag_command(const char *verb, struct kvbuf *out, char *outcome, size_t outcome_len, char *err, size_t errlen)
{
	struct diag_snapshot s;

	diag_collect(&s, outcome, outcome_len);
	if (!verb[0] || !strcmp(verb, "snapshot") || !strcmp(verb, "status")) {
		emit_snapshot(&s, out);
		return 0;
	}
	if (!strcmp(verb, "export"))
		return export_report(&s, out, outcome, outcome_len, err, errlen);

	snprintf(outcome, outcome_len, "FAILED");
	snprintf(err, errlen, "usage: diag [snapshot|export]");
	return -1;
}
