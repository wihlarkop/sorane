/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "opensky_ab.h"
#include "opensky_adaptive.h"
#include "opensky_smartmix.h"
#include "opensky_stats.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");
	assert(f);
	assert(fputs(text, f) >= 0);
	assert(!fclose(f));
}

static void adaptive(const char *path)
{
	static const uint8_t pixels[] = {
		72, 110, 192, 255, 72, 110, 192, 255,
		240, 240, 240, 255, 0, 0, 0, 255,
		72, 110, 192, 255, 72, 110, 192, 0,
	};
	uint32_t tint = 0;

	assert(opensky_adaptive_read(path) == SKY_DEFAULT);
	put(path, " \ttokyo-dusk\r\n");
	assert(opensky_adaptive_read(path) == SKY_TOKYO_DUSK);
	put(path, "alpine-dawn\n");
	assert(opensky_adaptive_read(path) == SKY_ALPINE_DAWN);
	put(path, "nordic-snow");
	assert(opensky_adaptive_read(path) == SKY_NORDIC_SNOW);
	put(path, "default\n");
	assert(opensky_adaptive_read(path) == SKY_DEFAULT);
	put(path, "nordic-snow\ninvalid\n");
	assert(opensky_adaptive_read(path) == SKY_DEFAULT);
	assert(opensky_adaptive_sample(pixels, sizeof(pixels), 2, 3, 8, &tint));
	assert(tint == 0xc06e48);
	assert(!opensky_adaptive_sample(pixels + 8, 8, 2, 1, 8, &tint));
	assert(!opensky_adaptive_sample(pixels, sizeof(pixels) - 1, 2, 3, 8, &tint));
	assert(!opensky_adaptive_sample(pixels, sizeof(pixels), 2, 3, 0, &tint));
	assert(opensky_adaptive_blend(0x808080, 0x808080) == 0x808080);
	assert(opensky_adaptive_blend(0x808080, 0xc06e48) == 0x8e7d76);
	assert(!unlink(path));
}

static struct tm date(int month, int day, int hour)
{
	struct tm tm = { .tm_year = 126, .tm_mon = month - 1, .tm_mday = day, .tm_hour = hour, .tm_isdst = -1 };
	assert(mktime(&tm) != (time_t)-1);
	return tm;
}

static void ledger(const char *path)
{
	struct tm sun = date(5, 31, 23), mon = date(6, 1, 0), tue = date(6, 2, 12), thu = date(6, 4, 12);
	struct opensky_stats stats = {0}, loaded = {0};
	struct opensky_stats_summary summary;
	char name[32], tmp[256];

	opensky_stats_record_tick(&stats, &sun, "Artist", "Album", "Album artist", 300);
	opensky_stats_record_tick(&stats, &mon, "Artist", "Album", "Album artist", 20);
	opensky_stats_record_tick(&stats, &tue, "Artist", "Album", "Album artist", 30);
	summary = opensky_stats_summary(&stats, &tue);
	assert(summary.total == 350 && summary.month_seconds == 50 && summary.week_seconds == 50);
	assert(summary.streak == 3 && summary.artist->night_seconds == 320 && summary.album->seconds == 350);
	assert(opensky_stats_summary(&stats, &thu).streak == 0);
	opensky_stats_record_tick(&stats, &thu, "Artist", "Album", "Album artist", 1);
	assert(opensky_stats_summary(&stats, &thu).streak == 1);

	for (unsigned i = 0; i < OPENSKY_STATS_CAP; i++) {
		snprintf(name, sizeof(name), "Act\t%u", i);
		opensky_stats_record_tick(&stats, &thu, name, name, "Album artist", i + 2);
	}
	assert(opensky_stats_find(&stats, SKY_ARTIST, "Artist", NULL));
	assert(!opensky_stats_find(&stats, SKY_ARTIST, "Act 0", NULL));
	assert(opensky_stats_find(&stats, SKY_ALBUM, "Act 63", "Album artist"));
	assert(!opensky_stats_find(&stats, SKY_ALBUM, "Act 63", "Different artist"));
	for (unsigned i = 0; i < OPENSKY_STATS_CAP; i++)
		assert(stats.entries[i].seconds);

	assert(opensky_stats_save(&stats, path));
	assert(opensky_stats_load(&loaded, path));
	assert(loaded.total == stats.total);
	assert(opensky_stats_find(&loaded, SKY_ALBUM, "Act 63", "Album artist")->seconds == 65);
	struct stat st;
	assert(!stat(path, &st) && st.st_size > 0 && st.st_size < 16384);
	snprintf(tmp, sizeof(tmp), "%s.new", path);
	assert(access(tmp, F_OK) != 0);
	assert(!mkdir(tmp, 0700));
	opensky_stats_record_tick(&stats, &thu, "Artist", NULL, NULL, 100);
	assert(!opensky_stats_save(&stats, path));
	assert(opensky_stats_load(&loaded, path) && loaded.total == stats.total - 100);
	assert(!rmdir(tmp));
	assert(opensky_stats_save(&stats, path));
	assert(opensky_stats_load(&loaded, path) && loaded.total == stats.total);
	put(path, "v1\t1\t2\n");
	assert(!opensky_stats_load(&loaded, path) && loaded.total == 0);
	assert(!unlink(path));
	assert(!mkdir(path, 0700));
	assert(!opensky_stats_save(&stats, path));
	assert(access(tmp, F_OK) != 0);
	assert(!rmdir(path));
}

static void mixes(void)
{
	struct tm night = date(5, 1, 23), day = date(6, 15, 14);
	struct opensky_stats stats = {0};
	struct opensky_mix mix = { .kind = MIX_RECENT };
	char uri[64];

	for (unsigned i = 0; i < 80; i++) {
		snprintf(uri, sizeof(uri), "dir/track%u.flac", i);
		opensky_smartmix_offer(&mix, &stats, uri, NULL, NULL, NULL, (long)i);
	}
	opensky_smartmix_offer(&mix, &stats, "https://remote.test/track.flac", NULL, NULL, NULL, 10000);
	opensky_smartmix_offer(&mix, &stats, "dir/track79.flac", NULL, NULL, NULL, 10000);
	assert(mix.count == OPENSKY_MIX_CAP);
	assert(!strcmp(mix.tracks[0].uri, "dir/track79.flac") && mix.tracks[0].score == 79);
	assert(mix.tracks[mix.count - 1].score == 56);

	opensky_stats_record_tick(&stats, &night, "Artist", "Album", "Artist", 60);
	opensky_stats_record_tick(&stats, &day, "New", "New", "New", 300);
	for (int kind = MIX_HEAVY; kind < MIX_COUNT; kind++) {
		mix = (struct opensky_mix){ .kind = kind, .day = opensky_stats_day(&day) };
		opensky_smartmix_offer(&mix, &stats, "old.flac", "Artist", "Album", "Artist", 1);
		opensky_smartmix_offer(&mix, &stats, "new.flac", "New", "New", "New", 2);
		opensky_smartmix_offer(&mix, &stats, "unknown.flac", "Third", NULL, NULL, 3);
		assert(mix.count == (kind == MIX_HEAVY ? 2u : 1u));
		assert(!strcmp(mix.tracks[0].uri, kind == MIX_HEAVY ? "new.flac" : "old.flac"));
	}
}

static void ab(const char *path)
{
	struct opensky_ab loop = {0};
	struct opensky_bookmark mark;
	unsigned target;

	assert(!opensky_ab_cycle(&loop, -1, 2000, 20000));
	assert(!opensky_ab_cycle(&loop, 10, 19500, 20000));
	assert(opensky_ab_cycle(&loop, 10, 2000, 20000) && loop.mode == AB_A_SET);
	assert(!opensky_ab_cycle(&loop, 10, 1000, 20000) && loop.mode == AB_A_SET);
	assert(!opensky_ab_cycle(&loop, 10, 2500, 20000) && loop.mode == AB_A_SET);
	assert(opensky_ab_cycle(&loop, 10, 3500, 20000) && loop.mode == AB_LOOPING);
	assert(!opensky_ab_target(&loop, 3499, &target));
	assert(opensky_ab_target(&loop, 3500, &target) && target == 2000);
	assert(opensky_ab_cycle(&loop, 10, 3900, 20000) && loop.mode == AB_OFF);
	assert(opensky_ab_cycle(&loop, 10, 2000, 20000));
	opensky_ab_track(&loop, true, 11);
	assert(loop.mode == AB_OFF && !opensky_ab_target(&loop, 5000, &target));
	assert(opensky_ab_cycle(&loop, 11, 2000, 20000));
	opensky_ab_track(&loop, false, 11);
	assert(loop.mode == AB_OFF);
	assert(!opensky_bookmark_read(path, &mark));
	assert(opensky_bookmark_write(path, "Album/01.flac", 2501));
	assert(opensky_bookmark_read(path, &mark) && mark.position_ms == 2501);
	assert(!strcmp(mark.uri, "Album/01.flac"));
	assert(opensky_bookmark_write(path, "Album/02.flac", 0));
	assert(opensky_bookmark_read(path, &mark) && !mark.position_ms);
	assert(!strcmp(mark.uri, "Album/02.flac"));
	put(path, "-1\nAlbum/01.flac");
	assert(!opensky_bookmark_read(path, &mark));
	assert(!unlink(path));
}

int main(void)
{
	char dir[] = "opensky-v12-test.XXXXXX", path[128];

	assert(mkdtemp(dir));
	snprintf(path, sizeof(path), "%s/sky.preset", dir);
	adaptive(path);
	snprintf(path, sizeof(path), "%s/stats.tsv", dir);
	ledger(path);
	mixes();
	snprintf(path, sizeof(path), "%s/track.bookmark", dir);
	ab(path);
	assert(!rmdir(dir));
	puts("Open Sky v1.2 host tests passed");
	return 0;
}
