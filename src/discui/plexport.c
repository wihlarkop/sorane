/* "Export to card": Playlists/<name>.m3u8 with paths relative to that folder, as plimport.c reads them back. */
#include "mpdc.h"
#include "ui.h"

#include <dirent.h>
#include <disc/paths.h>
#include <errno.h>
#include <sorane/m3u_export.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#define NAME_MAX_BYTES 200

static struct {
	char **names;
	int n;
} job;

static void job_free(void)
{
	for (int i = 0; i < job.n; i++)
		free(job.names[i]);
	free(job.names);
	job.names = NULL;
	job.n = 0;
}

static bool card_present(void)
{
	const char *root = disc_music_root(), *fake = getenv("DISC_MUSIC_ROOT");
	char line[512], dir[256];
	bool found = false;
	FILE *f;

	if (fake && *fake)
		return !access(root, R_OK);
	f = fopen("/proc/self/mounts", "r");
	while (f && !found && fgets(line, sizeof(line), f))
		found = sscanf(line, "%*s %255s", dir) == 1 && !strcmp(dir, root);
	if (f)
		fclose(f);
	return found;
}

/* The player mounts the card read-only; it is writable only while the files are written. */
static bool card_writable(void)
{
	struct statvfs v;

	if (statvfs(disc_music_root(), &v) || !(v.f_flag & ST_RDONLY))
		return false;
	return !mount(NULL, disc_music_root(), NULL, MS_REMOUNT, NULL);
}

static void card_restore(bool remounted)
{
	if (!remounted)
		return;
	sync();
	if (mount(NULL, disc_music_root(), NULL, MS_REMOUNT | MS_RDONLY, NULL))
		perror("remount read-only");
}

static const char *write_error(int err)
{
	if (err == ENOSPC || err == EDQUOT)
		return "SD card is full";
	if (err == EROFS || err == EACCES || err == EPERM)
		return "SD card is read-only";
	return "Could not write to the SD card";
}

static void playlist_dir(char *out, size_t len)
{
	DIR *d = opendir(disc_music_root());
	struct dirent *e;
	const char *name = "Playlists";

	while (d && (e = readdir(d)))
		if (!strcasecmp(e->d_name, name)) {
			snprintf(out, len, "%s/%s", disc_music_root(), e->d_name);
			closedir(d);
			return;
		}
	if (d)
		closedir(d);
	snprintf(out, len, "%s/%s", disc_music_root(), name);
}

/* FAT and exFAT reject some characters a playlist name may have. */
static void file_name(char *out, size_t len, const char *name)
{
	size_t o = 0;

	for (; *name && o + 1 < len && o < NAME_MAX_BYTES; name++)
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

/* Names that differ only in case or in replaced characters must not overwrite each other. */
static void target(char *out, size_t len, const char *dir, int idx)
{
	char base[256], other[256];
	int clash = 0;

	file_name(base, sizeof(base), job.names[idx]);
	for (int i = 0; i < idx; i++) {
		file_name(other, sizeof(other), job.names[i]);
		clash += !strcasecmp(base, other);
	}
	if (clash)
		snprintf(out, len, "%s/%s (%d).m3u8", dir, base, clash + 1);
	else
		snprintf(out, len, "%s/%s.m3u8", dir, base);
}

static int export_one(const char *name, const char *dir, const char *path, size_t *skipped)
{
	struct sor_m3u_export_opts opts = { .base_dir = dir };
	struct sor_m3u_export_stats st = { 0 };
	struct sor_m3u_entry *v;
	struct items it;
	char **paths, **titles;
	int rc = -SOR_ERR_NO_MEMORY;

	if (mpdc_playlist_songs(name, &it) < 0)
		return -SOR_ERR_NOT_CONNECTED;
	v = calloc((size_t)it.n + 1, sizeof(*v));
	paths = calloc((size_t)it.n + 1, sizeof(*paths));
	titles = calloc((size_t)it.n + 1, sizeof(*titles));
	if (v && paths && titles) {
		for (int i = 0; i < it.n; i++) {
			const struct item *x = &it.v[i];
			char buf[600];

			paths[i] = mpdc_path_for_uri(x->uri);
			if (x->title) {
				snprintf(buf, sizeof(buf), "%s%s%s", x->artist, x->artist[0] ? " - " : "", x->title);
				titles[i] = strdup(buf);
			}
			v[i].uri = paths[i] ? paths[i] : x->uri;
			v[i].title = titles[i];
			v[i].duration_sec = x->dur_ms ? (int)((x->dur_ms + 500) / 1000) : -1;
		}
		rc = sor_m3u_write_file(path, v, (size_t)it.n, &opts, &st);
		*skipped += st.skipped;
	}
	int saved = errno;
	for (int i = 0; paths && titles && i < it.n; i++) {
		free(paths[i]);
		free(titles[i]);
	}
	free(paths);
	free(titles);
	free(v);
	items_free(&it);
	errno = saved;
	return rc;
}

static void run(bool overwrite)
{
	char dir[2100], path[2600], msg[700], last[256] = "";
	const char *error = NULL;
	size_t skipped = 0;
	int done = 0;
	bool remounted;
	struct stat st;

	if (!card_present()) {
		ui_toast("No SD card");
		job_free();
		return;
	}
	ui_busy("Exporting…");
	remounted = card_writable();
	playlist_dir(dir, sizeof(dir));
	if (mkdir(dir, 0755) && errno != EEXIST)
		error = write_error(errno);
	else if (lstat(dir, &st) || !S_ISDIR(st.st_mode))
		error = "Playlists on the card is not a folder";
	for (int i = 0; !error && i < job.n; i++) {
		int rc;

		sysc_alive();
		target(path, sizeof(path), dir, i);
		if (!overwrite && !access(path, F_OK))
			continue;
		rc = export_one(job.names[i], dir, path, &skipped);
		if (rc == 0) {
			done++;
			snprintf(last, sizeof(last), "%s", job.names[i]);
		} else if (rc == -SOR_ERR_NOT_CONNECTED) {
			error = "Could not read the playlist";
		} else {
			error = write_error(errno);
		}
	}
	card_restore(remounted);
	if (error && done)
		snprintf(msg, sizeof(msg), "%s: %d of %d exported", error, done, job.n);
	else if (error)
		snprintf(msg, sizeof(msg), "%s", error);
	else if (!done)
		snprintf(msg, sizeof(msg), "Nothing new to export");
	else if (skipped)
		snprintf(msg, sizeof(msg), "Exported, %d entries left out", (int)skipped);
	else if (done == 1)
		snprintf(msg, sizeof(msg), "Exported \"%s\" to the card", last);
	else
		snprintf(msg, sizeof(msg), "Exported %d playlists to the card", done);
	ui_toast(msg);
	job_free();
}

static void overwrite_one(void *ctx)
{
	(void)ctx;
	run(true);
}

static void overwrite_picked(int idx, void *ctx)
{
	(void)ctx;
	if (idx == 1 || idx == 2)
		run(idx == 1);
}

/* Asks before anything on the card is replaced. */
static void start(void)
{
	char dir[2100], path[2600], msg[700];
	int exist = 0, first = 0;

	if (!card_present()) {
		ui_toast("No SD card");
		job_free();
		return;
	}
	playlist_dir(dir, sizeof(dir));
	for (int i = 0; i < job.n; i++) {
		target(path, sizeof(path), dir, i);
		if (!access(path, F_OK) && !exist++)
			first = i;
	}
	if (!exist) {
		run(true);
	} else if (job.n == 1) {
		target(path, sizeof(path), dir, first);
		snprintf(msg, sizeof(msg), "\"%s\" is already on the card", strrchr(path, '/') + 1);
		ui_confirm(msg, "Overwrite", overwrite_one, NULL);
	} else {
		snprintf(msg, sizeof(msg), "%d of %d playlists are already on the card", exist, job.n);
		ui_confirm_more(msg, "Overwrite", "Skip them", overwrite_picked, NULL);
	}
}

void plexport_one(const char *name)
{
	job_free();
	job.names = calloc(1, sizeof(char *));
	if (!job.names || !(job.names[0] = strdup(name))) {
		job_free();
		ui_toast("Out of memory");
		return;
	}
	job.n = 1;
	start();
}

void plexport_all(void)
{
	job_free();
	job.n = mpdc_playlists(&job.names);
	if (job.n <= 0) {
		ui_toast(job.n ? "Music service not running" : "No playlists to export");
		job.n = 0;
		return;
	}
	start();
}
