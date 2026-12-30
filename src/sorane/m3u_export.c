/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Safe UTF-8 .m3u8 playlist exporter (#EXTM3U / #EXTINF).
 * Pure portable ISO C11: zero LVGL or MPD dependencies.
 */
#if defined(_WIN32)
#  ifndef _CRT_SECURE_NO_WARNINGS
#    define _CRT_SECURE_NO_WARNINGS
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <io.h>
#  include <windows.h>
#else
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#  include <unistd.h>
#endif

#include <sorane/m3u_export.h>
#include "file_sync.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define M3U_IO_BUF (32u << 10)
#define M3U_PATH_MAX_SEG 4096u

struct m3u_writer {
	char *buf;
	size_t cap;
	size_t pos;
	bool overflow_size;
	FILE *fp;
	bool io_err;
};

static void mw_putc(struct m3u_writer *w, char ch)
{
	if (w->fp) {
		if (!w->io_err && fputc((unsigned char)ch, w->fp) == EOF)
			w->io_err = true;
	} else if (w->buf && w->cap > 0 && w->pos + 1u < w->cap) {
		w->buf[w->pos] = ch;
	}
	if (w->pos == SIZE_MAX)
		w->overflow_size = true;
	else
		w->pos++;
}

static void mw_puts(struct m3u_writer *w, const char *s)
{
	while (*s != '\0')
		mw_putc(w, *s++);
}

static void mw_putn(struct m3u_writer *w, const char *s, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++)
		mw_putc(w, s[i]);
}

static void mw_put_eol(struct m3u_writer *w, bool crlf)
{
	if (crlf)
		mw_putc(w, '\r');
	mw_putc(w, '\n');
}

static bool has_ctrl_chars(const char *s)
{
	const unsigned char *p = (const unsigned char *)s;

	for (; *p != '\0'; p++) {
		if (*p < 0x20u || *p == 0x7Fu)
			return true;
	}
	return false;
}

static bool is_blank(const char *s)
{
	const unsigned char *p = (const unsigned char *)s;

	for (; *p != '\0'; p++) {
		if (*p != ' ' && *p != '\t')
			return false;
	}
	return true;
}

static bool has_clean_title_chars(const char *title)
{
	const unsigned char *p = (const unsigned char *)title;

	for (; *p != '\0'; p++) {
		if (*p >= 0x20u && *p != 0x7Fu)
			return true;
	}
	return false;
}

static void mw_put_clean_title(struct m3u_writer *w, const char *title)
{
	const unsigned char *p = (const unsigned char *)title;

	for (; *p != '\0'; p++) {
		if (*p < 0x20u || *p == 0x7Fu)
			continue;
		mw_putc(w, (char)*p);
	}
}

static size_t trim_trailing_slashes(const char *s, size_t n)
{
	while (n > 1u && s[n - 1u] == '/')
		n--;
	return n;
}

/*
 * Converts uri to a POSIX relative path against base_dir when both share the
 * same root-kind (both absolute or both relative). Writes into out (cap > 0).
 */
static bool make_relative_uri(const char *base_dir, const char *uri,
			      char *out, size_t cap)
{
	size_t base_len;
	size_t uri_len;
	size_t common = 0;
	size_t i = 0;
	size_t up = 0;
	size_t o = 0;
	const char *rem;
	size_t rem_len;

	if (!base_dir || !base_dir[0] || !uri || !uri[0] || cap == 0)
		return false;
	if ((base_dir[0] == '/') != (uri[0] == '/'))
		return false;

	base_len = trim_trailing_slashes(base_dir, strlen(base_dir));
	uri_len = strlen(uri);

	while (i < base_len && i < uri_len && base_dir[i] == uri[i]) {
		if (base_dir[i] == '/')
			common = i + 1u;
		i++;
	}
	/* Full base_dir matched as a directory prefix of uri. */
	if (i == base_len) {
		if (base_len == 1u && base_dir[0] == '/') {
			common = 1u;
		} else if (i < uri_len && uri[i] == '/') {
			common = i + 1u;
		}
	}
	/* Count remaining directory segments in base_dir after common. */
	if (common < base_len) {
		size_t j = common;
		while (j < base_len) {
			while (j < base_len && base_dir[j] == '/')
				j++;
			if (j < base_len) {
				up++;
				while (j < base_len && base_dir[j] != '/')
					j++;
			}
		}
	}
	rem = uri + common;
	while (*rem == '/')
		rem++;
	rem_len = strlen(rem);
	if (rem_len == 0)
		return false;

	for (i = 0; i < up; i++) {
		if (o + 3u >= cap)
			return false;
		out[o++] = '.';
		out[o++] = '.';
		out[o++] = '/';
	}
	if (o + rem_len >= cap)
		return false;
	memcpy(out + o, rem, rem_len);
	o += rem_len;
	out[o] = '\0';
	return true;
}

static bool has_uri_scheme(const char *s)
{
	const char *p = s;

	if (!p || !((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')))
		return false;
	while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
	       (*p >= '0' && *p <= '9') || *p == '+' || *p == '-' || *p == '.')
		p++;
	return p - s >= 2 && strncmp(p, "://", 3) == 0;
}

static const char *normalize_uri(const char *uri,
				 const struct sor_m3u_export_opts *opts,
				 char *rel_buf, size_t rel_cap)
{
	const char *u = uri;

	if (opts && opts->strip_file_scheme &&
	    strncmp(u, "file://", 7) == 0) {
		u += 7;
	}
	if (opts && opts->strip_prefix && opts->strip_prefix[0] != '\0') {
		size_t plen = strlen(opts->strip_prefix);
		if (strncmp(u, opts->strip_prefix, plen) == 0)
			u += plen;
	}
	if (opts && opts->base_dir && opts->base_dir[0] != '\0' &&
	    !has_uri_scheme(u)) {
		if (make_relative_uri(opts->base_dir, u, rel_buf, rel_cap))
			return rel_buf;
	}
	return u;
}

static void emit_playlist(const struct sor_m3u_entry *entries, size_t count,
			  const struct sor_m3u_export_opts *opts,
			  struct m3u_writer *w,
			  struct sor_m3u_export_stats *stats)
{
	bool crlf = opts ? opts->crlf : false;
	struct sor_m3u_export_stats st;
	char rel_buf[M3U_PATH_MAX_SEG];
	size_t i;

	memset(&st, 0, sizeof(st));
	st.requested = count;

	if (opts && opts->write_bom)
		mw_putn(w, "\xEF\xBB\xBF", 3u);
	mw_puts(w, "#EXTM3U");
	mw_put_eol(w, crlf);

	for (i = 0; i < count; i++) {
		const struct sor_m3u_entry *e = &entries[i];
		const char *norm;
		bool emit_extinf;
		int sec;
		char sec_buf[24];
		int sn;

		if (!e->uri || e->uri[0] == '\0' || has_ctrl_chars(e->uri) ||
		    is_blank(e->uri)) {
			st.skipped++;
			continue;
		}
		norm = normalize_uri(e->uri, opts, rel_buf, sizeof(rel_buf));
		if (!norm || norm[0] == '\0' || is_blank(norm)) {
			st.skipped++;
			continue;
		}
		emit_extinf = (e->duration_sec >= 0) ||
			      (e->title && has_clean_title_chars(e->title));
		if (emit_extinf) {
			sec = e->duration_sec >= 0 ? e->duration_sec : -1;
			sn = snprintf(sec_buf, sizeof(sec_buf), "%d", sec);
			mw_puts(w, "#EXTINF:");
			if (sn > 0)
				mw_puts(w, sec_buf);
			mw_putc(w, ',');
			if (e->title)
				mw_put_clean_title(w, e->title);
			mw_put_eol(w, crlf);
		}
		mw_puts(w, norm);
		mw_put_eol(w, crlf);
		st.exported++;
	}

	if (st.skipped > 0) {
		st.status = SOR_PARTIAL;
		st.code = SOR_ERR_PARTIAL_ITEMS;
	} else {
		st.status = SOR_DONE;
		st.code = SOR_ERR_NONE;
	}
	if (stats)
		*stats = st;
}

int sor_m3u_format(const struct sor_m3u_entry *entries, size_t count,
		   const struct sor_m3u_export_opts *opts,
		   char *buf, size_t len,
		   struct sor_m3u_export_stats *stats)
{
	struct m3u_writer w = {
		.buf = buf,
		.cap = len,
		.pos = 0,
		.overflow_size = false,
		.fp = NULL,
		.io_err = false
	};

	if ((!entries && count > 0) || (!buf && len > 0))
		return -1;
	emit_playlist(entries, count, opts, &w, stats);
	if (buf && len > 0) {
		size_t end = w.pos < len ? w.pos : len - 1u;
		buf[end] = '\0';
	}
	if (w.overflow_size || w.pos > (size_t)INT_MAX)
		return -1;
	return (int)w.pos;
}

static int errno_to_sor_err(int err)
{
	switch (err) {
	case EROFS:
		return -SOR_ERR_READ_ONLY;
	case ENOENT:
	case ENODEV:
		return -SOR_ERR_NOT_FOUND;
	case EACCES:
	case EPERM:
		return -SOR_ERR_READ_ONLY;
	default:
		return -SOR_ERR_IO;
	}
}

int sor_m3u_write_fp(const struct sor_m3u_entry *entries, size_t count,
		     const struct sor_m3u_export_opts *opts,
		     FILE *f,
		     struct sor_m3u_export_stats *stats)
{
	struct m3u_writer w = {
		.buf = NULL,
		.cap = 0,
		.pos = 0,
		.overflow_size = false,
		.fp = f,
		.io_err = false
	};

	if (!f || (!entries && count > 0))
		return -SOR_ERR_INVALID_ARG;
	emit_playlist(entries, count, opts, &w, stats);
	if (w.io_err || ferror(f)) {
		int saved = errno;
		return errno_to_sor_err(saved);
	}
	return 0;
}

static int file_sync_handle(FILE *f)
{
	if (fflush(f) != 0)
		return -1;
#if defined(_WIN32)
	return _commit(_fileno(f));
#else
	return fsync(fileno(f));
#endif
}

static int file_unlink_quiet(const char *path)
{
#if defined(_WIN32)
	return _unlink(path);
#else
	return unlink(path);
#endif
}

static int file_atomic_replace(const char *tmp, const char *dst)
{
#if defined(_WIN32)
	return MoveFileExA(tmp, dst,
			   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
		       ? 0
		       : -1;
#else
	return rename(tmp, dst);
#endif
}

int sor_m3u_write_file(const char *path,
		       const struct sor_m3u_entry *entries, size_t count,
		       const struct sor_m3u_export_opts *opts,
		       struct sor_m3u_export_stats *stats)
{
	size_t plen;
	char *tmp;
	char *io_buf;
	FILE *f;
	int rc;
	int saved_errno = 0;

	if (!path || path[0] == '\0' || (!entries && count > 0))
		return -SOR_ERR_INVALID_ARG;
	plen = strlen(path);
	tmp = (char *)malloc(plen + 16u);
	if (!tmp)
		return -SOR_ERR_NO_MEMORY;
	snprintf(tmp, plen + 16u, "%s.tmp", path);

	/* A fresh file only: never write through a link left at that name. */
	file_unlink_quiet(tmp);
	f = fopen(tmp, "wbx");
	if (!f) {
		saved_errno = errno;
		free(tmp);
		errno = saved_errno;
		return errno_to_sor_err(saved_errno);
	}
	io_buf = (char *)malloc(M3U_IO_BUF);
	if (io_buf)
		setvbuf(f, io_buf, _IOFBF, M3U_IO_BUF);

	rc = sor_m3u_write_fp(entries, count, opts, f, stats);
	if (rc != 0)
		saved_errno = errno;
	if (rc == 0 && file_sync_handle(f) != 0) {
		saved_errno = errno;
		rc = errno_to_sor_err(saved_errno);
	}
	if (fclose(f) != 0 && rc == 0) {
		saved_errno = errno;
		rc = errno_to_sor_err(saved_errno);
	}
	free(io_buf);

	if (rc == 0 && file_atomic_replace(tmp, path) != 0) {
		saved_errno = errno;
		rc = errno_to_sor_err(saved_errno);
	}
	if (rc != 0)
		file_unlink_quiet(tmp);
	else
		sor_dir_sync_parent(path);
	free(tmp);
	if (rc != 0)
		errno = saved_errno;
	return rc;
}
