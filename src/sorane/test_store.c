/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Standalone unit tests for sorane_state persistence store.
 * Pure ISO C11, zero LVGL or MPD dependencies.
 */
#if defined(_WIN32)
#  ifndef _CRT_SECURE_NO_WARNINGS
#    define _CRT_SECURE_NO_WARNINGS
#  endif
#  include <io.h>
#else
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#  include <unistd.h>
#endif

#include <sorane/store.h>

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void remove_file_quiet(const char *path)
{
#if defined(_WIN32)
	_unlink(path);
#else
	unlink(path);
#endif
}

static void make_temp_path(char *buf, size_t cap, const char *name)
{
	const char *tmp = getenv("TEMP");
	if (!tmp || !tmp[0])
		tmp = getenv("TMPDIR");
	if (!tmp || !tmp[0])
		tmp = "/tmp";
#if defined(_WIN32)
	snprintf(buf, cap, "%s\\%s", tmp, name);
#else
	snprintf(buf, cap, "%s/%s", tmp, name);
#endif
}

static void test_favorites(void)
{
	struct sor_store_caps caps = { .max_fav = 3 };
	sor_store *s = sor_store_new(&caps);
	bool is_fav = false;

	assert(s != NULL);
	assert(sor_store_fav_count(s) == 0);
	assert(!sor_store_is_dirty(s));

	assert(sor_store_fav_add(s, "", 1) == -SOR_ERR_INVALID_ARG);
	assert(sor_store_fav_add(s, NULL, 1) == -SOR_ERR_INVALID_ARG);

	assert(sor_store_fav_add(s, "a.flac", 10) == 0);
	assert(sor_store_fav_add(s, "a.flac", 20) == 0); /* idempotent */
	assert(sor_store_fav_count(s) == 1);
	assert(sor_store_fav_has(s, "a.flac"));
	assert(sor_store_is_dirty(s));

	assert(sor_store_fav_add(s, "b.flac", 11) == 0);
	assert(sor_store_fav_add(s, "c.flac", 12) == 0);
	assert(sor_store_fav_add(s, "d.flac", 13) == -SOR_ERR_QUEUE_FULL);
	assert(sor_store_fav_count(s) == 3);

	assert(sor_store_fav_toggle(s, "b.flac", 14, &is_fav) == 0);
	assert(!is_fav);
	assert(!sor_store_fav_has(s, "b.flac"));
	assert(sor_store_fav_count(s) == 2);

	assert(sor_store_fav_toggle(s, "d.flac", 15, &is_fav) == 0);
	assert(is_fav);
	assert(sor_store_fav_has(s, "d.flac"));
	assert(sor_store_fav_count(s) == 3);

	assert(sor_store_fav_remove(s, "missing.flac") == false);
	assert(sor_store_fav_remove(s, "a.flac") == true);
	assert(!sor_store_fav_has(s, "a.flac"));
	assert(sor_store_fav_count(s) == 2);

	sor_store_free(s);
}

static void test_history_and_eviction(void)
{
	struct sor_store_caps caps = { .max_hist = 3 };
	sor_store *s = sor_store_new(&caps);
	const struct sor_hist_entry *sorted[4];
	size_t n;

	assert(s != NULL);
	assert(sor_store_hist_record(s, "old_low.flac", 100) == 0);
	assert(sor_store_hist_record(s, "mid_high.flac", 200) == 0);
	assert(sor_store_hist_record(s, "mid_high.flac", 210) == 0);
	assert(sor_store_hist_record(s, "mid_high.flac", 220) == 0);
	assert(sor_store_hist_record(s, "new_low.flac", 300) == 0);
	assert(sor_store_hist_count(s) == 3);

	n = sor_store_hist_recent(s, sorted, 4);
	assert(n == 3);
	assert(strcmp(sorted[0]->uri, "new_low.flac") == 0);
	assert(strcmp(sorted[1]->uri, "mid_high.flac") == 0);
	assert(strcmp(sorted[2]->uri, "old_low.flac") == 0);

	n = sor_store_hist_most_played(s, sorted, 4);
	assert(n == 3);
	assert(strcmp(sorted[0]->uri, "mid_high.flac") == 0);
	assert(sorted[0]->play_count == 3);
	assert(strcmp(sorted[1]->uri, "new_low.flac") == 0);
	assert(strcmp(sorted[2]->uri, "old_low.flac") == 0);

	/* Recording a 4th track evicts lowest play_count, oldest last_played: old_low.flac */
	assert(sor_store_hist_record(s, "newest.flac", 400) == 0);
	assert(sor_store_hist_count(s) == 3);
	assert(sor_store_hist_get(s, "old_low.flac") == NULL);
	assert(sor_store_hist_get(s, "mid_high.flac") != NULL);
	assert(sor_store_hist_get(s, "new_low.flac") != NULL);
	assert(sor_store_hist_get(s, "newest.flac") != NULL);

	assert(sor_store_hist_remove(s, "new_low.flac"));
	assert(sor_store_hist_count(s) == 2);

	assert(sor_store_fav_add(s, "keep_fav.flac", 500) == 0);
	assert(sor_store_bookmark_set(s, "keep_bmk.m4b", 1234, 501) == 0);
	sor_store_hist_clear(s);
	assert(sor_store_hist_count(s) == 0);
	assert(sor_store_fav_has(s, "keep_fav.flac"));
	assert(sor_store_bookmark_count(s) == 1);
	sor_store_free(s);
}

static void test_4096_favorites_and_raw_nul(void)
{
	char path[512];
	char uri[64];
	sor_store *a = sor_store_new(NULL);
	sor_store *b = sor_store_new(NULL);
	struct sor_store_parse_stats st;
	const char raw_nul[] = "sorane_state 1\nfav\tbad\0uri\t1\nfav\tok.flac\t2\n";
	size_t i;

	assert(a && b);
	for (i = 0; i < SOR_STORE_MAX_FAV; i++) {
		snprintf(uri, sizeof(uri), "Music/Album %zu/track_%04zu.flac", i / 16u, i);
		assert(sor_store_fav_add(a, uri, (int64_t)(1000 + i)) == 0);
	}
	assert(sor_store_fav_count(a) == SOR_STORE_MAX_FAV);
	assert(sor_store_fav_add(a, "overflow.flac", 9999) == -SOR_ERR_QUEUE_FULL);
	assert(sor_store_fav_has(a, "Music/Album 0/track_0000.flac"));
	assert(sor_store_fav_has(a, "Music/Album 255/track_4095.flac"));
	assert(!sor_store_fav_has(a, "Music/missing.flac"));

	make_temp_path(path, sizeof(path), "sorane_test_4096.state");
	remove_file_quiet(path);
	assert(sor_store_save(a, path) == 0);
	assert(sor_store_load(b, path, &st) == 0);
	assert(st.loaded_records == SOR_STORE_MAX_FAV);
	assert(sor_store_fav_count(b) == SOR_STORE_MAX_FAV);
	assert(sor_store_fav_has(b, "Music/Album 128/track_2048.flac"));
	assert(sor_store_fav_remove(b, "Music/Album 128/track_2048.flac"));
	assert(!sor_store_fav_has(b, "Music/Album 128/track_2048.flac"));
	assert(sor_store_fav_count(b) == SOR_STORE_MAX_FAV - 1u);
	assert(sor_store_fav_has(b, "Music/Album 255/track_4095.flac"));
	remove_file_quiet(path);

	assert(sor_store_parse(b, raw_nul, sizeof(raw_nul) - 1u, &st) == 0);
	assert(st.malformed_lines == 1);
	assert(st.loaded_records == 1);
	assert(sor_store_fav_has(b, "ok.flac"));

	sor_store_free(a);
	sor_store_free(b);
}

static void test_bookmarks_and_eviction(void)
{
	struct sor_store_caps caps = { .max_bookmarks = 2 };
	sor_store *s = sor_store_new(&caps);
	uint32_t pos = 0;
	int64_t ts = 0;

	assert(s != NULL);
	assert(sor_store_bookmark_set(s, "book1.m4b", 12000, 100) == 0);
	assert(sor_store_bookmark_set(s, "book2.m4b", 45000, 200) == 0);
	assert(sor_store_bookmark_get(s, "book1.m4b", &pos, &ts));
	assert(pos == 12000 && ts == 100);

	/* Update book1 to be newer than book2 so book2 gets evicted next. */
	assert(sor_store_bookmark_set(s, "book1.m4b", 99000, 300) == 0);
	assert(sor_store_bookmark_set(s, "book3.m4b", 5000, 400) == 0);
	assert(sor_store_bookmark_count(s) == 2);
	assert(!sor_store_bookmark_get(s, "book2.m4b", &pos, &ts));
	assert(sor_store_bookmark_get(s, "book1.m4b", &pos, &ts));
	assert(pos == 99000 && ts == 300);
	assert(sor_store_bookmark_get(s, "book3.m4b", &pos, &ts));
	assert(pos == 5000 && ts == 400);

	assert(sor_store_bookmark_clear(s, "book1.m4b"));
	assert(sor_store_bookmark_count(s) == 1);
	sor_store_free(s);
}

static void test_metadata_and_roundtrip_escaping(void)
{
	sor_store *a = sor_store_new(NULL);
	sor_store *b = sor_store_new(NULL);
	struct sor_store_parse_stats st;
	const struct sor_pl_meta *pm;
	const char *tricky =
		"Music/\xE5\xA4\x9C\xE3\x81\xAE\xE6\xAD\x8C/track 100%\twith\nline\rbreak.flac";
	char *buf;
	int need, got;
	uint32_t pos = 0;
	int64_t ts = 0;

	assert(a && b);
	assert(sor_store_set_queue_origin(a, "playlist:Chill 100%\tMix\n2026") == 0);
	assert(sor_store_fav_add(a, tricky, 1700000001) == 0);
	assert(sor_store_hist_record(a, tricky, 1700000002) == 0);
	assert(sor_store_hist_record(a, tricky, 1700000003) == 0);
	assert(sor_store_bookmark_set(a, tricky, 123456, 1700000004) == 0);
	assert(sor_store_set_pl_meta(a, "My\t\xE3\x83\x97\xE3\x83\xAC\xE3\x82\xA4\xE3\x83\xAA\xE3\x82\xB9\xE3\x83\x88",
				     "date_desc", "shuffle") == 0);

	/* Setting both order and mode empty removes entry. */
	assert(sor_store_set_pl_meta(a, "temp", "title", "seq") == 0);
	assert(sor_store_pl_meta_count(a) == 2);
	assert(sor_store_set_pl_meta(a, "temp", "", NULL) == 0);
	assert(sor_store_pl_meta_count(a) == 1);

	need = sor_store_format(a, NULL, 0);
	assert(need > 0);
	buf = (char *)malloc((size_t)need + 1u);
	assert(buf != NULL);
	got = sor_store_format(a, buf, (size_t)need + 1u);
	assert(got == need);
	assert(strncmp(buf, "sorane_state 1\n", 15) == 0);

	assert(sor_store_parse(b, buf, (size_t)got, &st) == 0);
	assert(st.header_found);
	assert(st.version == 1);
	assert(st.loaded_records == 5);
	assert(st.unknown_records == 0);
	assert(st.malformed_lines == 0);
	assert(!sor_store_is_dirty(b));

	assert(strcmp(sor_store_get_queue_origin(b),
		      "playlist:Chill 100%\tMix\n2026") == 0);
	assert(sor_store_fav_has(b, tricky));
	assert(sor_store_hist_get(b, tricky) != NULL);
	assert(sor_store_hist_get(b, tricky)->play_count == 2);
	assert(sor_store_hist_get(b, tricky)->last_played == 1700000003);
	assert(sor_store_bookmark_get(b, tricky, &pos, &ts));
	assert(pos == 123456 && ts == 1700000004);
	pm = sor_store_get_pl_meta(
		b,
		"My\t\xE3\x83\x97\xE3\x83\xAC\xE3\x82\xA4\xE3\x83\xAA\xE3\x82\xB9\xE3\x83\x88");
	assert(pm != NULL);
	assert(strcmp(pm->pl_order, "date_desc") == 0);
	assert(strcmp(pm->pl_mode, "shuffle") == 0);

	free(buf);
	sor_store_free(a);
	sor_store_free(b);
}

static void test_forward_compat_and_corrupt_lines(void)
{
	const char *data =
		"sorane_state 1\r\n"
		"# comment ignored\r\n"
		"\r\n"
		"future_rec\talpha\tbeta\r\n"
		"fav\tgood.flac\t42\r\n"
		"fav\tbad_escape%ZZ.flac\t43\r\n"
		"fav\tembedded_nul%00.flac\t44\r\n"
		"hist\ttruncated_only_two_fields\r\n"
		"hist\tbad_num.flac\tnotanint\t99\r\n"
		"bmk\tresume.m4b\t777\t888\r\n"
		"garbage_no_tabs\r\n"
		"hist\tok.flac\t5\t1000";
	sor_store *s = sor_store_new(NULL);
	struct sor_store_parse_stats st;
	uint32_t pos = 0;

	assert(s != NULL);
	assert(sor_store_parse(s, data, strlen(data), &st) == 0);
	assert(st.header_found && st.version == 1);
	assert(st.loaded_records == 3);
	assert(st.unknown_records == 2); /* future_rec + garbage_no_tabs */
	assert(st.malformed_lines == 4); /* bad_escape, embedded_nul, truncated, bad_num */
	assert(sor_store_fav_has(s, "good.flac"));
	assert(sor_store_bookmark_get(s, "resume.m4b", &pos, NULL) && pos == 777);
	assert(sor_store_hist_get(s, "ok.flac")->play_count == 5);

	/* Unsupported future version must fail without wiping existing store. */
	{
		const char *bad_ver = "sorane_state 99\nfav\tx\t1\n";
		assert(sor_store_parse(s, bad_ver, strlen(bad_ver), &st) ==
		       -SOR_ERR_STALE_VERSION);
	}
	assert(sor_store_fav_has(s, "good.flac"));

	sor_store_free(s);
}

static void test_atomic_save_load(void)
{
	char path[512];
	sor_store *a = sor_store_new(NULL);
	sor_store *b = sor_store_new(NULL);
	struct sor_store_parse_stats st;

	make_temp_path(path, sizeof(path), "sorane_test_store.state");
	remove_file_quiet(path);

	assert(a && b);
	assert(sor_store_load(b, path, &st) == -SOR_ERR_NOT_FOUND);

	assert(sor_store_fav_add(a, "dir/song 1.flac", 10) == 0);
	assert(sor_store_hist_record(a, "dir/song 1.flac", 20) == 0);
	assert(sor_store_set_queue_origin(a, "album:Kind of Blue") == 0);
	assert(sor_store_is_dirty(a));

	assert(sor_store_save(a, path) == 0);
	assert(!sor_store_is_dirty(a));

	/* Second save exercises atomic replacement of an existing file. */
	assert(sor_store_fav_add(a, "dir/song 2.flac", 30) == 0);
	assert(sor_store_save(a, path) == 0);

	assert(sor_store_load(b, path, &st) == 0);
	assert(st.loaded_records == 4);
	assert(sor_store_fav_has(b, "dir/song 1.flac"));
	assert(sor_store_fav_has(b, "dir/song 2.flac"));
	assert(sor_store_hist_get(b, "dir/song 1.flac")->play_count == 1);
	assert(strcmp(sor_store_get_queue_origin(b), "album:Kind of Blue") == 0);

	remove_file_quiet(path);
	sor_store_free(a);
	sor_store_free(b);
}

int main(void)
{
	test_favorites();
	test_history_and_eviction();
	test_4096_favorites_and_raw_nul();
	test_bookmarks_and_eviction();
	test_metadata_and_roundtrip_escaping();
	test_forward_compat_and_corrupt_lines();
	test_atomic_save_load();
	puts("test_store: ok");
	return 0;
}
