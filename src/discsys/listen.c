#include "discsys.h"

#include <disc/cardio.h>
#include <disc/paths.h>
#include <disc/settings.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

static char *track_uri, *raw_uri, *track_artist, *track_album, *track_title;
static unsigned duration;
static gint64 heard, last_tick;
static time_t started;
static bool was_playing;

void __attribute__((weak)) listen_counted(const char *uri, const char *artist, const char *album, const char *title, unsigned duration_s, unsigned heard_s)
{
	(void)uri; (void)artist; (void)album; (void)title; (void)duration_s; (void)heard_s;
}

static char *field(const char *s)
{
	char *copy = g_strdup(s ? s : ""), *p;

	for (p = copy; *p; p++)
		if (*p == '\t' || *p == '\n' || *p == '\r')
			*p = ' ';
	return copy;
}

static void finish(void)
{
	struct tm tm;
	time_t now = time(NULL);
	struct tm current;
	unsigned seconds = heard / G_USEC_PER_SEC;
	bool enabled = set_get_bool("play.listen_recording");
	bool scrobble = set_get_bool("scrobble.enabled");
	bool counted = (enabled || scrobble) && duration > 30 && seconds >= MIN(duration / 2, 240u);
	char *dir, *path;
	FILE *f;

	if (counted)
		listen_counted(track_uri, track_artist, track_album, track_title, duration, seconds);
	if (enabled && seconds >= 5 && localtime_r(&started, &tm) && tm.tm_year + 1900 >= 2024 &&
	    localtime_r(&now, &current) && current.tm_year + 1900 >= 2024 && library_mounted()) {
		errno = 0;
		bool remounted = disc_card_writable();
		int err = 0;

		if (!remounted && errno) {
			logmsg(LOG_WARNING, "listen: remount rw: %s", strerror(errno));
		} else {
			dir = g_build_filename(disc_music_root(), ".discfw", "listening", NULL);
			if (g_mkdir_with_parents(dir, 0755) != 0) {
				err = errno;
				logmsg(LOG_WARNING, "listen: mkdir %s: %s", dir, strerror(err));
			} else {
				char month[16];

				strftime(month, sizeof(month), "%Y-%m.tsv", &tm);
				path = g_build_filename(dir, month, NULL);
				if ((f = fopen(path, "a"))) {
					if (fprintf(f, "%lld\t%u\t%d\t%s\t%s\t%s\t%s\n", (long long)started, seconds, counted,
						    track_uri, track_artist, track_album, track_title) < 0)
						err = errno;
					if (fflush(f) && !err)
						err = errno;
					if (fsync(fileno(f)) && !err)
						err = errno;
					if (fclose(f) && !err)
						err = errno;
					if (err) {
						logmsg(LOG_WARNING, "listen: write %s: %s", path, strerror(err));
					} else {
						int dfd = open(dir, O_RDONLY | O_DIRECTORY);
						if (dfd >= 0) {
							(void)fsync(dfd);
							close(dfd);
						}
					}
				} else {
					err = errno;
					logmsg(LOG_WARNING, "listen: open %s: %s", path, strerror(err));
				}
				g_free(path);
			}
			g_free(dir);
		}
		disc_card_restore(remounted);
	}
	g_clear_pointer(&track_uri, g_free);
	g_clear_pointer(&raw_uri, g_free);
	g_clear_pointer(&track_artist, g_free);
	g_clear_pointer(&track_album, g_free);
	g_clear_pointer(&track_title, g_free);
	heard = 0;
}

void listen_update(const char *uri, const char *artist, const char *album, const char *title, unsigned duration_s, bool playing, bool song_changed_or_seek)
{
	gint64 now = g_get_monotonic_time();
	bool changed = track_uri && (!uri || strcmp(raw_uri, uri));

	if (track_uri && was_playing && (!song_changed_or_seek || changed))
		heard += now - last_tick;
	if (changed)
		finish();
	if (uri && !track_uri) {
		raw_uri = g_strdup(uri);
		track_uri = field(uri);
		track_artist = field(artist);
		track_album = field(album);
		track_title = field(title);
		duration = duration_s;
		started = time(NULL);
	}
	last_tick = now;
	was_playing = playing;
}
