/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * On-device secret-free backup, verification, restore, and portable .m3u8
 * playlist export to the SD card (/media/sd/.discfw/backups/<timestamp>/).
 */
#include "discsys.h"

#include <disc/cardio.h>
#include <disc/fs.h>
#include <disc/paths.h>
#include <disc/settings.h>

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glib.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#define BACKUP_SCHEMA_VER 1
#define BACKUP_MAX_KEEP 10
#define BACKUP_MAX_FILE_BYTES (16u << 20)
#define BACKUP_MIN_FREE_BYTES (2u * 1024u * 1024u)
#define BACKUP_MAX_LIST 64
#define BACKUP_NAME_MAX 48

/*
 * Explicit allowlist of non-secret settings from src/common/settings_schema.c.
 * Secrets (net.ssh_password, net.mpd_password, Wi-Fi PSKs, SSH keys, tokens,
 * MACs, mtd*, OTA keys) are NEVER included or restored.
 */
static const char *const backup_settings_allowlist[] = {
	"ui.language",
	"ui.brightness",
	"ui.rotation",
	"ui.font",
	"ui.theme",
	"ui.accent",
	"ui.cover_mode",
	"ui.anim_fps",
	"ui.start_screen",
	"ui.index",
	"ui.marquee",
	"ui.lyrics_awake",
	"saver.idle",
	"ui.back_px",
	"ui.edge_px",
	"weather.enabled",
	"weather.city",
	"lock.enabled",
	"lock.song",
	"lock.cover",
	"lock.time",
	"lock.date",
	"lock.battery",
	"lock.unsynced",
	"lock.buttons",
	"time.zone",
	"time.24h",
	"time.ntp",
	"ota.channel",
	"play.order",
	"play.resume",
	"play.recursive",
	"play.listen_recording",
	"play.through_folders",
	"play.replaygain",
	"play.crossfade",
	"play.crossfade_skip_album",
	"play.mixramp",
	"play.mixramp_db",
	"play.sleep_action",
	"pl.group",
	"pl.sort_presets",
	"audio.vol_step",
	"audio.vol_max",
	"audio.dac_range",
	"audio.balance",
	"audio.filter",
	"audio.dre",
	"audio.spdif",
	"audio.pause_bt_loss",
	"audio.pause_usb_loss",
	"audio.pause_jack_out",
	"eq.jack35",
	"eq.jack44",
	"eq.spdif",
	"eq.bt",
	"eq.usb",
	"eq.bt_per_device",
	"lib.scan",
	"lib.scan_after_usb",
	"lib.artist_tag",
	"lib.playlist_sort",
	"lib.hidden",
	"lib.history",
	"lyrics.online",
	"lib.cue_charset",
	"lyrics.charset",
	"power.battery",
	"power.charger",
	"power.saver.dim_s",
	"power.saver.off_s",
	"power.saver.idle_off_min",
	"power.saver.wifi_idle_min",
	"power.saver.bt_idle_min",
	"power.saver.dac_off_s",
	"power.saver.anim",
	"power.balanced.dim_s",
	"power.balanced.off_s",
	"power.balanced.idle_off_min",
	"power.balanced.wifi_idle_min",
	"power.balanced.bt_idle_min",
	"power.balanced.dac_off_s",
	"power.balanced.anim",
	"power.performance.dim_s",
	"power.performance.off_s",
	"power.performance.idle_off_min",
	"power.performance.wifi_idle_min",
	"power.performance.bt_idle_min",
	"power.performance.dac_off_s",
	"power.performance.anim",
	"power.custom.dim_s",
	"power.custom.off_s",
	"power.custom.idle_off_min",
	"power.custom.wifi_idle_min",
	"power.custom.bt_idle_min",
	"power.custom.dac_off_s",
	"power.custom.anim",
	"power.lowbat_warn",
	"power.lowbat_off",
	"power.lowbat_mv",
	"battery.limit",
	"battery.resume_drop",
	"battery.current",
	"battery.temp_max",
	"keys.double_ms",
	"keys.long_ms",
	"keys.repeat_ms",
	"keys.power_long_ms",
	"keys.seek_s",
	"keys.play.short.on",
	"keys.play.short.off",
	"keys.play.double.on",
	"keys.play.double.off",
	"keys.play.long.on",
	"keys.play.long.off",
	"keys.volup.short.on",
	"keys.volup.short.off",
	"keys.volup.double.on",
	"keys.volup.double.off",
	"keys.volup.long.on",
	"keys.volup.long.off",
	"keys.voldown.short.on",
	"keys.voldown.short.off",
	"keys.voldown.double.on",
	"keys.voldown.double.off",
	"keys.voldown.long.on",
	"keys.voldown.long.off",
	"keys.power.short.on",
	"keys.power.short.off",
	"keys.power.double.on",
	"keys.power.double.off",
	"wifi.enabled",
	"net.mpd",
	"net.ssh",
	"net.airplay_name",
	"net.rtp_name",
	"net.rtp_rates",
	"net.rtp_buffer_ms",
	"bt.enabled",
	"bt.autoreconnect",
	"bt.battery",
	"bt.abs_volume",
	"bt.sbc_quality",
	"bt.ldac_quality",
};

static bool key_allowlisted(const char *key)
{
	if (!key || !*key)
		return false;
	for (size_t i = 0; i < G_N_ELEMENTS(backup_settings_allowlist); i++) {
		if (!strcmp(key, backup_settings_allowlist[i]))
			return true;
	}
	return false;
}

static void set_err(char *status, size_t status_len, char *err, size_t err_len,
		    const char *st, const char *msg)
{
	snprintf(status, status_len, "%s", st);
	snprintf(err, err_len, "%s", msg);
}

static bool safe_backup_name(const char *name)
{
	size_t n;

	if (!name || !*name)
		return false;
	n = strlen(name);
	if (n >= BACKUP_NAME_MAX || name[0] == '.')
		return false;
	for (size_t i = 0; i < n; i++) {
		unsigned char c = (unsigned char)name[i];
		if (!(isalnum(c) || c == '-' || c == '_'))
			return false;
	}
	return true;
}

static bool safe_rel_entry(const char *rel)
{
	if (!rel || !*rel || rel[0] == '/')
		return false;
	if (!strcmp(rel, "settings.tsv") || !strcmp(rel, "sorane.state"))
		return true;
	if (!strncmp(rel, "playlists/", 10)) {
		const char *base = rel + 10;
		size_t n = strlen(base);
		if (n <= 5 || strcmp(base + n - 5, ".m3u8") != 0)
			return false;
		if (base[0] == '.' || strchr(base, '/') || strchr(base, '\\'))
			return false;
		if (strstr(base, ".."))
			return false;
		for (size_t i = 0; i < n; i++) {
			if ((unsigned char)base[i] < 0x20)
				return false;
		}
		return true;
	}
	return false;
}

static bool safe_playlist_uri(const char *uri)
{
	if (!uri || !*uri || uri[0] == '/')
		return false;
	if (strstr(uri, "://"))
		return false;
	for (const char *p = uri; *p; p++) {
		if ((unsigned char)*p < 0x20 || *p == '\\')
			return false;
		if (p[0] == '.' && p[1] == '.' &&
		    (p == uri || p[-1] == '/') &&
		    (p[2] == '\0' || p[2] == '/'))
			return false;
	}
	return true;
}

static bool sd_available(char *status, size_t status_len, char *err, size_t err_len)
{
	struct stat st;
	const char *root = disc_music_root();

	if (!root || !*root || lstat(root, &st) < 0 || !S_ISDIR(st.st_mode)) {
		set_err(status, status_len, err, err_len, "UNAVAILABLE", "SD card is not mounted");
		return false;
	}
	return true;
}

static bool sd_has_space(uint64_t need_bytes, char *status, size_t status_len, char *err, size_t err_len)
{
	struct statvfs sv;
	uint64_t avail;

	if (statvfs(disc_music_root(), &sv) < 0) {
		set_err(status, status_len, err, err_len, "UNAVAILABLE", "Could not check SD card free space");
		return false;
	}
	avail = (uint64_t)sv.f_bavail * (uint64_t)sv.f_frsize;
	if (avail < need_bytes + BACKUP_MIN_FREE_BYTES) {
		set_err(status, status_len, err, err_len, "REJECTED", "Not enough free space on SD card");
		return false;
	}
	return true;
}

static int sha256_file(const char *path, char hex_out[65], uint64_t *size_out)
{
	struct stat st;
	int fd;
	GChecksum *cs;
	guint8 buf[8192];
	uint64_t total = 0;

	if (lstat(path, &st) < 0)
		return -errno;
	if (S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode))
		return -EINVAL;
	if ((uint64_t)st.st_size > BACKUP_MAX_FILE_BYTES)
		return -EFBIG;

	fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return -errno;
	cs = g_checksum_new(G_CHECKSUM_SHA256);
	if (!cs) {
		close(fd);
		return -ENOMEM;
	}
	for (;;) {
		ssize_t n = read(fd, buf, sizeof(buf));
		if (n < 0) {
			if (errno == EINTR)
				continue;
			int e = errno;
			g_checksum_free(cs);
			close(fd);
			return -e;
		}
		if (n == 0)
			break;
		g_checksum_update(cs, buf, (gssize)n);
		total += (uint64_t)n;
	}
	close(fd);
	snprintf(hex_out, 65, "%s", g_checksum_get_string(cs));
	g_checksum_free(cs);
	if (size_out)
		*size_out = total;
	return 0;
}

static bool write_bytes_atomic(const char *path, const void *data, size_t len)
{
	size_t tlen = strlen(path) + 8;
	char *tmp = malloc(tlen);
	FILE *f;
	bool ok = true;

	if (!tmp)
		return false;
	snprintf(tmp, tlen, "%s.tmp", path);
	f = fopen(tmp, "wb");
	if (!f) {
		free(tmp);
		return false;
	}
	if (len > 0 && fwrite(data, 1, len, f) != len)
		ok = false;
	ok = disc_finish_atomic(f, tmp, path, ok);
	free(tmp);
	return ok;
}

static void fat_safe_stem(char *out, size_t len, const char *name)
{
	size_t o = 0;

	for (; *name && o + 1 < len && o < 200; name++)
		out[o++] = (unsigned char)*name < 0x20 || strchr("\\/:*?\"<>|", *name) ? '_' : *name;
	if (((unsigned char)*name & 0xC0) == 0x80) {
		while (o && ((unsigned char)out[o - 1] & 0xC0) == 0x80)
			o--;
		if (o)
			o--;
	}
	while (o && (out[o - 1] == '.' || out[o - 1] == ' '))
		o--;
	out[o] = 0;
	if (!o || out[0] == '.')
		snprintf(out, len, "playlist");
}

static const char *normalize_sd_rel(const char *line, const char *sd_root)
{
	size_t rlen = strlen(sd_root);

	if (!strncmp(line, "file://", 7))
		line += 7;
	if (rlen > 0 && !strncmp(line, sd_root, rlen) && line[rlen] == '/')
		line += rlen + 1;
	while (*line == '/')
		line++;
	return line;
}

static bool convert_m3u_to_m3u8(const char *src_m3u, const char *dst_m3u8,
				size_t *exported_out, size_t *skipped_out)
{
	FILE *f = fopen(src_m3u, "r");
	GString *out;
	char line[4096];
	const char *sd_root = disc_music_root();
	bool ok;

	if (!f)
		return false;
	out = g_string_new("#EXTM3U\n");
	while (fgets(line, sizeof(line), f)) {
		size_t n = strlen(line);
		const char *uri;

		while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
			line[--n] = 0;
		if (!n || line[0] == '#')
			continue;
		uri = normalize_sd_rel(line, sd_root);
		if (!safe_playlist_uri(uri)) {
			if (skipped_out)
				(*skipped_out)++;
			continue;
		}
		g_string_append(out, uri);
		g_string_append_c(out, '\n');
		if (exported_out)
			(*exported_out)++;
	}
	fclose(f);
	ok = write_bytes_atomic(dst_m3u8, out->str, out->len);
	g_string_free(out, TRUE);
	return ok;
}

static void rm_tree_shallow(const char *dir)
{
	char pl_dir[PATH_MAX], path[PATH_MAX];
	DIR *d;
	struct dirent *e;

	snprintf(pl_dir, sizeof(pl_dir), "%s/playlists", dir);
	if ((d = opendir(pl_dir))) {
		while ((e = readdir(d))) {
			if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
				continue;
			snprintf(path, sizeof(path), "%s/%s", pl_dir, e->d_name);
			unlink(path);
		}
		closedir(d);
		rmdir(pl_dir);
	}
	if ((d = opendir(dir))) {
		while ((e = readdir(d))) {
			if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
				continue;
			snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
			unlink(path);
		}
		closedir(d);
	}
	rmdir(dir);
}

static int cmp_desc(const void *a, const void *b)
{
	const char *sa = *(const char *const *)a;
	const char *sb = *(const char *const *)b;
	return strcmp(sb, sa);
}

struct manifest_entry {
	char rel[128];
	uint64_t size;
	char sha256[65];
};

struct manifest_data {
	int schema;
	char timestamp[BACKUP_NAME_MAX];
	char created_utc[40];
	struct manifest_entry *files;
	int n_files;
	uint64_t total_bytes;
};

static void manifest_free(struct manifest_data *m)
{
	free(m->files);
	memset(m, 0, sizeof(*m));
}

static bool parse_manifest(const char *bdir, struct manifest_data *m,
			   char *status, size_t status_len, char *err, size_t err_len)
{
	char mpath[PATH_MAX], line[512];
	struct stat st;
	FILE *f;
	int cap = 0;

	memset(m, 0, sizeof(*m));
	snprintf(mpath, sizeof(mpath), "%s/manifest.tsv", bdir);
	if (lstat(mpath, &st) < 0) {
		set_err(status, status_len, err, err_len, "REJECTED", "Backup manifest is missing");
		return false;
	}
	if (S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
		set_err(status, status_len, err, err_len, "REJECTED", "Backup manifest is not a regular file");
		return false;
	}
	f = fopen(mpath, "r");
	if (!f) {
		set_err(status, status_len, err, err_len, "FAILED", "Could not open backup manifest");
		return false;
	}
	while (fgets(line, sizeof(line), f)) {
		size_t n = strlen(line);
		char *t1, *t2, *t3;

		while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
			line[--n] = 0;
		if (!n || line[0] == '#')
			continue;
		t1 = strchr(line, '\t');
		if (!t1) {
			fclose(f);
			manifest_free(m);
			set_err(status, status_len, err, err_len, "REJECTED", "Malformed manifest line");
			return false;
		}
		*t1++ = 0;
		if (!strcmp(line, "schema")) {
			m->schema = atoi(t1);
		} else if (!strcmp(line, "timestamp")) {
			snprintf(m->timestamp, sizeof(m->timestamp), "%s", t1);
		} else if (!strcmp(line, "created_utc")) {
			snprintf(m->created_utc, sizeof(m->created_utc), "%s", t1);
		} else if (!strcmp(line, "file")) {
			t2 = strchr(t1, '\t');
			t3 = t2 ? strchr(t2 + 1, '\t') : NULL;
			if (!t2 || !t3) {
				fclose(f);
				manifest_free(m);
				set_err(status, status_len, err, err_len, "REJECTED", "Malformed manifest file entry");
				return false;
			}
			*t2++ = 0;
			*t3++ = 0;
			if (!safe_rel_entry(t1) || strlen(t3) != 64) {
				fclose(f);
				manifest_free(m);
				set_err(status, status_len, err, err_len, "REJECTED", "Invalid manifest path or checksum");
				return false;
			}
			if (m->n_files == cap) {
				int ncap = cap ? cap * 2 : 16;
				struct manifest_entry *nf = realloc(m->files, (size_t)ncap * sizeof(*nf));
				if (!nf) {
					fclose(f);
					manifest_free(m);
					set_err(status, status_len, err, err_len, "FAILED", "Out of memory");
					return false;
				}
				m->files = nf;
				cap = ncap;
			}
			struct manifest_entry *e = &m->files[m->n_files++];
			snprintf(e->rel, sizeof(e->rel), "%s", t1);
			e->size = strtoull(t2, NULL, 10);
			snprintf(e->sha256, sizeof(e->sha256), "%s", t3);
			m->total_bytes += e->size;
		}
	}
	fclose(f);
	if (m->schema != BACKUP_SCHEMA_VER || m->n_files == 0) {
		manifest_free(m);
		set_err(status, status_len, err, err_len, "REJECTED", "Unsupported or empty backup manifest");
		return false;
	}
	return true;
}

static bool validate_settings_file(const char *path, char *status, size_t status_len, char *err, size_t err_len)
{
	FILE *f = fopen(path, "r");
	char line[2048];

	if (!f) {
		set_err(status, status_len, err, err_len, "FAILED", "Could not read settings.tsv");
		return false;
	}
	while (fgets(line, sizeof(line), f)) {
		size_t n = strlen(line);
		char *tab, norm[1024];
		const struct set_def *d;

		while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
			line[--n] = 0;
		if (!n || line[0] == '#')
			continue;
		tab = strchr(line, '\t');
		if (!tab) {
			fclose(f);
			set_err(status, status_len, err, err_len, "REJECTED", "Malformed settings.tsv entry");
			return false;
		}
		*tab++ = 0;
		if (!key_allowlisted(line) || !(d = set_lookup(line))) {
			fclose(f);
			set_err(status, status_len, err, err_len, "REJECTED", "settings.tsv contains non-allowlisted key");
			return false;
		}
		if (set_normalize(d, tab, norm, sizeof(norm)) != 0) {
			fclose(f);
			set_err(status, status_len, err, err_len, "REJECTED", "settings.tsv contains invalid value");
			return false;
		}
	}
	fclose(f);
	return true;
}

static bool validate_state_file(const char *path, char *status, size_t status_len, char *err, size_t err_len)
{
	FILE *f = fopen(path, "rb");
	char hdr[64] = { 0 };
	size_t n;

	if (!f) {
		set_err(status, status_len, err, err_len, "FAILED", "Could not read sorane.state");
		return false;
	}
	n = fread(hdr, 1, sizeof(hdr) - 1, f);
	fclose(f);
	if (n < 14 || strncmp(hdr, "sorane_state ", 13) != 0) {
		set_err(status, status_len, err, err_len, "REJECTED", "Invalid sorane.state header");
		return false;
	}
	return true;
}

static bool validate_playlist_file(const char *path, char *status, size_t status_len, char *err, size_t err_len)
{
	FILE *f = fopen(path, "r");
	char line[4096];

	if (!f) {
		set_err(status, status_len, err, err_len, "FAILED", "Could not read backup playlist");
		return false;
	}
	while (fgets(line, sizeof(line), f)) {
		size_t n = strlen(line);
		while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
			line[--n] = 0;
		if (!n || line[0] == '#')
			continue;
		if (!safe_playlist_uri(line)) {
			fclose(f);
			set_err(status, status_len, err, err_len, "REJECTED", "Unsafe path in backup playlist");
			return false;
		}
	}
	fclose(f);
	return true;
}

static bool verify_backup_dir(const char *name, struct manifest_data *m_out,
			      char *status, size_t status_len, char *err, size_t err_len)
{
	char bdir[PATH_MAX];
	struct stat st;
	struct manifest_data m;

	if (!safe_backup_name(name)) {
		set_err(status, status_len, err, err_len, "REJECTED", "Invalid backup name");
		return false;
	}
	if (!sd_available(status, status_len, err, err_len))
		return false;
	snprintf(bdir, sizeof(bdir), "%s/.discfw/backups/%s", disc_music_root(), name);
	if (lstat(bdir, &st) < 0) {
		set_err(status, status_len, err, err_len, "UNAVAILABLE", "Backup not found");
		return false;
	}
	if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
		set_err(status, status_len, err, err_len, "REJECTED", "Backup path is not a regular directory");
		return false;
	}
	if (!parse_manifest(bdir, &m, status, status_len, err, err_len))
		return false;

	for (int i = 0; i < m.n_files; i++) {
		char fpath[PATH_MAX], hex[65];
		uint64_t sz = 0;
		int rc;

		snprintf(fpath, sizeof(fpath), "%s/%s", bdir, m.files[i].rel);
		rc = sha256_file(fpath, hex, &sz);
		if (rc != 0) {
			manifest_free(&m);
			set_err(status, status_len, err, err_len, "REJECTED", "Backup file missing or invalid");
			return false;
		}
		if (sz != m.files[i].size || strcmp(hex, m.files[i].sha256) != 0) {
			manifest_free(&m);
			set_err(status, status_len, err, err_len, "REJECTED", "Backup checksum mismatch");
			return false;
		}
		if (!strcmp(m.files[i].rel, "settings.tsv")) {
			if (!validate_settings_file(fpath, status, status_len, err, err_len)) {
				manifest_free(&m);
				return false;
			}
		} else if (!strcmp(m.files[i].rel, "sorane.state")) {
			if (!validate_state_file(fpath, status, status_len, err, err_len)) {
				manifest_free(&m);
				return false;
			}
		} else if (!strncmp(m.files[i].rel, "playlists/", 10)) {
			if (!validate_playlist_file(fpath, status, status_len, err, err_len)) {
				manifest_free(&m);
				return false;
			}
		}
	}
	if (m_out)
		*m_out = m;
	else
		manifest_free(&m);
	return true;
}

static int prune_old_backups(const char *root_dir)
{
	DIR *d = opendir(root_dir);
	struct dirent *e;
	char *names[BACKUP_MAX_LIST];
	int n = 0, pruned = 0;

	if (!d)
		return 0;
	while ((e = readdir(d)) && n < BACKUP_MAX_LIST) {
		if (!safe_backup_name(e->d_name))
			continue;
		names[n++] = strdup(e->d_name);
	}
	closedir(d);
	if (n > BACKUP_MAX_KEEP) {
		qsort(names, (size_t)n, sizeof(names[0]), cmp_desc);
		for (int i = BACKUP_MAX_KEEP; i < n; i++) {
			char old_dir[PATH_MAX];
			snprintf(old_dir, sizeof(old_dir), "%s/%s", root_dir, names[i]);
			rm_tree_shallow(old_dir);
			pruned++;
		}
	}
	for (int i = 0; i < n; i++)
		free(names[i]);
	return pruned;
}

static int cmd_create(struct kvbuf *out, char *status, size_t status_len, char *err, size_t err_len)
{
	char base_dir[PATH_MAX], stage_dir[PATH_MAX], final_dir[PATH_MAX], pl_stage[PATH_MAX];
	char ts[32], utc[40], name[BACKUP_NAME_MAX];
	time_t now = time(NULL);
	struct tm tm_loc, tm_utc;
	bool remounted;
	GString *manifest;
	int files = 0, pruned = 0;
	uint64_t total_bytes = 0;

	if (!sd_available(status, status_len, err, err_len))
		return -1;
	if (!sd_has_space(0, status, status_len, err, err_len))
		return -1;

	cfg_flush();
	errno = 0;
	remounted = disc_card_writable();
	if (!remounted && errno) {
		set_err(status, status_len, err, err_len,
			(errno == ENODEV || errno == ENOENT || errno == EROFS) ? "UNAVAILABLE" : "FAILED",
			strerror(errno));
		return -1;
	}

	localtime_r(&now, &tm_loc);
	gmtime_r(&now, &tm_utc);
	strftime(ts, sizeof(ts), "%Y%m%d-%H%M%S", &tm_loc);
	strftime(utc, sizeof(utc), "%Y-%m-%dT%H:%M:%SZ", &tm_utc);

	snprintf(base_dir, sizeof(base_dir), "%s/.discfw/backups", disc_music_root());
	if (g_mkdir_with_parents(base_dir, 0755) != 0) {
		set_err(status, status_len, err, err_len, "FAILED", strerror(errno));
		disc_card_restore(remounted);
		return -1;
	}

	snprintf(name, sizeof(name), "%s", ts);
	for (int s = 1; s < 100; s++) {
		snprintf(final_dir, sizeof(final_dir), "%s/%s", base_dir, name);
		if (access(final_dir, F_OK) != 0)
			break;
		snprintf(name, sizeof(name), "%s-%d", ts, s);
	}
	snprintf(stage_dir, sizeof(stage_dir), "%s/.tmp-%s", base_dir, name);
	snprintf(pl_stage, sizeof(pl_stage), "%s/playlists", stage_dir);
	rm_tree_shallow(stage_dir);
	if (mkdir(stage_dir, 0755) != 0 || mkdir(pl_stage, 0755) != 0) {
		set_err(status, status_len, err, err_len, "FAILED", strerror(errno));
		rm_tree_shallow(stage_dir);
		disc_card_restore(remounted);
		return -1;
	}

	manifest = g_string_new("# sorane-backup-v1\n");
	g_string_append_printf(manifest, "schema\t%d\n", BACKUP_SCHEMA_VER);
	g_string_append_printf(manifest, "timestamp\t%s\n", name);
	g_string_append_printf(manifest, "created_utc\t%s\n", utc);

	/* 1. Allowlisted secret-free settings */
	{
		GString *sb = g_string_new("# sorane-settings-v1\n");
		char spath[PATH_MAX], hex[65];
		uint64_t sz = 0;

		for (size_t i = 0; i < G_N_ELEMENTS(backup_settings_allowlist); i++) {
			const char *k = backup_settings_allowlist[i];
			const char *v = set_get(k);
			if (v)
				g_string_append_printf(sb, "%s\t%s\n", k, v);
		}
		snprintf(spath, sizeof(spath), "%s/settings.tsv", stage_dir);
		if (!write_bytes_atomic(spath, sb->str, sb->len) || sha256_file(spath, hex, &sz) != 0) {
			g_string_free(sb, TRUE);
			goto fail_io;
		}
		g_string_free(sb, TRUE);
		g_string_append_printf(manifest, "file\tsettings.tsv\t%llu\t%s\n",
				       (unsigned long long)sz, hex);
		files++;
		total_bytes += sz;
	}

	/* 2. Favorites & state (sorane.state) if present */
	{
		const char *src = disc_data_path("sorane.state");
		struct stat st;
		if (lstat(src, &st) == 0 && S_ISREG(st.st_mode) && (uint64_t)st.st_size <= BACKUP_MAX_FILE_BYTES) {
			gchar *buf = NULL;
			gsize len = 0;
			if (g_file_get_contents(src, &buf, &len, NULL)) {
				char dst[PATH_MAX], hex[65];
				uint64_t sz = 0;
				snprintf(dst, sizeof(dst), "%s/sorane.state", stage_dir);
				bool wok = write_bytes_atomic(dst, buf, len);
				g_free(buf);
				if (!wok || sha256_file(dst, hex, &sz) != 0)
					goto fail_io;
				g_string_append_printf(manifest, "file\tsorane.state\t%llu\t%s\n",
						       (unsigned long long)sz, hex);
				files++;
				total_bytes += sz;
			}
		}
	}

	/* 3. Playlists as clean UTF-8 .m3u8 */
	{
		const char *src_pl = disc_data_path("mpd/playlists");
		DIR *d = opendir(src_pl);
		struct dirent *e;

		while (d && (e = readdir(d))) {
			size_t n = strlen(e->d_name);
			char src[PATH_MAX], dst[PATH_MAX], stem[256], raw[256], hex[65];
			uint64_t sz = 0;

			if (n <= 4 || strcasecmp(e->d_name + n - 4, ".m3u") != 0)
				continue;
			snprintf(raw, sizeof(raw), "%.*s", (int)(n - 4), e->d_name);
			fat_safe_stem(stem, sizeof(stem), raw);
			snprintf(src, sizeof(src), "%s/%s", src_pl, e->d_name);
			snprintf(dst, sizeof(dst), "%s/%s.m3u8", pl_stage, stem);
			if (!convert_m3u_to_m3u8(src, dst, NULL, NULL) || sha256_file(dst, hex, &sz) != 0) {
				closedir(d);
				goto fail_io;
			}
			g_string_append_printf(manifest, "file\tplaylists/%s.m3u8\t%llu\t%s\n",
					       stem, (unsigned long long)sz, hex);
			files++;
			total_bytes += sz;
		}
		if (d)
			closedir(d);
	}

	/* 4. Write manifest.tsv and finalize staging directory */
	{
		char mpath[PATH_MAX];
		snprintf(mpath, sizeof(mpath), "%s/manifest.tsv", stage_dir);
		if (!write_bytes_atomic(mpath, manifest->str, manifest->len))
			goto fail_io;
		total_bytes += manifest->len;
	}
	g_string_free(manifest, TRUE);
	manifest = NULL;

	if (rename(stage_dir, final_dir) != 0) {
		set_err(status, status_len, err, err_len, "FAILED", strerror(errno));
		rm_tree_shallow(stage_dir);
		disc_card_restore(remounted);
		return -1;
	}
	disc_sync_dir(base_dir);
	pruned = prune_old_backups(base_dir);
	disc_card_restore(remounted);

	kv_raw(out, "=");
	kv_str(out, "name", name);
	kv_int(out, "files", files);
	kv_int(out, "bytes", (long)total_bytes);
	kv_int(out, "pruned", pruned);
	kv_end(out);
	snprintf(status, status_len, "DONE");
	return 0;

fail_io:
	if (manifest)
		g_string_free(manifest, TRUE);
	set_err(status, status_len, err, err_len, "FAILED", "Failed to write backup to SD card");
	rm_tree_shallow(stage_dir);
	disc_card_restore(remounted);
	return -1;
}

static int cmd_list(struct kvbuf *out, char *status, size_t status_len, char *err, size_t err_len)
{
	char base_dir[PATH_MAX];
	DIR *d;
	struct dirent *e;
	char *names[BACKUP_MAX_LIST];
	int n = 0;

	if (!sd_available(status, status_len, err, err_len))
		return -1;
	snprintf(base_dir, sizeof(base_dir), "%s/.discfw/backups", disc_music_root());
	d = opendir(base_dir);
	if (!d) {
		if (errno == ENOENT) {
			snprintf(status, status_len, "DONE");
			return 0;
		}
		set_err(status, status_len, err, err_len, "FAILED", strerror(errno));
		return -1;
	}
	while ((e = readdir(d)) && n < BACKUP_MAX_LIST) {
		if (!safe_backup_name(e->d_name))
			continue;
		names[n++] = strdup(e->d_name);
	}
	closedir(d);
	qsort(names, (size_t)n, sizeof(names[0]), cmp_desc);

	for (int i = 0; i < n; i++) {
		char bdir[PATH_MAX], dummy_st[24], dummy_err[128];
		struct manifest_data m;
		struct kvbuf b;
		bool valid;

		snprintf(bdir, sizeof(bdir), "%s/%s", base_dir, names[i]);
		valid = parse_manifest(bdir, &m, dummy_st, sizeof(dummy_st), dummy_err, sizeof(dummy_err));
		kv_init(&b);
		kv_raw(&b, "=");
		kv_str(&b, "name", names[i]);
		kv_int(&b, "valid", valid ? 1 : 0);
		kv_int(&b, "files", valid ? m.n_files : 0);
		kv_int(&b, "bytes", valid ? (long)m.total_bytes : 0);
		kv_str(&b, "created_utc", valid ? m.created_utc : "");
		kv_end(&b);
		kv_append(out, b.s);
		kv_free(&b);
		if (valid)
			manifest_free(&m);
		free(names[i]);
	}
	snprintf(status, status_len, "DONE");
	return 0;
}

static int cmd_verify(const char *name, struct kvbuf *out, char *status, size_t status_len, char *err, size_t err_len)
{
	struct manifest_data m;

	if (!verify_backup_dir(name, &m, status, status_len, err, err_len))
		return -1;
	kv_raw(out, "=");
	kv_str(out, "name", name);
	kv_int(out, "files", m.n_files);
	kv_int(out, "bytes", (long)m.total_bytes);
	kv_str(out, "created_utc", m.created_utc);
	kv_end(out);
	manifest_free(&m);
	snprintf(status, status_len, "DONE");
	return 0;
}

static int restore_playlists_from_m3u8(const char *src_m3u8, const char *dst_m3u)
{
	FILE *f = fopen(src_m3u8, "r");
	GString *out;
	char line[4096];
	bool ok;

	if (!f)
		return -1;
	out = g_string_new("");
	while (fgets(line, sizeof(line), f)) {
		size_t n = strlen(line);
		while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
			line[--n] = 0;
		if (!n || line[0] == '#')
			continue;
		if (!safe_playlist_uri(line)) {
			fclose(f);
			g_string_free(out, TRUE);
			return -1;
		}
		g_string_append(out, line);
		g_string_append_c(out, '\n');
	}
	fclose(f);
	ok = write_bytes_atomic(dst_m3u, out->str, out->len);
	g_string_free(out, TRUE);
	return ok ? 0 : -1;
}

static int cmd_restore(const char *name, struct kvbuf *out, char *status, size_t status_len, char *err, size_t err_len)
{
	struct manifest_data m;
	char bdir[PATH_MAX];
	int n_settings = 0, n_playlists = 0, has_state = 0;

	/* Full pre-flight validation BEFORE touching any live data */
	if (!verify_backup_dir(name, &m, status, status_len, err, err_len))
		return -1;
	snprintf(bdir, sizeof(bdir), "%s/.discfw/backups/%s", disc_music_root(), name);

	for (int i = 0; i < m.n_files; i++) {
		char src[PATH_MAX];
		snprintf(src, sizeof(src), "%s/%s", bdir, m.files[i].rel);

		if (!strcmp(m.files[i].rel, "settings.tsv")) {
			FILE *f = fopen(src, "r");
			char line[2048];
			if (!f) {
				manifest_free(&m);
				set_err(status, status_len, err, err_len, "FAILED", "Could not open settings.tsv");
				return -1;
			}
			while (fgets(line, sizeof(line), f)) {
				size_t n = strlen(line);
				char *tab;
				while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
					line[--n] = 0;
				if (!n || line[0] == '#')
					continue;
				tab = strchr(line, '\t');
				if (!tab)
					continue;
				*tab++ = 0;
				if (key_allowlisted(line) && cfg_set(line, tab) == 0)
					n_settings++;
			}
			fclose(f);
			cfg_flush();
		} else if (!strcmp(m.files[i].rel, "sorane.state")) {
			gchar *buf = NULL;
			gsize len = 0;
			if (!g_file_get_contents(src, &buf, &len, NULL) ||
			    !write_bytes_atomic(disc_data_path("sorane.state"), buf, len)) {
				g_free(buf);
				manifest_free(&m);
				set_err(status, status_len, err, err_len, "FAILED", "Failed to restore sorane.state");
				return -1;
			}
			g_free(buf);
			has_state = 1;
		} else if (!strncmp(m.files[i].rel, "playlists/", 10)) {
			const char *base = m.files[i].rel + 10;
			size_t blen = strlen(base);
			char dst[PATH_MAX], pl_dir[PATH_MAX];

			snprintf(pl_dir, sizeof(pl_dir), "%s", disc_data_path("mpd/playlists"));
			if (g_mkdir_with_parents(pl_dir, 0755) != 0) {
				manifest_free(&m);
				set_err(status, status_len, err, err_len, "FAILED", "Failed to create playlists directory");
				return -1;
			}
			snprintf(dst, sizeof(dst), "%s/%.*s.m3u", pl_dir, (int)(blen - 5), base);
			if (restore_playlists_from_m3u8(src, dst) != 0) {
				manifest_free(&m);
				set_err(status, status_len, err, err_len, "FAILED", "Failed to restore playlist");
				return -1;
			}
			n_playlists++;
		}
	}
	manifest_free(&m);

	kv_raw(out, "=");
	kv_str(out, "name", name);
	kv_int(out, "settings", n_settings);
	kv_int(out, "playlists", n_playlists);
	kv_int(out, "state", has_state);
	kv_end(out);
	snprintf(status, status_len, "DONE");
	return 0;
}

static int cmd_export(struct kvbuf *out, char *status, size_t status_len, char *err, size_t err_len)
{
	char dst_dir[PATH_MAX];
	const char *src_pl = disc_data_path("mpd/playlists");
	DIR *d;
	struct dirent *e;
	bool remounted;
	size_t exported = 0, skipped = 0;

	if (!sd_available(status, status_len, err, err_len))
		return -1;
	if (!sd_has_space(0, status, status_len, err, err_len))
		return -1;

	errno = 0;
	remounted = disc_card_writable();
	if (!remounted && errno) {
		set_err(status, status_len, err, err_len,
			(errno == ENODEV || errno == ENOENT || errno == EROFS) ? "UNAVAILABLE" : "FAILED",
			strerror(errno));
		return -1;
	}

	snprintf(dst_dir, sizeof(dst_dir), "%s/Playlists", disc_music_root());
	if (g_mkdir_with_parents(dst_dir, 0755) != 0) {
		set_err(status, status_len, err, err_len, "FAILED", strerror(errno));
		disc_card_restore(remounted);
		return -1;
	}

	d = opendir(src_pl);
	while (d && (e = readdir(d))) {
		size_t n = strlen(e->d_name);
		char src[PATH_MAX], dst[PATH_MAX], stem[256], raw[256];

		if (n <= 4 || strcasecmp(e->d_name + n - 4, ".m3u") != 0)
			continue;
		snprintf(raw, sizeof(raw), "%.*s", (int)(n - 4), e->d_name);
		fat_safe_stem(stem, sizeof(stem), raw);
		snprintf(src, sizeof(src), "%s/%s", src_pl, e->d_name);
		snprintf(dst, sizeof(dst), "%s/%s.m3u8", dst_dir, stem);
		if (!convert_m3u_to_m3u8(src, dst, NULL, &skipped)) {
			closedir(d);
			set_err(status, status_len, err, err_len, "FAILED", "Failed to export playlist");
			disc_card_restore(remounted);
			return -1;
		}
		exported++;
	}
	if (d)
		closedir(d);
	disc_sync_dir(dst_dir);
	disc_card_restore(remounted);

	kv_raw(out, "=");
	kv_int(out, "exported", (long)exported);
	kv_int(out, "skipped", (long)skipped);
	kv_str(out, "dir", dst_dir);
	kv_end(out);
	snprintf(status, status_len, skipped ? "PARTIAL" : "DONE");
	return 0;
}

int backup_command(const char *verb, const char *arg, struct kvbuf *out,
		   char *status, size_t status_len, char *err, size_t err_len)
{
	if (!strcmp(verb, "create"))
		return cmd_create(out, status, status_len, err, err_len);
	if (!strcmp(verb, "list"))
		return cmd_list(out, status, status_len, err, err_len);
	if (!strcmp(verb, "verify"))
		return cmd_verify(arg, out, status, status_len, err, err_len);
	if (!strcmp(verb, "restore"))
		return cmd_restore(arg, out, status, status_len, err, err_len);
	if (!strcmp(verb, "export"))
		return cmd_export(out, status, status_len, err, err_len);
	set_err(status, status_len, err, err_len, "REJECTED",
		"usage: backup create|list|verify <ts>|restore <ts>|export");
	return -1;
}
