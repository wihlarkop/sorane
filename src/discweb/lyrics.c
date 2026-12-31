/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "web.h"

#include <disc/cardio.h>
#include <disc/lrc.h>
#include <disc/paths.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define CONFIRM_MS 60000
#define NAME_MAX_LEN 255

static bool valid_lrc_name(const char *name)
{
	size_t n = strlen(name);

	if (n <= 4 || n > NAME_MAX_LEN || name[0] == '.')
		return false;
	if (strcasecmp(name + n - 4, ".lrc") != 0)
		return false;
	for (size_t i = 0; i < n; i++) {
		unsigned char c = (unsigned char)name[i];
		if (c < 0x20 || c == 0x7f || c == '/' || c == '\\')
			return false;
	}
	return true;
}

static bool valid_utf8(const unsigned char *s, size_t n)
{
	size_t i = 0;

	while (i < n) {
		unsigned char c = s[i];
		if (c < 0x80) {
			if (c < 0x20 && c != '\t' && c != '\r' && c != '\n')
				return false;
			if (c == 0x7f)
				return false;
			i++;
		} else if ((c & 0xE0) == 0xC0) {
			if (i + 1 >= n || c < 0xC2 || (s[i + 1] & 0xC0) != 0x80)
				return false;
			i += 2;
		} else if ((c & 0xF0) == 0xE0) {
			if (i + 2 >= n || (s[i + 1] & 0xC0) != 0x80 || (s[i + 2] & 0xC0) != 0x80)
				return false;
			if (c == 0xE0 && s[i + 1] < 0xA0)
				return false;
			if (c == 0xED && s[i + 1] >= 0xA0)
				return false;
			i += 3;
		} else if ((c & 0xF8) == 0xF0) {
			if (i + 3 >= n || c > 0xF4 || (s[i + 1] & 0xC0) != 0x80 ||
			    (s[i + 2] & 0xC0) != 0x80 || (s[i + 3] & 0xC0) != 0x80)
				return false;
			if (c == 0xF0 && s[i + 1] < 0x90)
				return false;
			if (c == 0xF4 && s[i + 1] >= 0x90)
				return false;
			i += 4;
		} else {
			return false;
		}
	}
	return true;
}

static bool valid_lrc_body(const unsigned char *body, size_t len)
{
	const unsigned char *text = body;
	size_t tlen = len;

	if (!len || len > LRC_MAX || memchr(body, 0, len))
		return false;
	if (tlen >= 3 && text[0] == 0xEF && text[1] == 0xBB && text[2] == 0xBF) {
		text += 3;
		tlen -= 3;
	}
	if (!tlen || !valid_utf8(text, tlen))
		return false;
	return lrc_has_stamps((const char *)text);
}

static bool make_dest_name(const char *track_base, char out[NAME_MAX_LEN + 1])
{
	const char *dot = strrchr(track_base, '.');
	size_t stem = (dot && dot > track_base) ? (size_t)(dot - track_base) : strlen(track_base);

	if (!stem || stem + 4 > NAME_MAX_LEN || track_base[0] == '.')
		return false;
	memcpy(out, track_base, stem);
	memcpy(out + stem, ".lrc", 5);
	return valid_lrc_name(out);
}

static bool same_file(const struct stat *a, const struct stat *b)
{
	return a->st_dev == b->st_dev && a->st_ino == b->st_ino &&
	       a->st_size == b->st_size && a->st_mtime == b->st_mtime;
}

static int open_subdir(int parent, const char *name)
{
	return openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}

static int walk_track_dir(int root_fd, const char *uri, const char **base_out)
{
	int dir = dup(root_fd);
	const char *p = uri;

	if (dir < 0)
		return -1;
	for (;;) {
		const char *slash = strchr(p, '/');
		if (!slash) {
			*base_out = p;
			return dir;
		}
		size_t n = (size_t)(slash - p);
		if (!n || n > NAME_MAX_LEN) {
			close(dir);
			return -1;
		}
		char part[NAME_MAX_LEN + 1];
		memcpy(part, p, n);
		part[n] = 0;
		int next = open_subdir(dir, part);
		close(dir);
		if (next < 0)
			return -1;
		dir = next;
		p = slash + 1;
	}
}

static bool write_all(int fd, const unsigned char *data, size_t len)
{
	size_t off = 0;

	while (off < len) {
		ssize_t n = write(fd, data + off, len - off);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			return false;
		off += (size_t)n;
	}
	return true;
}

static bool make_tmp_name(char out[32])
{
	unsigned char rnd[6];

	if (!random_bytes(rnd, sizeof(rnd)))
		return false;
	snprintf(out, 32, ".dw-%02x%02x%02x%02x%02x%02x.lrc",
		 rnd[0], rnd[1], rnd[2], rnd[3], rnd[4], rnd[5]);
	return true;
}

static void confirm_conflict(struct replacement *rep, unsigned id, const char *uri,
			     const struct stat *existing, const char *dest_name, struct response *r)
{
	char token[TOKEN_LEN + 1];
	struct json j = { 0 };

	if (!random_token(token)) {
		failure(r, 503, "Secure randomness unavailable");
		return;
	}
	memset(rep, 0, sizeof(*rep));
	memcpy(rep->token, token, sizeof(token));
	snprintf(rep->uri, sizeof(rep->uri), "%s", uri);
	rep->id = id;
	rep->expires = now_ms() + CONFIRM_MS;
	rep->original = *existing;

	json_add(&j, "{\"confirm\":");
	json_string(&j, token, TOKEN_LEN);
	json_add(&j, ",\"file\":");
	json_string(&j, dest_name, NAME_MAX_LEN);
	json_add(&j, ",\"message\":\"Lyrics file already exists. Confirm to replace it.\"}");
	json_finish(&j, r);
	if (r->status == 200)
		r->status = 409;
}

static bool query_has_key(const char *query, const char *key)
{
	size_t n = strlen(key);

	for (const char *p = query; p && *p; ) {
		const char *end = p + strcspn(p, "&");
		if (end - p > (ptrdiff_t)n && p[n] == '=' && !memcmp(p, key, n))
			return true;
		p = *end ? end + 1 : end;
	}
	return false;
}

static bool open_track_context(unsigned id, const char *uri, int *root_fd_out, int *track_fd_out,
			       char dest_name[NAME_MAX_LEN + 1], struct response *r)
{
	char root_canon[PATH_MAX];
	const char *track_base = NULL;
	struct mpd_connection *c = NULL;
	struct mpd_song *song = NULL;
	struct stat track_st;
	int root_fd = -1, track_fd = -1;
	bool ok = false;

	c = player_connect();
	if (!c) {
		failure(r, 503, "Music service unavailable");
		return false;
	}
	song = mpd_run_current_song(c);
	if (!song || mpd_song_get_id(song) != id || strcmp(mpd_song_get_uri(song), uri)) {
		failure(r, 409, "Current track changed");
		goto cleanup;
	}
	mpd_song_free(song);
	song = NULL;
	mpd_connection_free(c);
	c = NULL;

	if (!realpath(disc_music_root(), root_canon)) {
		failure(r, 503, "Music storage unavailable");
		goto cleanup;
	}
	root_fd = open(root_canon, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (root_fd < 0) {
		failure(r, 503, "Music storage unavailable");
		goto cleanup;
	}
	track_fd = walk_track_dir(root_fd, uri, &track_base);
	if (track_fd < 0 || !track_base || fstatat(track_fd, track_base, &track_st, AT_SYMLINK_NOFOLLOW) ||
	    !S_ISREG(track_st.st_mode)) {
		failure(r, 409, "Track file unavailable for lyrics");
		goto cleanup;
	}
	if (!make_dest_name(track_base, dest_name)) {
		failure(r, 400, "Cannot derive lyrics filename for this track");
		goto cleanup;
	}
	*root_fd_out = root_fd;
	*track_fd_out = track_fd;
	root_fd = -1;
	track_fd = -1;
	ok = true;

cleanup:
	if (track_fd >= 0)
		close(track_fd);
	if (root_fd >= 0)
		close(root_fd);
	if (song)
		mpd_song_free(song);
	if (c)
		mpd_connection_free(c);
	return ok;
}

static bool open_existing_lrc(int root_fd, int track_fd, const char *dest_name, const char *target,
			      const char **matched_target, int *fd_out, struct response *r)
{
	static const char *const dirs[] = { "Lyrics", "lyrics", "LRC", "lrc" };
	bool try_track = !strcmp(target, "track") || !strcmp(target, "auto");
	bool try_lyrics = !strcmp(target, "lyrics") || !strcmp(target, "auto");

	if (try_track) {
		int fd = openat(track_fd, dest_name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
		if (fd >= 0) {
			*matched_target = "track";
			*fd_out = fd;
			return true;
		}
		if (errno == ELOOP) {
			failure(r, 409, "Existing lyrics target is not a regular file");
			return false;
		}
		if (errno != ENOENT) {
			failure(r, 503, "Cannot check existing lyrics file");
			return false;
		}
	}
	if (try_lyrics) {
		int parents[2] = { track_fd, root_fd };
		for (size_t p = 0; p < 2; p++) {
			for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
				int sub = open_subdir(parents[p], dirs[i]);
				if (sub < 0)
					continue;
				int fd = openat(sub, dest_name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
				int err = errno;
				close(sub);
				if (fd >= 0) {
					*matched_target = "lyrics";
					*fd_out = fd;
					return true;
				}
				if (err == ELOOP) {
					failure(r, 409, "Existing lyrics target is not a regular file");
					return false;
				}
				if (err != ENOENT) {
					failure(r, 503, "Cannot check existing lyrics file");
					return false;
				}
			}
		}
	}
	failure(r, 404, "No .lrc file found for this track");
	return false;
}

void read_lyrics(const struct request *q, struct response *r)
{
	unsigned id;
	char uri[URI_MAX], target[16] = "auto", dest_name[NAME_MAX_LEN + 1];
	const char *matched_target = NULL;
	int root_fd = -1, track_fd = -1, fd = -1;
	unsigned char *buf = NULL;
	struct stat st;

	if (!query_value(q->query, "id", target, sizeof(target)) || !parse_uint(target, INT_MAX, &id) ||
	    !query_value(q->query, "uri", uri, sizeof(uri)) || !local_uri(uri)) {
		failure(r, 400, "Invalid lyrics request");
		return;
	}
	if (!query_value(q->query, "target", target, sizeof(target)))
		snprintf(target, sizeof(target), "auto");
	if (strcmp(target, "auto") && strcmp(target, "track") && strcmp(target, "lyrics")) {
		failure(r, 400, "Invalid lyrics target");
		return;
	}
	if (!open_track_context(id, uri, &root_fd, &track_fd, dest_name, r))
		return;
	if (!open_existing_lrc(root_fd, track_fd, dest_name, target, &matched_target, &fd, r))
		goto cleanup;
	if (fstat(fd, &st) != 0) {
		failure(r, 503, "Cannot inspect existing lyrics file");
		goto cleanup;
	}
	if (!S_ISREG(st.st_mode)) {
		failure(r, 409, "Existing lyrics target is not a regular file");
		goto cleanup;
	}
	if (st.st_size < 0 || st.st_size > LRC_MAX) {
		failure(r, 413, "Lyrics file exceeds 64 KB limit");
		goto cleanup;
	}

	size_t cap = (size_t)st.st_size + 2;
	if (cap > LRC_MAX + 1)
		cap = LRC_MAX + 1;
	buf = malloc(cap);
	if (!buf) {
		failure(r, 503, "Memory unavailable");
		goto cleanup;
	}
	size_t len = 0;
	for (;;) {
		ssize_t n = read(fd, buf + len, cap - len);
		if (n < 0 && errno == EINTR)
			continue;
		if (n < 0) {
			failure(r, 503, "Could not read lyrics file");
			goto cleanup;
		}
		if (n == 0)
			break;
		len += (size_t)n;
		if (len > LRC_MAX) {
			failure(r, 413, "Lyrics file exceeds 64 KB limit");
			goto cleanup;
		}
	}
	buf[len] = 0;

	const unsigned char *text = buf;
	size_t tlen = len;
	if (memchr(buf, 0, len)) {
		failure(r, 415, "Existing lyrics file is not valid UTF-8");
		goto cleanup;
	}
	if (tlen >= 3 && text[0] == 0xEF && text[1] == 0xBB && text[2] == 0xBF) {
		text += 3;
		tlen -= 3;
	}
	if (!valid_utf8(text, tlen)) {
		failure(r, 415, "Existing lyrics file is not valid UTF-8");
		goto cleanup;
	}

	struct json j = { 0 };
	json_add(&j, "{\"file\":");
	json_string(&j, dest_name, NAME_MAX_LEN);
	json_add(&j, ",\"target\":");
	json_string(&j, matched_target, 16);
	json_add(&j, ",\"text\":");
	json_string(&j, (const char *)text, tlen);
	json_add(&j, "}");
	if (j.failed) {
		free(j.s);
		failure(r, 413, "Lyrics file too large to load");
	} else {
		json_finish(&j, r);
	}

cleanup:
	free(buf);
	if (fd >= 0)
		close(fd);
	if (track_fd >= 0)
		close(track_fd);
	if (root_fd >= 0)
		close(root_fd);
}

void upload_lyrics(const struct request *q, struct response *r)
{
	unsigned id;
	char uri[URI_MAX], name[NAME_MAX_LEN + 1], target[16] = "track", confirm[TOKEN_LEN + 1] = "";
	char dest_name[NAME_MAX_LEN + 1], tmp_name[32] = "";
	struct stat existing, check;
	int root_fd = -1, track_fd = -1, dest_fd = -1, tmp_fd = -1;
	bool has_confirm = false, replacing = false, remounted = false, tmp_created = false;
	struct replacement *rep = q->replacement;

	if (!rep || !query_value(q->query, "id", target, sizeof(target)) || !parse_uint(target, INT_MAX, &id) ||
	    !query_value(q->query, "uri", uri, sizeof(uri)) || !local_uri(uri) ||
	    !query_value(q->query, "name", name, sizeof(name)) || !valid_lrc_name(name)) {
		failure(r, 400, "Invalid lyrics upload request");
		return;
	}
	if (!query_value(q->query, "target", target, sizeof(target)))
		snprintf(target, sizeof(target), "track");
	if (strcmp(target, "track") && strcmp(target, "lyrics")) {
		failure(r, 400, "Invalid lyrics target");
		return;
	}
	if (query_has_key(q->query, "confirm")) {
		if (!query_value(q->query, "confirm", confirm, sizeof(confirm)) || strlen(confirm) != TOKEN_LEN) {
			failure(r, 400, "Invalid confirmation token");
			return;
		}
		has_confirm = true;
	}
	if (!valid_lrc_body(q->body, q->length)) {
		failure(r, 400, "File must be a UTF-8 .lrc with timestamps");
		return;
	}
	if (!open_track_context(id, uri, &root_fd, &track_fd, dest_name, r))
		return;

	if (!strcmp(target, "lyrics")) {
		static const char *const dirs[] = { "Lyrics", "lyrics", "LRC", "lrc" };
		for (size_t i = 0; dest_fd < 0 && i < sizeof(dirs) / sizeof(dirs[0]); i++)
			dest_fd = open_subdir(track_fd, dirs[i]);
		for (size_t i = 0; dest_fd < 0 && i < sizeof(dirs) / sizeof(dirs[0]); i++)
			dest_fd = open_subdir(root_fd, dirs[i]);
		if (dest_fd < 0) {
			failure(r, 409, "No existing Lyrics folder found");
			goto cleanup;
		}
	} else {
		dest_fd = dup(track_fd);
		if (dest_fd < 0) {
			failure(r, 503, "Cannot access track folder");
			goto cleanup;
		}
	}

	if (fstatat(dest_fd, dest_name, &existing, AT_SYMLINK_NOFOLLOW) == 0) {
		if (!S_ISREG(existing.st_mode)) {
			failure(r, 409, "Existing lyrics target is not a regular file");
			goto cleanup;
		}
		bool confirmed = has_confirm && rep->expires > now_ms() && rep->id == id &&
				 !strcmp(rep->uri, uri) && same_file(&existing, &rep->original) &&
				 secret_equal(confirm, rep->token, TOKEN_LEN);
		if (!confirmed) {
			confirm_conflict(rep, id, uri, &existing, dest_name, r);
			goto cleanup;
		}
		replacing = true;
	} else if (errno != ENOENT) {
		failure(r, 503, "Cannot check existing lyrics file");
		goto cleanup;
	}

	errno = 0;
	remounted = disc_card_writable();
	if (!remounted && errno != 0) {
		int err = errno;
		if (err == EBUSY || err == EAGAIN)
			failure(r, 409, "SD card is busy; try again");
		else if (err == EROFS || err == EACCES || err == EPERM)
			failure(r, 409, "SD card is read-only");
		else
			failure(r, 503, "SD card is not writable");
		goto cleanup;
	}
	if (!make_tmp_name(tmp_name)) {
		failure(r, 503, "Secure randomness unavailable");
		goto cleanup;
	}
	tmp_fd = openat(dest_fd, tmp_name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
	if (tmp_fd < 0) {
		int err = errno;
		failure(r, err == ENOSPC || err == EDQUOT ? 507 : 409,
			err == ENOSPC || err == EDQUOT ? "SD card is full" : "Could not create lyrics file");
		goto cleanup;
	}
	tmp_created = true;
	if (!write_all(tmp_fd, q->body, q->length) || fsync(tmp_fd) != 0 || close(tmp_fd) != 0) {
		int err = errno;
		tmp_fd = -1;
		failure(r, err == ENOSPC || err == EDQUOT ? 507 : 500,
			err == ENOSPC || err == EDQUOT ? "SD card is full" : "Could not write lyrics file");
		goto cleanup;
	}
	tmp_fd = -1;

	/* Recheck destination right before atomic rename to guard against races. */
	if (fstatat(dest_fd, dest_name, &check, AT_SYMLINK_NOFOLLOW) == 0) {
		if (!replacing || !S_ISREG(check.st_mode) || !same_file(&check, &rep->original)) {
			failure(r, 409, "Lyrics file changed during upload; please retry");
			goto cleanup;
		}
	} else if (errno != ENOENT || replacing) {
		failure(r, 409, "Lyrics file changed during upload; please retry");
		goto cleanup;
	}

	if (renameat(dest_fd, tmp_name, dest_fd, dest_name) != 0) {
		failure(r, 500, "Could not save lyrics file");
		goto cleanup;
	}
	tmp_created = false;
	(void)fsync(dest_fd);
	if (replacing)
		memset(rep, 0, sizeof(*rep));
	r->status = 204;

cleanup:
	if (tmp_fd >= 0)
		close(tmp_fd);
	if (tmp_created && dest_fd >= 0)
		unlinkat(dest_fd, tmp_name, 0);
	disc_card_restore(remounted);
	if (dest_fd >= 0)
		close(dest_fd);
	if (track_fd >= 0)
		close(track_fd);
	if (root_fd >= 0)
		close(root_fd);
}
