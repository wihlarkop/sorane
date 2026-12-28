/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Standalone unit tests for UTF-8 .m3u8 playlist exporter.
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

#include <sorane/m3u_export.h>

#include <assert.h>
#include <errno.h>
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

static void test_basic_export_and_extinf_sanitization(void)
{
	const struct sor_m3u_entry entries[] = {
		{ "Music/Track1.flac", "Hello\r\nWorld\t!", 215 },
		{ "Music/Track2.flac", NULL, -1 },
		{ "Music/\xE5\xA4\x9C\xE3\x81\xAE\xE6\xAD\x8C.flac",
		  "\xE5\xA4\x9C\xE3\x81\xAE\xE6\xAD\x8C", -1 }
	};
	struct sor_m3u_export_stats st;
	char buf[512];
	int n;
	const char *expected =
		"#EXTM3U\n"
		"#EXTINF:215,HelloWorld!\n"
		"Music/Track1.flac\n"
		"Music/Track2.flac\n"
		"#EXTINF:-1,\xE5\xA4\x9C\xE3\x81\xAE\xE6\xAD\x8C\n"
		"Music/\xE5\xA4\x9C\xE3\x81\xAE\xE6\xAD\x8C.flac\n";

	n = sor_m3u_format(entries, 3, NULL, buf, sizeof(buf), &st);
	assert(n == (int)strlen(expected));
	assert(strcmp(buf, expected) == 0);
	assert(st.requested == 3);
	assert(st.exported == 3);
	assert(st.skipped == 0);
	assert(st.status == SOR_DONE);
	assert(st.code == SOR_ERR_NONE);
}

static void test_crlf_prefix_and_relative(void)
{
	const struct sor_m3u_entry entries[] = {
		{ "file:///media/sd/Music/a.flac", "Song A", 120 },
		{ "/media/sd/Playlists/sub/b.flac", "Song B", 90 }
	};
	const struct sor_m3u_export_opts opts = {
		.crlf = true,
		.strip_file_scheme = true,
		.strip_prefix = NULL,
		.base_dir = "/media/sd/Playlists"
	};
	struct sor_m3u_export_stats st;
	char buf[512];
	const char *expected =
		"#EXTM3U\r\n"
		"#EXTINF:120,Song A\r\n"
		"../Music/a.flac\r\n"
		"#EXTINF:90,Song B\r\n"
		"sub/b.flac\r\n";

	int n = sor_m3u_format(entries, 2, &opts, buf, sizeof(buf), &st);
	assert(n == (int)strlen(expected));
	assert(strcmp(buf, expected) == 0);
	assert(st.status == SOR_DONE);

	/* Also test direct prefix stripping like "/media/sd/". */
	{
		const struct sor_m3u_export_opts strip_opts = {
			.strip_prefix = "/media/sd/"
		};
		const struct sor_m3u_entry single[] = {
			{ "/media/sd/Jazz/blue.flac", "Blue", 300 }
		};
		n = sor_m3u_format(single, 1, &strip_opts, buf, sizeof(buf), &st);
		assert(n > 0);
		assert(strcmp(buf, "#EXTM3U\n#EXTINF:300,Blue\nJazz/blue.flac\n") == 0);
	}
	/* Remote URLs must not be prefixed with "../" when base_dir is set. */
	{
		const struct sor_m3u_export_opts rel_opts = {
			.base_dir = "Playlists"
		};
		const struct sor_m3u_entry mixed[] = {
			{ "Alpha/01.flac", "Local", 60 },
			{ "Playlists/sub/02.flac", "Sub", 90 },
			{ "http://radio.example/live.mp3", "Radio", -1 }
		};
		n = sor_m3u_format(mixed, 3, &rel_opts, buf, sizeof(buf), &st);
		assert(n > 0);
		assert(strcmp(buf,
			      "#EXTM3U\n"
			      "#EXTINF:60,Local\n../Alpha/01.flac\n"
			      "#EXTINF:90,Sub\nsub/02.flac\n"
			      "#EXTINF:-1,Radio\nhttp://radio.example/live.mp3\n") == 0);
	}
}

static void test_partial_skip_control_and_empty_uris(void)
{
	const struct sor_m3u_entry entries[] = {
		{ NULL, "Null", 10 },
		{ "", "Empty", 10 },
		{ "   \t", "Blank", 10 },
		{ "bad\ninject.flac", "Newline URI", 10 },
		{ "bad\rtab\turi.flac", "Ctrl URI", 10 },
		{ "good.flac", "Valid", 60 }
	};
	const struct sor_m3u_export_opts opts = {
		.strip_prefix = "/media/sd/"
	};
	struct sor_m3u_export_stats st;
	char buf[256];
	int n = sor_m3u_format(entries, 6, &opts, buf, sizeof(buf), &st);

	assert(n > 0);
	assert(strcmp(buf, "#EXTM3U\n#EXTINF:60,Valid\ngood.flac\n") == 0);
	assert(st.requested == 6);
	assert(st.exported == 1);
	assert(st.skipped == 5);
	assert(st.status == SOR_PARTIAL);
	assert(st.code == SOR_ERR_PARTIAL_ITEMS);
}

static void test_buffer_too_small_and_invalid_args(void)
{
	const struct sor_m3u_entry entries[] = {
		{ "track.flac", "Track Title", 180 }
	};
	char small[12];
	int q, n;

	assert(sor_m3u_format(NULL, 1, NULL, small, sizeof(small), NULL) == -1);
	assert(sor_m3u_format(entries, 1, NULL, NULL, 10, NULL) == -1);

	q = sor_m3u_format(entries, 1, NULL, NULL, 0, NULL);
	memset(small, 'X', sizeof(small));
	n = sor_m3u_format(entries, 1, NULL, small, sizeof(small), NULL);
	assert(q == n);
	assert(n > (int)sizeof(small));
	assert(small[sizeof(small) - 1] == '\0');
	assert(strcmp(small, "#EXTM3U\n#EX") == 0);
}

static void test_atomic_file_write_roundtrip(void)
{
	const struct sor_m3u_entry entries[] = {
		{ "/media/sd/Rock/one.flac", "One", 100 },
		{ "/media/sd/Rock/two\x01" "bad.flac", "Bad", 50 },
		{ "/media/sd/Rock/\xE6\x98\x9F.flac", "\xE6\x98\x9F", 200 }
	};
	const struct sor_m3u_export_opts opts = {
		.strip_prefix = "/media/sd/",
		.write_bom = false
	};
	struct sor_m3u_export_stats st;
	char path[512];
	char read_buf[512];
	size_t nread;
	FILE *f;
	const char *expected =
		"#EXTM3U\n"
		"#EXTINF:100,One\n"
		"Rock/one.flac\n"
		"#EXTINF:200,\xE6\x98\x9F\n"
		"Rock/\xE6\x98\x9F.flac\n";

	make_temp_path(path, sizeof(path), "sorane_test_export.m3u8");
	remove_file_quiet(path);

	assert(sor_m3u_write_file(path, entries, 3, &opts, &st) == 0);
	assert(st.requested == 3);
	assert(st.exported == 2);
	assert(st.skipped == 1);
	assert(st.status == SOR_PARTIAL);

	/* Second write tests atomic replacement. */
	assert(sor_m3u_write_file(path, entries, 3, &opts, &st) == 0);

	f = fopen(path, "rb");
	assert(f != NULL);
	nread = fread(read_buf, 1, sizeof(read_buf) - 1, f);
	fclose(f);
	read_buf[nread] = '\0';
	assert(strcmp(read_buf, expected) == 0);

	remove_file_quiet(path);
}

static void test_write_error_mapping(void)
{
	const struct sor_m3u_entry entries[] = {
		{ "Rock/one.flac", "One", 100 }
	};
	int rc;

	errno = 0;
	rc = sor_m3u_write_file("/nonexistent_sorane_dir_xyz/list.m3u8", entries, 1, NULL, NULL);
	assert(rc == -SOR_ERR_NOT_FOUND);
	assert(errno == ENOENT);

#if !defined(_WIN32)
	{
		FILE *f = fopen("/dev/full", "wb");
		if (f) {
			/* Disable buffering so the write hits ENOSPC inside sor_m3u_write_fp. */
			setvbuf(f, NULL, _IONBF, 0);
			errno = 0;
			rc = sor_m3u_write_fp(entries, 1, NULL, f, NULL);
			assert(rc == -SOR_ERR_IO);
			assert(errno == ENOSPC);
			fclose(f);
		}
	}
#endif
}

int main(void)
{
	test_basic_export_and_extinf_sanitization();
	test_crlf_prefix_and_relative();
	test_partial_skip_control_and_empty_uris();
	test_buffer_too_small_and_invalid_args();
	test_atomic_file_write_roundtrip();
	test_write_error_mapping();
	puts("test_m3u_export: ok");
	return 0;
}
