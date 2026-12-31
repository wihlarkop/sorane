/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "check.h"
#include "wrapped.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void make_tmp_dir(char *buf, size_t cap)
{
	snprintf(buf, cap, "/tmp/discui-wrapped-XXXXXX");
	CHECK(mkdtemp(buf) != NULL);
}

static void write_file_str(const char *path, const char *content)
{
	FILE *f = fopen(path, "w");
	CHECK(f != NULL);
	if (f) {
		fputs(content, f);
		fclose(f);
	}
}

static time_t utc_time(int year, int mon, int day, int hour, int min, int sec)
{
	struct tm tm = {
		.tm_year = year - 1900,
		.tm_mon = mon - 1,
		.tm_mday = day,
		.tm_hour = hour,
		.tm_min = min,
		.tm_sec = sec,
	};
	return mktime(&tm);
}

static void test_missing_and_unset_clock(void)
{
	struct wrapped_summary s;

	wrapped_aggregate_dir("/tmp/does-not-exist-wrapped-dir", WRAPPED_ALL,
			      utc_time(2027, 1, 15, 12, 0, 0), &s);
	CHECK(s.status == SOR_DONE);
	CHECK(!s.has_data);
	CHECK(!s.clock_unset);
	CHECK(!strcmp(s.archetype, "Fresh Listener"));

	/* Unset clock (< 2024): Month/Year return SOR_UNAVAILABLE + clock_unset, All Time still succeeds. */
	wrapped_aggregate_dir("/tmp/does-not-exist-wrapped-dir", WRAPPED_MONTH,
			      utc_time(1970, 1, 2, 0, 0, 0), &s);
	CHECK(s.clock_unset);
	CHECK(s.status == SOR_UNAVAILABLE);
	CHECK(!s.has_data);

	wrapped_aggregate_dir("/tmp/does-not-exist-wrapped-dir", WRAPPED_YEAR,
			      utc_time(2023, 12, 31, 23, 59, 0), &s);
	CHECK(s.clock_unset);
	CHECK(s.status == SOR_UNAVAILABLE);

	wrapped_aggregate_dir("/tmp/does-not-exist-wrapped-dir", WRAPPED_ALL,
			      utc_time(1970, 1, 2, 0, 0, 0), &s);
	CHECK(!s.clock_unset);
	CHECK(s.status == SOR_DONE);
}

static void test_aggregation_periods_and_malformed(void)
{
	char root[256], listen_dir[300], path[350];
	struct wrapped_summary s;
	time_t now = utc_time(2027, 1, 5, 18, 0, 0);

	make_tmp_dir(root, sizeof(root));
	snprintf(listen_dir, sizeof(listen_dir), "%s/listening", root);
	CHECK(mkdir(listen_dir, 0755) == 0);

	/* Ignored invalid filenames */
	snprintf(path, sizeof(path), "%s/notes.tsv", listen_dir);
	write_file_str(path, "1798761600\t120\t1\ta.flac\tBad\tBad\tBad\n");
	snprintf(path, sizeof(path), "%s/2027-13.tsv", listen_dir);
	write_file_str(path, "1798761600\t120\t1\ta.flac\tBad\tBad\tBad\n");

	/* Prior year file: 2026-12.tsv (days Dec 30, Dec 31) */
	snprintf(path, sizeof(path), "%s/2026-12.tsv", listen_dir);
	{
		FILE *f = fopen(path, "w");
		CHECK(f != NULL);
		fprintf(f, "%lld\t200\t1\t/sd/a1.flac\tArtist A\tAlbum A\tTrack A1\n",
			(long long)utc_time(2026, 12, 30, 23, 0, 0));
		fprintf(f, "%lld\t200\t1\t/sd/a2.flac\tArtist A\tAlbum A\tTrack A2\n",
			(long long)utc_time(2026, 12, 31, 23, 15, 0));
		fclose(f);
	}

	/* Current month file: 2027-01.tsv (Jan 1, Jan 2, Jan 3 + malformed + overlong lines) */
	snprintf(path, sizeof(path), "%s/2027-01.tsv", listen_dir);
	{
		FILE *f = fopen(path, "w");
		CHECK(f != NULL);
		/* Empty and comment lines */
		fputs("\n\r\n# comment\n", f);
		/* Truncated / bad columns */
		fputs("1798761600\t120\t1\tonly_four\n", f);
		fputs("notanumber\t120\t1\tu\ta\tb\tc\n", f);
		fputs("1798761600\t0\t1\tu\ta\tb\tc\n", f);
		fputs("1798761600\t90\t2\tu\ta\tb\tc\n", f);
		/* Pre-2024 row must be skipped */
		fprintf(f, "%lld\t100\t1\t/sd/old.flac\tOld\tOld\tOld\n",
			(long long)utc_time(2022, 5, 1, 10, 0, 0));
		/* Overlong line > 2048 bytes must be drained without corrupting next line */
		fprintf(f, "%lld\t100\t1\t/sd/", (long long)utc_time(2027, 1, 1, 22, 0, 0));
		for (int i = 0; i < 2200; i++)
			fputc('x', f);
		fputs("\tArt\tAlb\tTitle\n", f);

		/* Valid rows in Jan 2027 (late-night 23:00 dominant -> Night Owl) */
		fprintf(f, "%lld\t300\t1\t/sd/secret/m1.flac\tMiles <Davis>\tKind of & Blue\tSo \"What\"\n",
			(long long)utc_time(2027, 1, 1, 23, 0, 0));
		fprintf(f, "%lld\t300\t1\t/sd/secret/m1.flac\tMiles <Davis>\tKind of & Blue\tSo \"What\"\n",
			(long long)utc_time(2027, 1, 2, 23, 10, 0));
		fprintf(f, "%lld\t240\t1\t/sd/secret/b1.flac\tBill Evans\tWaltz for Debby\t\n",
			(long long)utc_time(2027, 1, 3, 23, 20, 0));
		/* Uncounted skip (seconds=15, counted=0): adds to total_seconds, NOT total_plays or top lists */
		fprintf(f, "%lld\t15\t0\t/sd/skip.flac\tSkipped Artist\tSkipped Album\tSkipped\n",
			(long long)utc_time(2027, 1, 3, 12, 0, 0));
		fclose(f);
	}

	/* 1) This Month (Jan 2027) */
	wrapped_aggregate_dir(listen_dir, WRAPPED_MONTH, now, &s);
	CHECK(s.status == SOR_DONE);
	CHECK(s.has_data);
	CHECK(!s.clock_unset);
	CHECK(!strcmp(s.period_label, "Jan 2027"));
	CHECK(!strcmp(s.file_stem, "wrapped-2027-01"));
	CHECK(s.total_seconds == 855ULL);
	CHECK(s.total_plays == 3u);
	CHECK(s.longest_streak_days == 3u);
	CHECK(s.has_busiest_hour && s.busiest_hour == 23u);
	CHECK(!strcmp(s.archetype, "Night Owl"));
	CHECK(s.lines_skipped == 6u);
	CHECK(s.n_artists == 2);
	CHECK(!strcmp(s.top_artists[0].name, "Miles <Davis>") && s.top_artists[0].plays == 2u);
	CHECK(!strcmp(s.top_artists[1].name, "Bill Evans") && s.top_artists[1].plays == 1u);
	/* Track with empty title falls back to URI basename without extension */
	CHECK(s.n_tracks == 2);
	CHECK(!strcmp(s.top_tracks[0].name, "So \"What\"") && s.top_tracks[0].plays == 2u);
	CHECK(!strcmp(s.top_tracks[1].name, "b1") && s.top_tracks[1].plays == 1u);

	/* 2) All Time spans Dec 30..Jan 3 = 5-day streak across year boundary! */
	wrapped_aggregate_dir(listen_dir, WRAPPED_ALL, now, &s);
	CHECK(s.status == SOR_DONE);
	CHECK(s.total_plays == 5u);
	CHECK(s.total_seconds == 1255ULL);
	CHECK(s.longest_streak_days == 5u);

	/* Clean up temp dir */
	snprintf(path, sizeof(path), "%s/notes.tsv", listen_dir); unlink(path);
	snprintf(path, sizeof(path), "%s/2027-13.tsv", listen_dir); unlink(path);
	snprintf(path, sizeof(path), "%s/2026-12.tsv", listen_dir); unlink(path);
	snprintf(path, sizeof(path), "%s/2027-01.tsv", listen_dir); unlink(path);
	rmdir(listen_dir);
	rmdir(root);
}

static void test_bounded_heavy_hitter(void)
{
	char root[256], listen_dir[300], path[350];
	struct wrapped_summary s;
	time_t now = utc_time(2027, 2, 10, 14, 0, 0);

	make_tmp_dir(root, sizeof(root));
	snprintf(listen_dir, sizeof(listen_dir), "%s/listening", root);
	CHECK(mkdir(listen_dir, 0755) == 0);
	snprintf(path, sizeof(path), "%s/2027-02.tsv", listen_dir);

	{
		FILE *f = fopen(path, "w");
		CHECK(f != NULL);
		/* 320 unique tracks played once (> WRAPPED_TABLE_CAP 256) */
		for (int i = 0; i < 320; i++) {
			fprintf(f, "%lld\t120\t1\t/sd/u%d.flac\tArtist %d\tAlbum %d\tTrack %d\n",
				(long long)now, i, i, i, i);
		}
		/* Late heavy hitter played 25 times */
		for (int i = 0; i < 25; i++) {
			fprintf(f, "%lld\t180\t1\t/sd/fav.flac\tHeavy Artist\tHeavy Album\tHeavy Track\n",
				(long long)now);
		}
		fclose(f);
	}

	wrapped_aggregate_dir(listen_dir, WRAPPED_MONTH, now, &s);
	CHECK(s.status == SOR_DONE);
	CHECK(s.total_plays == 345u);
	CHECK(s.n_tracks == 5);
	CHECK(!strcmp(s.top_tracks[0].name, "Heavy Track"));
	CHECK(s.top_tracks[0].plays == 25u);
	CHECK(!strcmp(s.top_artists[0].name, "Heavy Artist"));
	CHECK(s.top_artists[0].plays == 25u);

	unlink(path);
	rmdir(listen_dir);
	rmdir(root);
}

static void test_escaping_and_export(void)
{
	char root[256], listen_dir[300], tsv_path[350], export_dir[300];
	char esc[256], json[8192], svg[16384];
	struct wrapped_summary s;
	struct wrapped_export_result res;
	time_t now = utc_time(2027, 3, 10, 7, 30, 0);

	/* Escaping unit checks */
	wrapped_escape_json("a\"b\\c\n\t\x01\x7f", esc, sizeof(esc));
	CHECK(!strcmp(esc, "a\\\"b\\\\c\\n\\t\\u0001\\u007f"));

	wrapped_escape_xml("<script>&\"'\x02\n", esc, sizeof(esc));
	CHECK(!strcmp(esc, "&lt;script&gt;&amp;&quot;&apos; "));

	/* Early Bird + XML/JSON injection payload in tags */
	make_tmp_dir(root, sizeof(root));
	snprintf(listen_dir, sizeof(listen_dir), "%s/listening", root);
	snprintf(export_dir, sizeof(export_dir), "%s/wrapped", root);
	CHECK(mkdir(listen_dir, 0755) == 0);
	snprintf(tsv_path, sizeof(tsv_path), "%s/2027-03.tsv", listen_dir);
	{
		FILE *f = fopen(tsv_path, "w");
		CHECK(f != NULL);
		fprintf(f, "%lld\t300\t1\t/media/sd/private/secret.flac\t"
			   "<svg onload=\"alert(1)\">&\"'\t"
			   "Album\\Name\"Test\t"
			   "Track <One> & 'Two'\n",
			(long long)utc_time(2027, 3, 10, 7, 15, 0));
		fclose(f);
	}

	wrapped_aggregate_dir(listen_dir, WRAPPED_MONTH, now, &s);
	CHECK(s.has_data);
	CHECK(!strcmp(s.archetype, "Early Bird"));

	int jn = wrapped_format_json(&s, json, sizeof(json));
	CHECK(jn > 0 && (size_t)jn < sizeof(json));
	CHECK(strstr(json, "\\\"Test") != NULL);
	CHECK(strstr(json, "\\\\Name") != NULL);
	/* Secret-free: raw file path must NOT leak into JSON */
	CHECK(strstr(json, "/media/sd/private/secret.flac") == NULL);

	int sn = wrapped_format_svg(&s, svg, sizeof(svg));
	CHECK(sn > 0 && (size_t)sn < sizeof(svg));
	CHECK(strstr(svg, "viewBox=\"0 0 600 600\"") != NULL);
	CHECK(strstr(svg, "<svg onload=") == NULL);
	CHECK(strstr(svg, "&lt;svg onload=&quot;alert(1)&quot;&gt;&amp;&quot;&apos;") != NULL);
	const char *after_xmlns = strstr(svg, "xmlns=\"http://www.w3.org/2000/svg\"");
	CHECK(after_xmlns != NULL);
	after_xmlns += strlen("xmlns=\"http://www.w3.org/2000/svg\"");
	CHECK(strstr(after_xmlns, "http://") == NULL && strstr(svg, "https://") == NULL);
	CHECK(strstr(svg, "/media/sd/private/secret.flac") == NULL);

	/* Headroom rejection check */
	res = wrapped_export_to_dir(&s, export_dir, UINT64_MAX);
	CHECK(res.status == SOR_FAILED && res.err_no == ENOSPC);

	/* Successful export check */
	res = wrapped_export_to_dir(&s, export_dir, WRAPPED_EXPORT_MIN_BYTES);
	CHECK(res.status == SOR_DONE && res.err_code == SOR_ERR_NONE);
	CHECK(access(res.json_path, R_OK) == 0);
	CHECK(access(res.svg_path, R_OK) == 0);

	/* Empty summary must be rejected */
	struct wrapped_summary empty = { 0 };
	struct wrapped_export_result empty_res = wrapped_export_to_dir(&empty, export_dir, 0);
	CHECK(empty_res.status == SOR_REJECTED && empty_res.err_code == SOR_ERR_EMPTY);

	unlink(res.json_path);
	unlink(res.svg_path);
	rmdir(export_dir);
	unlink(tsv_path);
	rmdir(listen_dir);
	rmdir(root);
}

int main(void)
{
	setenv("TZ", "UTC", 1);
	tzset();

	test_missing_and_unset_clock();
	test_aggregation_periods_and_malformed();
	test_bounded_heavy_hitter();
	test_escaping_and_export();
	CHECK_DONE();
}
