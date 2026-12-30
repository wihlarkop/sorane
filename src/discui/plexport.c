/* "Export to card": Playlists/<name>.m3u8 with paths relative to that folder, as plimport.c reads them back. */
#include "mpdc.h"
#include "cardio.h"
#include "ui.h"
#include "lang.h"

#include <dirent.h>
#include <disc/paths.h>
#include <errno.h>
#include <sorane/m3u_export.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define NAME_MAX_BYTES 200

static struct {
	char **names;
	char **targets;
	int n;
} job;

static void job_free(void)
{
	for (int i = 0; i < job.n; i++) {
		free(job.names[i]);
		if (job.targets)
			free(job.targets[i]);
	}
	free(job.names);
	free(job.targets);
	job.names = NULL;
	job.targets = NULL;
	job.n = 0;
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

static bool stem_taken(int idx, const char *cand)
{
	for (int i = 0; i < idx; i++)
		if (!strcasecmp(job.targets[i], cand))
			return true;
	return false;
}

static bool prepare_targets(void)
{
	job.targets = calloc((size_t)job.n, sizeof(char *));
	if (!job.targets)
		return false;
	for (int i = 0; i < job.n; i++) {
		char base[256], cand[280];

		file_name(base, sizeof(base), job.names[i]);
		snprintf(cand, sizeof(cand), "%s", base);
		for (int suffix = 2; stem_taken(i, cand); suffix++)
			snprintf(cand, sizeof(cand), "%s (%d)", base, suffix);
		job.targets[i] = strdup(cand);
		if (!job.targets[i])
			return false;
	}
	return true;
}

/* Names that differ only in case, replaced characters, or existing " (N)" suffixes must not overwrite each other. */
static void target(char *out, size_t len, const char *dir, int idx)
{
	snprintf(out, len, "%s/%s.m3u8", dir, job.targets[idx]);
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
	if (!prepare_targets()) {
		job_free();
		ui_toast("Out of memory");
		return;
	}
	ui_busy("Exporting…");
	errno = 0;
	remounted = card_writable();
	if (!remounted && errno)
		error = card_write_error(errno);
	else {
		playlist_dir(dir, sizeof(dir));
		if (mkdir(dir, 0755) && errno != EEXIST)
			error = card_write_error(errno);
		else if (lstat(dir, &st) || !S_ISDIR(st.st_mode))
			error = "Playlists on the card is not a folder";
	}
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
			error = card_write_error(errno);
		}
	}
	card_restore(remounted);
	if (error && done)
		snprintf(msg, sizeof(msg), tr("%s: %d of %d exported"), tr(error), done, job.n);
	else if (error)
		snprintf(msg, sizeof(msg), "%s", tr(error));
	else if (!done)
		snprintf(msg, sizeof(msg), "Nothing new to export");
	else if (skipped)
		snprintf(msg, sizeof(msg), tr("Exported, %d entries left out"), (int)skipped);
	else if (done == 1)
		snprintf(msg, sizeof(msg), tr("Exported \"%s\" to the card"), last);
	else
		snprintf(msg, sizeof(msg), tr("Exported %d playlists to the card"), done);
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
	if (!prepare_targets()) {
		job_free();
		ui_toast("Out of memory");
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
		snprintf(msg, sizeof(msg), tr("\"%s\" is already on the card"), strrchr(path, '/') + 1);
		ui_confirm(msg, "Overwrite", overwrite_one, NULL);
	} else {
		snprintf(msg, sizeof(msg), tr("%d of %d playlists are already on the card"), exist, job.n);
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
