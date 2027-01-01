/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "web.h"

#include <dirent.h>
#include <disc/cardio.h>
#include <disc/paths.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <unistd.h>

#define GIF_MAX (4U * 1024 * 1024)
#define THEME_MAX 4096U
#define BATCH_MAX (96U * 1024 * 1024)
#define BATCH_FILES 5
#define BATCH_MS (15 * 60 * 1000)
#define SD_MARGIN (64U * 1024 * 1024)
#define NAME_MAX_BYTES 120
#define SCAN_MAX 4096
#ifndef RENAME_NOREPLACE
#define RENAME_NOREPLACE 1U
#endif

enum kind { GIF, THEME, TRACK };

static const struct category {
	const char *kind, *dir, *parent;
	size_t max;
	const char *exts[7];
} categories[] = {
	[GIF] = { "gif", "CustomCover", NULL, GIF_MAX, { ".gif" } },
	[THEME] = { "theme", "themes", ".discfw", THEME_MAX, { ".theme" } },
	[TRACK] = { "track", "Inbox", NULL, DROP_TRACK_MAX, { ".flac", ".mp3", ".m4a", ".ogg", ".opus", ".wav" } },
};

struct drop_upload {
	int dir, file;
	bool remounted, temporary, confirm, replacing;
	enum kind kind;
	char name[NAME_MAX_BYTES + 1], temp[TOKEN_LEN + 5];
	size_t length, received;
	struct stat original;
	struct drop_batch *batch;
	struct drop_batch next_batch;
};

/* Hold one streaming write lease at a time across the poll loop. */
static struct drop_upload *active;

static void outcome(struct response *r, int status, const char *result, const char *message,
		    bool confirm, bool saved, const char *batch)
{
	struct json j = { 0 };

	json_add(&j, "{\"outcome\":");
	json_string(&j, result, 32);
	json_add(&j, ",\"message\":");
	json_string(&j, message, 256);
	if (confirm)
		json_add(&j, ",\"canReplace\":true");
	if (saved)
		json_add(&j, ",\"saved\":true");
	if (batch) {
		json_add(&j, ",\"batch\":");
		json_string(&j, batch, TOKEN_LEN);
	}
	json_add(&j, "}");
	json_finish(&j, r);
	if (r->status == 200)
		r->status = status;
}

void drop_error(struct response *r, int status, const char *message)
{
	const char *result = "failed";

	switch (status) {
	case 400: case 405: case 415: result = "invalid"; break;
	case 401: case 403: case 421: result = "unauthorized"; break;
	case 409: result = "conflict"; break;
	case 413: result = "too_large"; break;
	case 423: result = "ro_sd"; break;
	case 507: result = "low_space"; break;
	}
	outcome(r, status, result, message, false, false, NULL);
}

static void io_error(struct response *r, const char *message)
{
	switch (errno) {
	case ENOSPC: case EDQUOT:
		drop_error(r, 507, "SD card has insufficient free space");
		break;
	case EROFS: case EACCES: case EPERM:
		drop_error(r, 423, "SD card is read-only or inaccessible");
		break;
	default:
		drop_error(r, 503, message);
	}
}

static bool ascii_letter(unsigned char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool ascii_digit(unsigned char c)
{
	return c >= '0' && c <= '9';
}

static bool has_control(const unsigned char *s, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (s[i] < 0x20 || s[i] == 0x7f ||
		    (s[i] == 0xc2 && i + 1 < n && s[i + 1] >= 0x80 && s[i + 1] <= 0x9f))
			return true;
	return false;
}

static bool valid_name(enum kind k, const char *name)
{
	const char *ext = strrchr(name, '.');
	const char *first_dot = strchr(name, '.');
	size_t len = strlen(name);
	bool allowed = false;

	if (!ext || name[0] == '.' || name[0] == ' ' || ext[-1] == ' ' ||
	    len > NAME_MAX_BYTES || strstr(name, "..") || strpbrk(name, "/\\:*?\"<>|") ||
	    !valid_utf8((const unsigned char *)name, len) || has_control((const unsigned char *)name, len))
		return false;
	for (size_t i = 0; categories[k].exts[i]; i++)
		allowed |= !strcasecmp(ext, categories[k].exts[i]);
	if (!allowed)
		return false;
	/* Reject names reserved by Windows even on a Linux-mounted SD card. */
	size_t stem = (size_t)(first_dot - name);
	while (stem && name[stem - 1] == ' ')
		stem--;
	if ((stem == 3 && (!strncasecmp(name, "CON", 3) || !strncasecmp(name, "PRN", 3) ||
			   !strncasecmp(name, "AUX", 3) || !strncasecmp(name, "NUL", 3))) ||
	    (stem == 4 && (!strncasecmp(name, "COM", 3) || !strncasecmp(name, "LPT", 3)) &&
	     ascii_digit(name[3])))
		return false;
	if (k == THEME) {
		if (strcmp(ext, ".theme") || ext - name > 32)
			return false;
		for (const char *p = name; p < ext; p++)
			if (!ascii_letter(*p) && !ascii_digit(*p) && *p != '_' && *p != '-')
				return false;
	}
	return true;
}

static int open_dir(int parent, const char *name)
{
	return openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}

/* Require a mounted filesystem, so an absent card cannot receive rootfs writes. */
static int open_card(void)
{
	const char *p = disc_music_root();
	struct stat card, parent_st;
	int fd;

	if (*p != '/') {
		errno = EINVAL;
		return -1;
	}
	fd = open_dir(AT_FDCWD, "/");
	for (p++; fd >= 0 && *p; ) {
		size_t n = strcspn(p, "/");
		char part[NAME_MAX + 1];

		if (!n || n > NAME_MAX || (n == 1 && p[0] == '.') || (n == 2 && !memcmp(p, "..", 2))) {
			close(fd);
			errno = EINVAL;
			return -1;
		}
		memcpy(part, p, n);
		part[n] = 0;
		int next = open_dir(fd, part);
		int err = errno;
		close(fd);
		errno = err;
		fd = next;
		p += n + (p[n] == '/');
	}
	if (fd < 0)
		return -1;
	int parent = open_dir(fd, "..");
	if (parent < 0 || fstat(fd, &card) || fstat(parent, &parent_st) || card.st_dev == parent_st.st_dev) {
		if (parent >= 0)
			close(parent);
		close(fd);
		errno = ENODEV;
		return -1;
	}
	close(parent);
	return fd;
}

static int subdir(int parent, const char *name, bool create, dev_t dev)
{
	struct stat st;
	int fd = open_dir(parent, name);

	if (fd < 0 && errno == ENOENT && create) {
		if (mkdirat(parent, name, 0755) == 0) {
			if (fsync(parent))
				return -1;
		} else if (errno != EEXIST) {
			return -1;
		}
		fd = open_dir(parent, name);
	}
	if (fd >= 0 && (fstat(fd, &st) || st.st_dev != dev)) {
		close(fd);
		errno = EXDEV;
		return -1;
	}
	return fd;
}

static int destination(int root, enum kind k, bool create)
{
	struct stat st;
	int parent = root;
	const struct category *cat = &categories[k];

	if (fstat(root, &st))
		return -1;
	if (cat->parent) {
		parent = subdir(root, cat->parent, create, st.st_dev);
		if (parent < 0)
			return -1;
	}
	int fd = subdir(parent, cat->dir, create, st.st_dev);
	int err = errno;
	if (parent != root)
		close(parent);
	errno = err;
	return fd;
}

static bool free_bytes(int fd, uint64_t *bytes, uint64_t *block)
{
	struct statvfs v;
	if (fstatvfs(fd, &v))
		return false;
	uint64_t unit = v.f_frsize ? v.f_frsize : v.f_bsize;
	if (!unit) {
		errno = EIO;
		return false;
	}
	*bytes = v.f_bavail > UINT64_MAX / unit ? UINT64_MAX : (uint64_t)v.f_bavail * unit;
	if (block)
		*block = unit;
	return true;
}

static bool has_space(int fd, size_t remaining, struct response *r)
{
	uint64_t available, block, reserve = (uint64_t)SD_MARGIN + remaining;

	if (!free_bytes(fd, &available, &block))
		io_error(r, "Could not read SD free space");
	/* Leave room for block rounding and directory metadata during publication. */
	else if (available < reserve || (available - reserve) / block < 4)
		drop_error(r, 507, "The SD card needs at least 64 MiB free after saving");
	else
		return true;
	return false;
}

static int count_files(int root, enum kind k)
{
	int fd = destination(root, k, false);

	if (fd < 0)
		return errno == ENOENT ? 0 : -1;
	DIR *dir = fdopendir(fd);
	if (!dir) {
		close(fd);
		return -1;
	}
	int count = 0;
	for (unsigned i = 0; i <= SCAN_MAX; i++) {
		errno = 0;
		struct dirent *entry = readdir(dir);
		if (!entry || i == SCAN_MAX) {
			if (entry || errno)
				count = -1;
			break;
		}
		if (!valid_name(k, entry->d_name))
			continue;
		struct stat st;
		if (fstatat(fd, entry->d_name, &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISREG(st.st_mode))
			count++;
	}
	closedir(dir);
	return count;
}

void drop_info(struct response *r, const char *csrf)
{
	struct json j = { 0 };
	uint64_t bytes;
	int root = open_card(), gifs = -1, themes = -1;

	json_add(&j, "{\"csrf\":");
	json_string(&j, csrf, TOKEN_LEN);
	json_add(&j, ",\"gifMax\":%u,\"themeMax\":%u,\"trackMax\":%u,\"batchMax\":%u,\"batchFiles\":%d",
		 GIF_MAX, THEME_MAX, DROP_TRACK_MAX, BATCH_MAX, BATCH_FILES);
	if (root >= 0 && free_bytes(root, &bytes, NULL)) {
		json_add(&j, ",\"freeBytes\":%" PRIu64, bytes);
		gifs = count_files(root, GIF);
		themes = count_files(root, THEME);
	} else {
		json_add(&j, ",\"freeBytes\":null");
	}
	if (root >= 0)
		close(root);
	if (gifs >= 0)
		json_add(&j, ",\"gifs\":%d", gifs);
	else
		json_add(&j, ",\"gifs\":null");
	if (themes >= 0)
		json_add(&j, ",\"themes\":%d", themes);
	else
		json_add(&j, ",\"themes\":null");
	json_add(&j, "}");
	json_finish(&j, r);
}

static bool prepare_batch(struct drop_upload *u, struct drop_batch *batch,
			  const char *query, struct response *r)
{
	char token[TOKEN_LEN + 1];

	if (query_has_key(query, "batch")) {
		if (!query_value(query, "batch", token, sizeof(token)) || strlen(token) != TOKEN_LEN ||
		    batch->expires <= now_ms() || !secret_equal(token, batch->token, TOKEN_LEN)) {
			drop_error(r, 400, "Audio batch expired or changed. Start a new selection.");
			return false;
		}
		u->next_batch = *batch;
	} else if (!random_token(u->next_batch.token)) {
		drop_error(r, 503, "Could not create audio batch");
		return false;
	}
	if (u->next_batch.files >= BATCH_FILES || u->length > BATCH_MAX - u->next_batch.bytes) {
		drop_error(r, 413, "Audio batches are limited to five tracks and 96 MiB");
		return false;
	}
	u->batch = batch;
	u->next_batch.files++;
	u->next_batch.bytes += u->length;
	return true;
}

static void conflict(struct response *r, const char *message)
{
	outcome(r, 409, "conflict", message, true, false, NULL);
}

void drop_abort(struct drop_upload *u)
{
	if (!u)
		return;
	if (u->file >= 0)
		close(u->file);
	if (u->temporary && unlinkat(u->dir, u->temp, 0) && errno != ENOENT)
		perror("discweb: remove Quick Drop temporary file");
	if (u->dir >= 0)
		close(u->dir);
	disc_card_restore(u->remounted);
	active = NULL;
	free(u);
}

struct drop_upload *drop_begin(const struct request *q, struct response *r, struct drop_batch *batch)
{
	char kind[8], name[NAME_MAX_BYTES + 1], confirm[2], random[TOKEN_LEN + 1];
	size_t k;
	int root = -1;

	if (!query_value(q->query, "kind", kind, sizeof(kind)))
		kind[0] = 0;
	for (k = 0; k < sizeof(categories) / sizeof(categories[0]); k++)
		if (!strcmp(kind, categories[k].kind))
			break;
	bool overwrite = query_has_key(q->query, "confirm");
	if (k == sizeof(categories) / sizeof(categories[0]) ||
	    !query_value(q->query, "name", name, sizeof(name)) || !valid_name(k, name) || !q->length ||
	    (overwrite && (!query_value(q->query, "confirm", confirm, sizeof(confirm)) || strcmp(confirm, "1"))) ||
	    (k != TRACK && query_has_key(q->query, "batch"))) {
		drop_error(r, 400, "Invalid upload category, filename, or request");
		return NULL;
	}
	if (q->length > categories[k].max) {
		drop_error(r, 413, "File exceeds the Quick Drop size limit");
		return NULL;
	}
	if (active) {
		drop_error(r, 503, "Another Quick Drop upload is in progress");
		return NULL;
	}
	struct drop_upload *u = calloc(1, sizeof(*u));
	if (!u) {
		drop_error(r, 503, "Upload memory unavailable");
		return NULL;
	}
	u->dir = u->file = -1;
	u->kind = k;
	u->length = q->length;
	u->confirm = overwrite;
	memcpy(u->name, name, strlen(name) + 1);
	if (k == TRACK && !prepare_batch(u, batch, q->query, r))
		goto fail;
	root = open_card();
	if (root < 0) {
		io_error(r, "No SD card is mounted");
		goto fail;
	}
	u->dir = destination(root, k, false);
	if (u->dir >= 0 && fstatat(u->dir, name, &u->original, AT_SYMLINK_NOFOLLOW) == 0) {
		if (!S_ISREG(u->original.st_mode)) {
			drop_error(r, 409, "The destination is not a regular file");
			goto fail;
		}
		if (!overwrite) {
			conflict(r, "A file with this name already exists");
			goto fail;
		}
		u->replacing = true;
	} else if (errno != ENOENT) {
		io_error(r, "Could not check the upload destination");
		goto fail;
	}
	if (!has_space(root, q->length, r))
		goto fail;
	errno = 0;
	u->remounted = disc_card_writable();
	if (!u->remounted && errno) {
		int err = errno;
		struct statvfs v;
		if (fstatvfs(root, &v) == 0 && (v.f_flag & ST_RDONLY))
			drop_error(r, 423, "Could not remount the SD card writable");
		else {
			errno = err;
			io_error(r, "SD card is unavailable for writing");
		}
		goto fail;
	}
	if (u->dir < 0)
		u->dir = destination(root, k, true);
	if (u->dir < 0) {
		io_error(r, "Could not create the upload destination");
		goto fail;
	}
	if (!has_space(u->dir, q->length, r))
		goto fail;
	if (!random_token(random)) {
		drop_error(r, 503, "Could not create a temporary filename");
		goto fail;
	}
	snprintf(u->temp, sizeof(u->temp), ".dw-%s", random);
	u->file = openat(u->dir, u->temp, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
	if (u->file < 0) {
		io_error(r, "Could not create a temporary upload file");
		goto fail;
	}
	u->temporary = true;
	close(root);
	active = u;
	return u;

fail:
	if (root >= 0)
		close(root);
	drop_abort(u);
	return NULL;
}

bool drop_write(struct drop_upload *u, struct response *r, const void *data, size_t len)
{
	const unsigned char *p = data;

	if (len > u->length - u->received) {
		drop_error(r, 400, "Upload exceeded its declared length");
		return false;
	}
	while (len) {
		ssize_t n = write(u->file, p, len);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			if (!n)
				errno = EIO;
			io_error(r, "Could not write the upload to the SD card");
			return false;
		}
		p += n;
		len -= (size_t)n;
		u->received += (size_t)n;
	}
	return true;
}

static bool theme_scalar(const char *s)
{
	if (s[0] == '#')
		return strlen(s) == 7 && strspn(s + 1, "0123456789aAbBcCdDeEfF") == 6;
	if (!strcmp(s, "true") || !strcmp(s, "false"))
		return true;
	if (*s == '-' || *s == '+')
		s++;
	return *s && s[strspn(s, "0123456789")] == 0;
}

static void trim_tail(char *s, const char *space)
{
	for (size_t n = strlen(s); n && strchr(space, s[n - 1]); )
		s[--n] = 0;
}

static bool valid_theme(char *text, size_t len)
{
	if (!valid_utf8((const unsigned char *)text, len) ||
	    strpbrk(text, "$`;&|<>\\\"'(){}[]!*?%~"))
		return false;
	bool has_assignment = false;
	char *line;
	while ((line = strsep(&text, "\n"))) {
		trim_tail(line, " \t\r");
		line += strspn(line, " \t");
		if (strchr(line, '\r'))
			return false;
		if (!*line || *line == '#')
			continue;
		char *value = strchr(line, '=');
		if (!value)
			return false;
		*value++ = 0;
		trim_tail(line, " \t");
		value += strspn(value, " \t");
		if ((!ascii_letter(*line) && *line != '_') || !theme_scalar(value))
			return false;
		for (; *line; line++)
			if (!ascii_letter(*line) && !ascii_digit(*line) && *line != '_')
				return false;
		has_assignment = true;
	}
	return has_assignment;
}

static bool validate_file(const struct drop_upload *u, struct response *r)
{
	unsigned char data[THEME_MAX + 1];
	size_t need = u->kind == GIF ? 13 : u->length, off = 0;

	if (u->kind == TRACK)
		return true;
	if (need > u->length) {
		drop_error(r, 400, "Incomplete GIF header");
		return false;
	}
	while (off < need) {
		ssize_t n = pread(u->file, data + off, need - off, (off_t)off);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			drop_error(r, 503, "Could not read back the temporary upload");
			return false;
		}
		off += (size_t)n;
	}
	if (u->kind == GIF) {
		unsigned width = data[6] | ((unsigned)data[7] << 8);
		unsigned height = data[8] | ((unsigned)data[9] << 8);
		if ((!memcmp(data, "GIF87a", 6) || !memcmp(data, "GIF89a", 6)) &&
		    width && width <= 512 && height && height <= 512)
			return true;
		drop_error(r, 400, "GIF needs a valid header and dimensions from 1 to 512 pixels");
	} else {
		data[need] = 0;
		if (valid_theme((char *)data, need))
			return true;
		drop_error(r, 400, "Theme needs safe UTF-8 key=value lines");
	}
	return false;
}

static bool same_inode(const struct stat *a, const struct stat *b)
{
	return a->st_dev == b->st_dev && a->st_ino == b->st_ino;
}

static bool destination_current(const struct drop_upload *u)
{
	struct stat a, b, file, named;
	int root = open_card();
	int dir = root < 0 ? -1 : destination(root, u->kind, false);
	bool same = dir >= 0 && fstat(dir, &a) == 0 && fstat(u->dir, &b) == 0 &&
		    same_inode(&a, &b) && fstat(u->file, &file) == 0 &&
		    fstatat(dir, u->temp, &named, AT_SYMLINK_NOFOLLOW) == 0 && same_inode(&file, &named);

	if (dir >= 0)
		close(dir);
	if (root >= 0)
		close(root);
	return same;
}

static bool publish(struct drop_upload *u, struct response *r)
{
	struct stat st;
	if (fstatat(u->dir, u->name, &st, AT_SYMLINK_NOFOLLOW) == 0) {
		if (!S_ISREG(st.st_mode)) {
			drop_error(r, 409, "The destination is not a regular file");
			return false;
		}
		if (!u->replacing || !same_inode(&st, &u->original) || st.st_size != u->original.st_size ||
		    st.st_mtim.tv_sec != u->original.st_mtim.tv_sec || st.st_mtim.tv_nsec != u->original.st_mtim.tv_nsec) {
			conflict(r, "The destination changed during upload");
			return false;
		}
	} else if (errno != ENOENT || u->replacing) {
		drop_error(r, 409, "The destination changed during upload");
		return false;
	}
	if (u->confirm) {
		if (renameat(u->dir, u->temp, u->dir, u->name) == 0) {
			u->temporary = false;
			return true;
		}
	} else {
#ifdef SYS_renameat2
		/* RENAME_NOREPLACE via syscall for toolchains without a libc wrapper. */
		if (syscall(SYS_renameat2, u->dir, u->temp, u->dir, u->name, RENAME_NOREPLACE) == 0) {
			u->temporary = false;
			return true;
		}
		if (errno != ENOSYS && errno != EINVAL && errno != EOPNOTSUPP)
			goto publish_error;
#endif
		if (linkat(u->dir, u->temp, u->dir, u->name, 0) == 0)
			return true;
		if (errno == EPERM || errno == EOPNOTSUPP || errno == ENOSYS) {
			conflict(r, "This SD filesystem requires replacement permission to save atomically");
			return false;
		}
	}
#ifdef SYS_renameat2
publish_error:
#endif
	if (errno == EEXIST)
		conflict(r, "A file with this name already exists");
	else
		io_error(r, "Could not save the upload");
	return false;
}

void drop_finish(struct drop_upload *u, struct response *r)
{
	if (u->received != u->length) {
		drop_error(r, 400, "Incomplete upload");
		return;
	}
	if (!validate_file(u, r))
		return;
	if (fsync(u->file)) {
		io_error(r, "Could not flush the upload to the SD card");
		return;
	}
	if (!has_space(u->dir, 0, r))
		return;
	if (!destination_current(u)) {
		drop_error(r, 503, "The SD card or upload folder changed");
		return;
	}
	int err = close(u->file);
	u->file = -1;
	if (err) {
		io_error(r, "Could not close the temporary upload");
		return;
	}
	if (!publish(u, r))
		return;
	if (u->batch) {
		u->next_batch.expires = now_ms() + BATCH_MS;
		*u->batch = u->next_batch;
	}
	if (u->temporary && unlinkat(u->dir, u->temp, 0) == 0)
		u->temporary = false;
	if (fsync(u->dir) || u->temporary) {
		outcome(r, 500, "failed", "File was saved, but SD sync or temporary file cleanup failed",
			false, true, NULL);
		return;
	}
	outcome(r, 200, "done", "File saved", false, true, u->batch ? u->batch->token : NULL);
}

void drop_rescan(struct response *r)
{
	struct mpd_connection *c = player_connect();

	if (!c) {
		drop_error(r, 503, "Music service unavailable");
		return;
	}
	unsigned job = mpd_run_update(c, "Inbox");
	if (job) {
		outcome(r, 200, "done", "Inbox scan queued", false, false, NULL);
	} else if (mpd_connection_get_error(c) == MPD_ERROR_SERVER) {
		drop_error(r, 503, "Music service rejected the Inbox scan");
	} else {
		drop_error(r, 504, "Could not confirm whether the Inbox scan was queued");
	}
	mpd_connection_free(c);
}
