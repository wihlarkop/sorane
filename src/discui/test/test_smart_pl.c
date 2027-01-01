/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "check.h"
#include "smart_pl.h"

#include <disc/m3u.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static time_t make_utc(int year, int mon, int day, int hour)
{
	struct tm tm = { 0 };
	char *old_tz = getenv("TZ");
	char saved[64] = "";
	time_t t;

	if (old_tz)
		snprintf(saved, sizeof(saved), "%s", old_tz);
	setenv("TZ", "UTC0", 1);
	tzset();
	tm.tm_year = year - 1900;
	tm.tm_mon = mon - 1;
	tm.tm_mday = day;
	tm.tm_hour = hour;
	t = mktime(&tm);
	if (old_tz)
		setenv("TZ", saved, 1);
	else
		unsetenv("TZ");
	tzset();
	return t;
}

static void test_rule_metadata(void)
{
	CHECK(smart_pl_rule_count() == 6);
	for (int i = 0; i < smart_pl_rule_count(); i++) {
		const struct smart_pl_rule_info *info = smart_pl_rule_info((enum smart_pl_rule)i);
		CHECK(info != NULL);
		CHECK(info->rule == (enum smart_pl_rule)i);
		CHECK(info->id && info->id[0]);
		CHECK(info->name && info->name[0]);
		CHECK(info->desc && info->desc[0]);
		CHECK(info->default_playlist_name && info->default_playlist_name[0]);
	}
	CHECK(smart_pl_rule_info((enum smart_pl_rule)99) == NULL);
	CHECK(!strcmp(smart_pl_status_name(SMART_PL_DONE), "DONE"));
	CHECK(!strcmp(smart_pl_status_name(SMART_PL_EMPTY), "EMPTY"));
	CHECK(!strcmp(smart_pl_status_name(SMART_PL_CANCELLED), "CANCELLED"));
	CHECK(!strcmp(smart_pl_status_name(SMART_PL_FAILED), "FAILED"));
	CHECK(!strcmp(smart_pl_status_name(SMART_PL_UNAVAILABLE), "UNAVAILABLE"));
}

static void test_60k_recently_added_heap(void)
{
	struct smart_pl_builder b;
	struct smart_pl_list list = { 0 };
	struct smart_pl_opts opts = { .max_tracks = SMART_PL_MAX_TRACKS };
	char uri[64], title[64];

	CHECK(smart_pl_begin(&b, SMART_PL_RECENTLY_ADDED, &opts));
	for (int i = 0; i < 60000; i++) {
		/* Scramble timestamps so min-heap must evict older entries continuously. */
		int64_t ts = 1700000000LL + ((int64_t)((i * 7919) % 60000));
		snprintf(uri, sizeof(uri), "lib/%05d.flac", i);
		snprintf(title, sizeof(title), "Track %d", i);
		struct smart_pl_song s = {
			.uri = uri,
			.title = title,
			.artist = "Artist",
			.album = "Album",
			.duration_ms = 200000u,
			.last_modified = ts,
		};
		CHECK(smart_pl_feed(&b, &s));
		CHECK(b.count <= SMART_PL_MAX_TRACKS);
	}
	CHECK(smart_pl_finish(&b, &list) == SMART_PL_DONE);
	CHECK(list.scanned == 60000u);
	CHECK(list.matched == 60000u);
	CHECK(list.count == SMART_PL_MAX_TRACKS);
	for (int i = 0; i < list.count; i++) {
		int64_t expected_ts = 1700000000LL + (59999 - i);
		CHECK(list.entries[i].timestamp == expected_ts);
	}
	smart_pl_list_free(&list);
}

static void test_predicates_and_90s_hires_quick(void)
{
	struct smart_pl_builder b;
	struct smart_pl_list list = { 0 };
	struct smart_pl_opts opts = { .max_tracks = 50, .seed = 12345ULL };

	/* Hi-Res: .flac, .wav, .wv, .aiff, or >= 24-bit / > 48kHz. */
	const struct smart_pl_song hires_cases[] = {
		{ .uri = "a/song1.FLAC", .format = "44100:16:2" },
		{ .uri = "a/song2.wav" },
		{ .uri = "a/song3.wv" },
		{ .uri = "a/song4.aiff" },
		{ .uri = "a/song5.m4a", .format = "96000:24:2" },
		{ .uri = "a/song6.ogg", .format = "88200:16:2" },
		{ .uri = "a/song7.mp3", .format = "44100:16:2" },
		{ .uri = "a/song8.opus", .sample_rate = 48000, .bits = 16 },
	};
	CHECK(smart_pl_begin(&b, SMART_PL_HIRES, &opts));
	for (size_t i = 0; i < sizeof(hires_cases) / sizeof(hires_cases[0]); i++)
		CHECK(smart_pl_feed(&b, &hires_cases[i]));
	CHECK(smart_pl_finish(&b, &list) == SMART_PL_DONE);
	CHECK(list.count == 6);
	smart_pl_list_free(&list);

	/* Quick tracks: > 0 and <= 180000 ms. */
	const struct smart_pl_song quick_cases[] = {
		{ .uri = "q/zero.mp3", .duration_ms = 0 },
		{ .uri = "q/short.mp3", .duration_ms = 45000 },
		{ .uri = "q/edge.mp3", .duration_ms = 180000 },
		{ .uri = "q/over.mp3", .duration_ms = 180001 },
	};
	CHECK(smart_pl_begin(&b, SMART_PL_QUICK_TRACKS, &opts));
	for (size_t i = 0; i < sizeof(quick_cases) / sizeof(quick_cases[0]); i++)
		CHECK(smart_pl_feed(&b, &quick_cases[i]));
	CHECK(smart_pl_finish(&b, &list) == SMART_PL_DONE);
	CHECK(list.count == 2);
	smart_pl_list_free(&list);

	/* 90s Throwback: 1990..1999. */
	const struct smart_pl_song nineties_cases[] = {
		{ .uri = "y/89.mp3", .date = "1989" },
		{ .uri = "y/90.mp3", .date = "1990" },
		{ .uri = "y/94.mp3", .date = "1994-05-12" },
		{ .uri = "y/99.mp3", .date = "1999" },
		{ .uri = "y/00.mp3", .date = "2000" },
		{ .uri = "y/none.mp3", .date = "" },
	};
	CHECK(smart_pl_begin(&b, SMART_PL_90S, &opts));
	for (size_t i = 0; i < sizeof(nineties_cases) / sizeof(nineties_cases[0]); i++)
		CHECK(smart_pl_feed(&b, &nineties_cases[i]));
	CHECK(smart_pl_finish(&b, &list) == SMART_PL_DONE);
	CHECK(list.count == 3);
	smart_pl_list_free(&list);
}

static void test_listening_history_favs_and_gems(void)
{
	char tmpdir[] = "/tmp/smart_pl_test_XXXXXX";
	char tsv_path[512];
	time_t now = make_utc(2026, 6, 15, 12);
	FILE *f;

	CHECK(mkdtemp(tmpdir) != NULL);
	snprintf(tsv_path, sizeof(tsv_path), "%s/2026-06.tsv", tmpdir);
	f = fopen(tsv_path, "w");
	CHECK(f != NULL);
	if (f) {
		/* Played 2d ago, counted=1 -> excluded from both 7d favs and 30d gems. */
		fprintf(f, "%lld\t180\t1\tfav/played_2d.flac\tArt\tAlb\tT1\n", (long long)(now - 2 * 86400));
		/* Played 2d ago, counted=0 -> kept in 7d unplayed favs, excluded from 30d gems. */
		fprintf(f, "%lld\t10\t0\tfav/skipped_2d.flac\tArt\tAlb\tT2\n", (long long)(now - 2 * 86400));
		/* Played 10d ago, counted=1 -> kept in 7d unplayed favs, excluded from 30d gems. */
		fprintf(f, "%lld\t200\t1\tfav/played_10d.flac\tArt\tAlb\tT3\n", (long long)(now - 10 * 86400));
		fclose(f);
	}

	const char *favs[] = {
		"fav/played_2d.flac",
		"fav/skipped_2d.flac",
		"fav/played_10d.flac",
		"fav/never.flac",
	};
	struct smart_pl_opts opts = {
		.max_tracks = 10,
		.now = now,
		.listening_dir = tmpdir,
		.seed = 42ULL,
	};
	char **out_uris = NULL;
	int out_n = 0;

	CHECK(smart_pl_filter_favs(favs, 4, &opts, &out_uris, &out_n) == SMART_PL_DONE);
	CHECK(out_n == 3);
	CHECK(!strcmp(out_uris[0], "fav/skipped_2d.flac"));
	CHECK(!strcmp(out_uris[1], "fav/played_10d.flac"));
	CHECK(!strcmp(out_uris[2], "fav/never.flac"));
	for (int i = 0; i < out_n; i++)
		free(out_uris[i]);
	free(out_uris);

	/* Forgotten Gems excludes all 3 URIs seen in 30-day TSV. */
	struct smart_pl_builder b;
	struct smart_pl_list gems = { 0 };
	CHECK(smart_pl_begin(&b, SMART_PL_FORGOTTEN_GEMS, &opts));
	for (int i = 0; i < 4; i++) {
		struct smart_pl_song s = { .uri = favs[i], .title = "Song" };
		CHECK(smart_pl_feed(&b, &s));
	}
	CHECK(smart_pl_finish(&b, &gems) == SMART_PL_DONE);
	CHECK(gems.count == 1);
	CHECK(!strcmp(gems.entries[0].uri, "fav/never.flac"));
	smart_pl_list_free(&gems);

	/* Graceful degradation when listening dir is absent. */
	opts.listening_dir = "/tmp/nonexistent_smart_pl_dir_xyz";
	CHECK(smart_pl_filter_favs(favs, 4, &opts, &out_uris, &out_n) == SMART_PL_DONE);
	CHECK(out_n == 4);
	for (int i = 0; i < out_n; i++)
		free(out_uris[i]);
	free(out_uris);

	/* Empty favorites returns SMART_PL_EMPTY. */
	CHECK(smart_pl_filter_favs(NULL, 0, &opts, &out_uris, &out_n) == SMART_PL_EMPTY);

	/* Save M3U test. */
	struct smart_pl_entry e = { .uri = "fav/never.flac", .title = "Never" };
	struct smart_pl_list save_list = { .entries = &e, .count = 1, .cap = 1, .status = SMART_PL_DONE };
	char m3u_path[512];
	snprintf(m3u_path, sizeof(m3u_path), "%s/SmartMix.m3u", tmpdir);
	CHECK(smart_pl_save_m3u(&save_list, tmpdir, "SmartMix", false) == SMART_PL_DONE);
	CHECK(smart_pl_save_m3u(&save_list, tmpdir, "SmartMix", false) == SMART_PL_FAILED);
	CHECK(smart_pl_save_m3u(&save_list, tmpdir, "SmartMix", true) == SMART_PL_DONE);
	CHECK(smart_pl_save_m3u(&save_list, tmpdir, "bad/name", false) == SMART_PL_FAILED);
	CHECK(m3u_count(m3u_path) == 1);

	unlink(m3u_path);
	unlink(tsv_path);
	rmdir(tmpdir);
}

static void test_cancellation_and_mpddb(void)
{
	struct smart_pl_builder b;
	struct smart_pl_list list = { 0 };
	volatile bool cancel = false;
	struct smart_pl_opts opts = { .max_tracks = 200, .seed = 7ULL, .cancel = &cancel };

	CHECK(smart_pl_begin(&b, SMART_PL_QUICK_TRACKS, &opts));
	for (int i = 0; i < 2000; i++) {
		char uri[32];
		snprintf(uri, sizeof(uri), "t/%d.mp3", i);
		struct smart_pl_song s = { .uri = uri, .duration_ms = 60000u };
		if (i == 500)
			cancel = true;
		if (!smart_pl_feed(&b, &s))
			break;
	}
	CHECK(smart_pl_finish(&b, &list) == SMART_PL_CANCELLED);
	CHECK(list.count == 0 && list.entries == NULL);

	static const char db[] =
		"info_begin\nformat: 2\ninfo_end\n"
		"directory: Rock\nbegin: Rock\n"
		"song_begin: a.mp3\nDate: 1995\nTime: 120.0\nsong_end\n"
		"song_begin: b.flac\nDate: 2022\nTime: 300.0\nFormat: 96000:24:2\nsong_end\n"
		"end: Rock\n";
	FILE *f = fmemopen((void *)db, strlen(db), "r");
	CHECK(f != NULL);
	CHECK(smart_pl_build_from_mpddb(SMART_PL_90S, NULL, f, &list) == SMART_PL_DONE);
	fclose(f);
	CHECK(list.count == 1 && !strcmp(list.entries[0].uri, "Rock/a.mp3"));
	smart_pl_list_free(&list);
}

int main(void)
{
	test_rule_metadata();
	test_60k_recently_added_heap();
	test_predicates_and_90s_hires_quick();
	test_listening_history_favs_and_gems();
	test_cancellation_and_mpddb();
	CHECK_DONE();
}
