/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <mpd/client.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>

#define URI_MAX 1024
#define TOKEN_LEN 64
#define LRC_MAX (64 * 1024)
#define COVER_MAX (256 * 1024)
#define JSON_MAX (128 * 1024 + 1024)
#define PAGE_SIZE 20
#define DROP_TRACK_MAX (32U * 1024 * 1024)

struct response {
	int status;
	const char *type;
	unsigned char *body;
	size_t length;
	char cookie[TOKEN_LEN + 1];
};

struct replacement {
	char token[TOKEN_LEN + 1], uri[URI_MAX];
	unsigned id;
	uint64_t expires;
	struct stat original;
};

struct request {
	int fd;
	bool post;
	char *path, *query, *type, *cookie, *origin, *host, *csrf;
	unsigned char *body;
	size_t length;
	struct replacement *replacement;
};

struct json {
	char *s;
	size_t length, cap;
	bool failed;
};

struct drop_upload;

struct drop_batch {
	char token[TOKEN_LEN + 1];
	uint64_t expires;
	size_t bytes;
	unsigned files;
};

uint64_t now_ms(void);
bool random_bytes(void *out, size_t n);
bool random_token(char out[TOKEN_LEN + 1]);
bool secret_equal(const char *input, const char *secret, size_t len);
bool parse_uint(const char *s, unsigned max, unsigned *out);
bool query_value(const char *query, const char *key, char *out, size_t cap);
bool query_has_key(const char *query, const char *key);
bool local_uri(const char *uri);
bool valid_utf8(const unsigned char *s, size_t n);
void failure(struct response *r, int status, const char *message);
void json_add(struct json *j, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void json_string(struct json *j, const char *value, size_t limit);
void json_finish(struct json *j, struct response *r);

struct mpd_connection *player_connect(void);
void player_request(const struct request *q, struct response *r, unsigned revision, unsigned library_revision);
void read_lyrics(const struct request *q, struct response *r);
void upload_lyrics(const struct request *q, struct response *r);
void drop_error(struct response *r, int status, const char *message);
void drop_info(struct response *r, const char *csrf);
void drop_rescan(struct response *r);
struct drop_upload *drop_begin(const struct request *q, struct response *r, struct drop_batch *batch);
bool drop_write(struct drop_upload *u, struct response *r, const void *data, size_t len);
void drop_finish(struct drop_upload *u, struct response *r);
void drop_abort(struct drop_upload *u);
