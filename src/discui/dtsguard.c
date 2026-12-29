/* DTS-CD audio in a PCM WAV plays as full-scale noise. A worker reads the start of
 * each .wav (or .cue track) before it plays; DTS songs are removed from the queue. */
#include "dtsguard.h"
#include "mpdc.h"
#include "ui.h"
#include "lang.h"

#include <sorane/dts_detect.h>

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define CACHE 32
#define JOBS 8
#define WATCH 3
#define CHUNK 32768
#define HEAD_BYTES (256 * 1024)
#define HEARD_BYTES (64 * 1024)
#define MAX_BYTES (4 * 1024 * 1024)

enum verdict { V_UNKNOWN, V_CLEAN, V_DTS };

struct entry {
	char *path;
	enum verdict v;
};

static pthread_t thread;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static struct entry cache[CACHE];
static int cache_next;
static char *jobs[JOBS], *busy;
static int n_jobs;
static unsigned generation;

static struct watched {
	int id;
	char *path;
	char title[256];
} watched[WATCH];

static struct {
	int id, pos;
	char *path;
} pending = { -1, -1, NULL };

static uint32_t le32(const uint8_t *p)
{
	return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static bool has_suffix(const char *s, size_t len, const char *suffix)
{
	size_t n = strlen(suffix);

	return len >= n && !strncasecmp(s + len - n, suffix, n);
}

/* Regular files only: a card may name a pipe or a device, which would block the worker. */
static FILE *open_file(const char *path)
{
	int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	struct stat st;
	FILE *f;

	if (fd < 0)
		return NULL;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || !(f = fdopen(fd, "rb"))) {
		close(fd);
		return NULL;
	}
	return f;
}

static int cue_track(const char *path)
{
	const char *slash = strrchr(path, '/');

	if (!slash || !has_suffix(path, slash - path, ".cue") || strncmp(slash + 1, "track", 5))
		return 0;
	return atoi(slash + 6);
}

static bool guarded(const char *path)
{
	return has_suffix(path, strlen(path), ".wav") || cue_track(path) > 0;
}

/* The audio file a "x.cue/trackNNNN" path plays from. */
static bool cue_file(const char *path, char *out, size_t len)
{
	char cue[2048], line[1024], file[1024] = "";
	int want = cue_track(path), dir;
	FILE *f;

	snprintf(cue, sizeof(cue), "%.*s", (int)(strrchr(path, '/') - path), path);
	if (!(f = open_file(cue)))
		return false;
	while (fgets(line, sizeof(line), f)) {
		char *p = line + strspn(line, " \t\xef\xbb\xbf");

		if (!strncasecmp(p, "FILE ", 5)) {
			p += 5 + strspn(p + 5, " ");
			char *end = *p == '"' ? strchr(++p, '"') : strpbrk(p, " \r\n");
			if (end)
				*end = 0;
			snprintf(file, sizeof(file), "%s", p);
		} else if (!strncasecmp(p, "TRACK ", 6) && atoi(p + 6) == want) {
			break;
		}
	}
	fclose(f);
	if (!file[0])
		return false;
	dir = (int)(strrchr(cue, '/') - cue);
	snprintf(out, len, "%.*s/%s", dir, cue, file);
	return true;
}

/* Position f at the samples of a 16-bit stereo PCM WAV. */
static bool wav_data(FILE *f, uint32_t *size)
{
	uint8_t h[40];
	bool pcm = false;

	if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4))
		return false;
	for (int i = 0; i < 64 && fread(h, 1, 8, f) == 8; i++) {
		uint32_t n = le32(h + 4), used = 0;

		if (!memcmp(h, "data", 4)) {
			*size = n;
			return pcm;
		}
		if (!memcmp(h, "fmt ", 4) && n >= 16) {
			used = n < sizeof(h) ? n : sizeof(h);
			if (fread(h, 1, used, f) != used)
				return false;
			int fmt = h[0] | h[1] << 8;
			pcm = (fmt == 1 || fmt == 0xFFFE) && h[2] == 2 && h[3] == 0 && h[14] == 16 && h[15] == 0;
		}
		if (n > INT32_MAX || fseek(f, (long)(n - used + (n & 1)), SEEK_CUR))
			return false;
	}
	return false;
}

/* Reads the first HEAD_BYTES; keeps going through silence or a lone sync word. */
static enum verdict scan_file(const char *path)
{
	static uint8_t buf[CHUNK];
	struct sor_dts_detector d;
	enum sor_dts_status st = SOR_DTS_NONE;
	char real[2048];
	uint32_t size = 0, total = 0, heard = 0;
	FILE *f;

	if (cue_track(path)) {
		if (!cue_file(path, real, sizeof(real)))
			return V_CLEAN;
		path = real;
	}
	if (!(f = open_file(path)))
		return V_CLEAN;
	if (!wav_data(f, &size)) {
		fclose(f);
		return V_CLEAN;
	}
	sor_dts_init(&d);
	while (total < size && total < MAX_BYTES) {
		size_t want = size - total < CHUNK ? size - total : CHUNK;
		size_t n = fread(buf, 1, want, f);

		if (!n)
			break;
		st = sor_dts_feed(&d, buf, n);
		if (st == SOR_DTS_DETECTED)
			break;
		total += n;
		if (heard || buf[0] || memcmp(buf, buf + 1, n - 1))
			heard += n;
		if (total >= HEAD_BYTES && heard >= HEARD_BYTES && st == SOR_DTS_NONE)
			break;
	}
	if (st != SOR_DTS_DETECTED)
		st = sor_dts_finish(&d);
	fclose(f);
	return st == SOR_DTS_DETECTED ? V_DTS : V_CLEAN;
}

static struct entry *cached(const char *path)
{
	for (int i = 0; i < CACHE; i++)
		if (cache[i].path && !strcmp(cache[i].path, path))
			return &cache[i];
	return NULL;
}

static void *worker(void *arg)
{
	(void)arg;
	pthread_mutex_lock(&mu);
	for (;;) {
		while (!n_jobs)
			pthread_cond_wait(&cv, &mu);
		busy = jobs[0];
		memmove(jobs, jobs + 1, --n_jobs * sizeof(*jobs));
		unsigned gen = generation;
		pthread_mutex_unlock(&mu);
		enum verdict v = scan_file(busy);
		pthread_mutex_lock(&mu);
		if (gen == generation) {
			struct entry *e = &cache[cache_next++ % CACHE];
			free(e->path);
			e->path = busy;
			e->v = v;
		} else {
			free(busy);
		}
		busy = NULL;
		loop_wake();
	}
	return NULL;
}

/* Verdict for path, queueing a scan if there is none yet. */
static enum verdict verdict(const char *path, bool urgent)
{
	enum verdict v = V_UNKNOWN;
	struct entry *e;
	int i = 0;

	if (!path || !guarded(path))
		return V_CLEAN;
	pthread_mutex_lock(&mu);
	if ((e = cached(path))) {
		v = e->v;
	} else if (!busy || strcmp(busy, path)) {
		while (i < n_jobs && strcmp(jobs[i], path))
			i++;
		if (i == n_jobs || urgent) {
			char *p = i < n_jobs ? jobs[i] : strdup(path);
			if (i < n_jobs)
				memmove(jobs + i, jobs + i + 1, (--n_jobs - i) * sizeof(*jobs));
			if (n_jobs == JOBS)
				free(jobs[--n_jobs]);
			if (p) {
				int at = urgent ? 0 : n_jobs;
				memmove(jobs + at + 1, jobs + at, (n_jobs - at) * sizeof(*jobs));
				jobs[at] = p;
				n_jobs++;
				pthread_cond_signal(&cv);
			} else {
				v = V_CLEAN;
			}
		}
	}
	pthread_mutex_unlock(&mu);
	return v;
}

/* Queue entry at pos: its id, file path and title. */
static int song_at(int pos, char **path, char *title, size_t len)
{
	struct mpd_connection *c = mpdc();
	struct mpd_song *s;
	int id;

	*path = NULL;
	if (!c || pos < 0)
		return -1;
	if (!(s = mpd_run_get_queue_song_pos(c, pos))) {
		mpdc_check("playlistinfo");
		return -1;
	}
	id = mpd_song_get_id(s);
	*path = mpdc_path_for_uri(mpd_song_get_uri(s));
	if (title) {
		const char *t = mpd_song_get_tag(s, MPD_TAG_TITLE, 0), *slash = strrchr(mpd_song_get_uri(s), '/');
		snprintf(title, len, "%s", t ? t : slash ? slash + 1 : mpd_song_get_uri(s));
	}
	mpd_song_free(s);
	return id;
}

void dtsguard_cancel(void)
{
	free(pending.path);
	pending.path = NULL;
	pending.id = pending.pos = -1;
}

static bool drop(int id, const char *title)
{
	struct mpd_connection *c = mpdc();
	char msg[320];

	if (!c || !mpd_run_delete_id(c, id))
		return mpdc_check("deleteid");
	/* queue positions no longer match a loaded playlist */
	mpdc_set_origin("");
	snprintf(msg, sizeof(msg), tr("Skipped DTS-CD: %.80s"), title);
	ui_toast(msg);
	return true;
}

bool dtsguard_play(int pos)
{
	struct mpd_connection *c = mpdc();
	struct mpd_status *s;
	char title[256], *path;
	int len, id;

	dtsguard_cancel();
	if (!c || !(s = mpd_run_status(c)))
		return mpdc_check("status");
	len = mpd_status_get_queue_length(s);
	if (pos < 0 && len) {
		pos = mpd_status_get_song_pos(s);
		if (pos < 0)
			pos = mpd_status_get_random(s) ? (int)(mono_ms() % len) : 0;
	}
	mpd_status_free(s);
	/* every DTS song removed lets the next one slide into pos */
	for (; len > 0 && pos >= 0 && pos < len; len--) {
		if ((id = song_at(pos, &path, title, sizeof(title))) < 0)
			return false;
		switch (verdict(path, true)) {
		case V_UNKNOWN:
			pending.id = id;
			pending.pos = pos;
			pending.path = path;
			return true;
		case V_CLEAN:
			free(path);
			return (c = mpdc()) && mpd_run_play_pos(c, pos) ? true : mpdc_check("play");
		case V_DTS:
			free(path);
			if (!drop(id, title))
				return false;
			break;
		}
	}
	return true;
}

bool dtsguard_takes(int pos)
{
	char *path;
	bool take;

	dtsguard_cancel();
	if (song_at(pos, &path, NULL, 0) < 0)
		return false;
	take = verdict(path, true) != V_CLEAN;
	free(path);
	if (take)
		dtsguard_play(pos);
	return take;
}

/* Remove watched songs whose scan said DTS. */
static void enforce(void)
{
	for (int i = 0; i < WATCH; i++) {
		struct watched *w = &watched[i];
		int id = w->id;

		if (id < 0 || verdict(w->path, false) != V_DTS)
			continue;
		w->id = -1;
		if (id != pending.id)
			drop(id, w->title);
	}
}

void dtsguard_watch(int song_pos, int next_pos)
{
	const int pos[WATCH] = { song_pos, next_pos, song_pos > 0 ? song_pos - 1 : -1 };

	for (int i = 0; i < WATCH; i++) {
		struct watched *w = &watched[i];

		free(w->path);
		w->id = song_at(pos[i], &w->path, w->title, sizeof(w->title));
		if (w->id >= 0)
			verdict(w->path, false);
	}
	enforce();
}

void dtsguard_poll(void)
{
	if (pending.id >= 0) {
		enum verdict v = verdict(pending.path, true);

		if (v == V_CLEAN) {
			struct mpd_connection *c = mpdc();
			if (!c || !mpd_run_play_id(c, pending.id)) {
				mpdc_check("playid");
				ui_toast("Could not start playback");
			}
			dtsguard_cancel();
		} else if (v == V_DTS) {
			dtsguard_play(pending.pos);
		}
	}
	enforce();
}

/* The files may have changed. */
void dtsguard_flush(void)
{
	pthread_mutex_lock(&mu);
	for (int i = 0; i < CACHE; i++) {
		free(cache[i].path);
		cache[i].path = NULL;
	}
	generation++;
	pthread_mutex_unlock(&mu);
}

void dtsguard_init(void)
{
	for (int i = 0; i < WATCH; i++)
		watched[i].id = -1;
	pthread_create(&thread, NULL, worker, NULL);
}
