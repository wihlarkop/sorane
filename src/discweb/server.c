/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "web.h"

#include <arpa/inet.h>
#include <disc/conn.h>
#include <disc/fs.h>
#include <disc/settings.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define CLIENTS 8
#define WAITERS 4
#define SESSIONS 4
#define SESSION_SECONDS (12 * 60 * 60)
#define HEAD_MAX 8192
#define LINE_MAX_BYTES 3400
#define HEADER_FIELDS 32
#define HEADER_MS 4000
#define BODY_MS 6000
#define DROP_IDLE_MS 10000
#define DROP_TOTAL_MS 120000
#define DROP_CHUNK (16 * 1024)
#define DRAIN_MS 1000
#define DRAIN_MAX (64 * 1024)
#define WRITE_MS 5000
#define WAIT_MS 22000
#define RECONNECT_MS 5000
#define PIN_LIMIT 5
#define PIN_WINDOW_MS 60000
#define DEFAULT_PORT 8080
#define COOKIE "discweb"

static const char policy[] =
	"Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self'; "
	"connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'; object-src 'none'\r\n"
	"X-Content-Type-Options: nosniff\r\n"
	"Referrer-Policy: no-referrer\r\n"
	"Cache-Control: no-store\r\n";

struct session {
	char token[TOKEN_LEN + 1], csrf[TOKEN_LEN + 1];
	uint64_t expires;
	struct replacement replacement;
	struct drop_batch batch;
};

enum phase { HEAD, BODY, UPLOAD, WAIT, WRITE, DRAIN };

struct client {
	struct request req;
	enum phase phase;
	uint64_t deadline;
	char head[HEAD_MAX + 1];
	size_t received;
	unsigned since;
	struct session *session;
	struct drop_upload *upload;
	uint64_t upload_limit;
	struct response res;
	char reply[1024];
	size_t reply_length, sent;
};

static struct client clients[CLIENTS];
static struct session sessions[SESSIONS];
static char pin[7], host[80], origin[88];
static uint64_t pin_window;
static unsigned pin_attempts, revision = 1, library_revision = 1;
static volatile sig_atomic_t stopping;

uint64_t now_ms(void)
{
	struct timespec ts = { 0 };

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

bool random_bytes(void *out, size_t n)
{
	/* The stock kernel and libc predate some getrandom() wrappers. */
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	unsigned char *p = out;

	if (fd < 0)
		return false;
	while (n) {
		ssize_t got = read(fd, p, n);
		if (got < 0 && errno == EINTR)
			continue;
		if (got <= 0)
			break;
		p += got;
		n -= (size_t)got;
	}
	close(fd);
	return n == 0;
}

bool random_token(char out[TOKEN_LEN + 1])
{
	static const char hex[] = "0123456789abcdef";
	unsigned char buf[TOKEN_LEN / 2];

	if (!random_bytes(buf, sizeof(buf)))
		return false;
	for (size_t i = 0; i < sizeof(buf); i++) {
		out[i * 2] = hex[buf[i] >> 4];
		out[i * 2 + 1] = hex[buf[i] & 15];
	}
	out[TOKEN_LEN] = 0;
	return true;
}

bool secret_equal(const char *input, const char *secret, size_t len)
{
	volatile unsigned diff = 0;

	for (size_t i = 0; i < len; i++)
		diff |= (unsigned char)input[i] ^ (unsigned char)secret[i];
	return diff == 0;
}

bool parse_uint(const char *s, unsigned max, unsigned *out)
{
	unsigned n = 0;

	if (!s || !*s)
		return false;
	for (; *s; s++) {
		unsigned digit = (unsigned char)*s - (unsigned)'0';
		if (digit > 9 || n > max / 10 || (n == max / 10 && digit > max % 10))
			return false;
		n = n * 10 + digit;
	}
	*out = n;
	return true;
}

static int hex_value(unsigned char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	c |= 0x20;
	return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static bool decode(const char *p, const char *end, char *out, size_t cap)
{
	size_t n = 0;

	while (p < end) {
		unsigned char c = *p++;
		if (c == '%') {
			if (end - p < 2)
				return false;
			int hi = hex_value(p[0]), lo = hex_value(p[1]);
			if (hi < 0 || lo < 0)
				return false;
			c = (unsigned char)(hi * 16 + lo);
			p += 2;
		} else if (c == '+') {
			c = ' ';
		}
		if (c < 0x20 || c == 0x7f || n + 1 >= cap)
			return false;
		out[n++] = (char)c;
	}
	out[n] = 0;
	return true;
}

bool query_value(const char *query, const char *key, char *out, size_t cap)
{
	const char *p = query;
	size_t n = strlen(key);
	bool found = false;

	if (!p)
		return false;
	for (; *p;) {
		const char *end = p + strcspn(p, "&");
		if (end - p > (ptrdiff_t)n && p[n] == '=' && !memcmp(p, key, n)) {
			if (found || !decode(p + n + 1, end, out, cap))
				return false;
			found = true;
		}
		p = *end ? end + 1 : end;
	}
	return found;
}

bool local_uri(const char *uri)
{
	if (!*uri || strlen(uri) >= URI_MAX || strcspn(uri, ":/") < strcspn(uri, "/"))
		return false;
	for (const char *p = uri; ; ) {
		size_t n = strcspn(p, "/");
		if (!n || (n == 1 && p[0] == '.') || (n == 2 && p[0] == '.' && p[1] == '.'))
			return false;
		for (size_t i = 0; i < n; i++)
			if ((unsigned char)p[i] < 0x20 || p[i] == 0x7f || p[i] == '\\')
				return false;
		if (!p[n])
			return true;
		p += n + 1;
	}
}

void failure(struct response *r, int status, const char *message)
{
	r->status = status;
	r->type = "text/plain; charset=utf-8";
	r->body = (unsigned char *)strdup(message);
	r->length = r->body ? strlen(message) : 0;
}

void json_add(struct json *j, const char *fmt, ...)
{
	va_list ap;
	int n;

	if (j->failed)
		return;
	va_start(ap, fmt);
	n = vsnprintf(j->s ? j->s + j->length : NULL, j->cap - j->length, fmt, ap);
	va_end(ap);
	if (n < 0 || (size_t)n >= JSON_MAX - j->length) {
		j->failed = true;
		return;
	}
	if ((size_t)n >= j->cap - j->length) {
		size_t cap = j->cap ? j->cap * 2 : 512;
		while (cap <= j->length + (size_t)n)
			cap *= 2;
		char *s = realloc(j->s, cap);
		if (!s) {
			j->failed = true;
			return;
		}
		j->s = s;
		j->cap = cap;
		va_start(ap, fmt);
		vsnprintf(s + j->length, cap - j->length, fmt, ap);
		va_end(ap);
	}
	j->length += (size_t)n;
}

void json_string(struct json *j, const char *value, size_t limit)
{
	const unsigned char *s = (const unsigned char *)(value ? value : "");
	size_t n = strnlen((const char *)s, limit);

	if (n == limit && s[n]) {
		while (n > 0 && (s[n] & 0xC0) == 0x80)
			n--;
	}
	json_add(j, "\"");
	for (size_t i = 0; i < n; i++) {
		if (s[i] == '"' || s[i] == '\\')
			json_add(j, "\\%c", s[i]);
		else if (s[i] == '\n')
			json_add(j, "\\n");
		else if (s[i] == '\r')
			json_add(j, "\\r");
		else if (s[i] == '\t')
			json_add(j, "\\t");
		else if (s[i] < 0x20)
			json_add(j, "\\u%04x", (unsigned)s[i]);
		else
			json_add(j, "%c", s[i]);
	}
	json_add(j, "\"");
}

void json_finish(struct json *j, struct response *r)
{
	if (j->failed) {
		free(j->s);
		failure(r, 503, "Response exceeded its limit");
		return;
	}
	r->status = 200;
	r->type = "application/json; charset=utf-8";
	r->body = (unsigned char *)j->s;
	r->length = j->length;
}

static const char *reason(int status)
{
	switch (status) {
	case 200: return "OK";
	case 204: return "No Content";
	case 400: return "Bad Request";
	case 401: return "Unauthorized";
	case 403: return "Forbidden";
	case 404: return "Not Found";
	case 405: return "Method Not Allowed";
	case 409: return "Conflict";
	case 413: return "Content Too Large";
	case 415: return "Unsupported Media Type";
	case 421: return "Misdirected Request";
	case 423: return "Locked";
	case 429: return "Too Many Requests";
	case 500: return "Internal Server Error";
	case 503: return "Service Unavailable";
	case 504: return "Gateway Timeout";
	case 507: return "Insufficient Storage";
	default: return "Error";
	}
}

static bool drop_route(const struct request *q)
{
	return q->path && (!strcmp(q->path, "/api/upload") || !strcmp(q->path, "/api/drop-info") ||
			   !strcmp(q->path, "/api/drop-rescan"));
}

static void close_client(struct client *c)
{
	close(c->req.fd);
	drop_abort(c->upload);
	free(c->req.body);
	free(c->res.body);
	c->req.fd = -1;
}

static void start_reply(struct client *c)
{
	struct response *r = &c->res;
	char cookie[160] = "";

	if (r->cookie[0])
		snprintf(cookie, sizeof(cookie), "Set-Cookie: " COOKIE "=%s; Path=/; HttpOnly; SameSite=Strict; Max-Age=%d\r\n",
			 r->cookie, SESSION_SECONDS);
	int n = snprintf(c->reply, sizeof(c->reply),
			 "HTTP/1.1 %d %s\r\nConnection: close\r\nContent-Length: %zu\r\n%s%s%s%s%s%s\r\n",
			 r->status, reason(r->status), r->length,
			 r->type ? "Content-Type: " : "", r->type ? r->type : "", r->type ? "\r\n" : "",
			 policy, cookie,
			 r->status == 429 ? "Retry-After: 60\r\n" : r->status == 405 ? "Allow: GET, POST\r\n" : "");
	if (n < 0 || (size_t)n >= sizeof(c->reply)) {
		close_client(c);
		return;
	}
	c->reply_length = (size_t)n;
	c->phase = WRITE;
	c->deadline = now_ms() + WRITE_MS;
}

static void send_error(struct client *c, int status, const char *message)
{
	if (drop_route(&c->req))
		drop_error(&c->res, status, message);
	else
		failure(&c->res, status, message);
	start_reply(c);
}

static void write_reply(struct client *c)
{
	size_t offset = c->sent;
	const void *data;
	size_t n;

	if (offset < c->reply_length) {
		data = c->reply + offset;
		n = c->reply_length - offset;
	} else {
		offset -= c->reply_length;
		data = c->res.body ? c->res.body + offset : NULL;
		n = c->res.length - offset;
	}
	if (n) {
		ssize_t written = send(c->req.fd, data, n, MSG_NOSIGNAL);
		if (written < 0 && (errno == EAGAIN || errno == EINTR))
			return;
		if (written <= 0) {
			close_client(c);
			return;
		}
		c->sent += (size_t)written;
	}
	if (c->sent == c->reply_length + c->res.length) {
		/* Give a sender that still has body bytes in flight time to receive an early error. */
		if (c->req.post && drop_route(&c->req) && c->res.status >= 400 &&
		    shutdown(c->req.fd, SHUT_WR) == 0) {
			c->phase = DRAIN;
			c->deadline = now_ms() + DRAIN_MS;
			c->received = 0;
		} else {
			close_client(c);
		}
	}
}

static struct session *authenticate(const char *cookie)
{
	const size_t key_len = sizeof(COOKIE "=") - 1;
	const char *token = NULL;
	uint64_t now = now_ms();
	struct session *match = NULL;

	for (const char *p = cookie; p && *p; ) {
		p += strspn(p, " \t");
		size_t n = strcspn(p, ";");
		if (n >= key_len && !memcmp(p, COOKIE "=", key_len)) {
			if (token || n != key_len + TOKEN_LEN)
				return NULL;
			token = p + key_len;
		}
		p += n;
		if (*p)
			p++;
	}
	if (!token)
		return NULL;
	for (size_t i = 0; i < SESSIONS; i++)
		if (secret_equal(token, sessions[i].token, TOKEN_LEN) && sessions[i].expires > now)
			match = &sessions[i];
	return match;
}

static void pair(const struct request *q, struct response *r)
{
	uint64_t now = now_ms();
	struct session *slot = NULL;
	char token[TOKEN_LEN + 1], csrf[TOKEN_LEN + 1];

	if (now >= pin_window) {
		pin_window = now + PIN_WINDOW_MS;
		pin_attempts = 0;
	}
	if (pin_attempts >= PIN_LIMIT) {
		failure(r, 429, "Too many PIN attempts. Try again in a minute.");
		return;
	}
	if (q->length != sizeof(pin) - 1 || !secret_equal((const char *)q->body, pin, sizeof(pin) - 1)) {
		if (++pin_attempts == PIN_LIMIT)
			pin_window = now + PIN_WINDOW_MS;
		failure(r, 401, "PIN did not match");
		return;
	}
	for (size_t i = 0; i < SESSIONS; i++)
		if (sessions[i].expires <= now) {
			slot = &sessions[i];
			break;
		}
	if (!slot) {
		failure(r, 503, "All pairing slots are occupied. Turn Web remote off and on to clear them.");
		return;
	}
	if (!random_token(token) || !random_token(csrf)) {
		failure(r, 503, "Secure randomness unavailable");
		return;
	}
	memset(slot, 0, sizeof(*slot));
	memcpy(slot->token, token, sizeof(token));
	memcpy(slot->csrf, csrf, sizeof(csrf));
	slot->expires = now + (uint64_t)SESSION_SECONDS * 1000;
	r->status = 204;
	memcpy(r->cookie, token, sizeof(token));
}

static const struct asset {
	const char *route, *file, *type;
} assets[] = {
	{ "/", "web/index.html", "text/html; charset=utf-8" },
	{ "/app.css", "web/app.css", "text/css; charset=utf-8" },
	{ "/app.js", "web/app.js", "text/javascript; charset=utf-8" },
	{ "/studio.js", "web/studio.js", "text/javascript; charset=utf-8" },
};

static const struct asset *find_asset(const char *path)
{
	for (size_t i = 0; i < sizeof(assets) / sizeof(assets[0]); i++)
		if (!strcmp(path, assets[i].route))
			return &assets[i];
	return NULL;
}

static void serve_asset(const struct asset *asset, struct response *r)
{
	struct stat st;
	int fd = open(disc_share_path(asset->file), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);

	if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > 65536) {
		if (fd >= 0)
			close(fd);
		failure(r, 503, "Site file unavailable");
		return;
	}
	size_t len = (size_t)st.st_size;
	unsigned char *buf = malloc(len);
	size_t off = 0;
	while (buf && off < len) {
		ssize_t n = read(fd, buf + off, len - off);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			break;
		off += (size_t)n;
	}
	close(fd);
	if (off != len) {
		free(buf);
		failure(r, 503, "Site file unavailable");
		return;
	}
	*r = (struct response){ .status = 200, .type = asset->type, .body = buf, .length = len };
}

static void event_reply(struct client *c)
{
	if (c->session->expires <= now_ms()) {
		send_error(c, 401, "Pair to continue");
		return;
	}
	struct json j = { 0 };
	json_add(&j, "{\"revision\":%u}", revision);
	json_finish(&j, &c->res);
	start_reply(c);
}

static void handle_request(struct client *c)
{
	struct request *q = &c->req;
	const struct asset *asset = find_asset(q->path);

	if (asset) {
		serve_asset(asset, &c->res);
	} else if (!strcmp(q->path, "/api/pair")) {
		pair(q, &c->res);
	} else if (!strcmp(q->path, "/api/events")) {
		char number[16];
		unsigned waiting = 0;
		for (size_t i = 0; i < CLIENTS; i++)
			waiting += clients[i].req.fd >= 0 && clients[i].phase == WAIT;
		if (!query_value(q->query, "since", number, sizeof(number)) || !parse_uint(number, UINT32_MAX, &c->since))
			send_error(c, 400, "Invalid event revision");
		else if (c->since != revision)
			event_reply(c);
		else if (waiting >= WAITERS)
			send_error(c, 503, "Too many live connections");
		else {
			c->phase = WAIT;
			c->deadline = now_ms() + WAIT_MS;
			if (c->deadline > c->session->expires)
				c->deadline = c->session->expires;
		}
		return;
	} else if (!strcmp(q->path, "/api/lyrics")) {
		if (q->post) {
			q->replacement = &c->session->replacement;
			upload_lyrics(q, &c->res);
		} else {
			read_lyrics(q, &c->res);
		}
	} else if (!strcmp(q->path, "/api/drop-info")) {
		drop_info(&c->res, c->session->csrf);
	} else if (!strcmp(q->path, "/api/drop-rescan")) {
		drop_rescan(&c->res);
	} else {
		player_request(q, &c->res, revision, library_revision);
	}
	if (q->post && c->res.status == 204 && strcmp(q->path, "/api/pair"))
		revision++;
	start_reply(c);
}

static bool header_name(const char *s)
{
	for (; *s; s++)
		if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') ||
		      (*s >= '0' && *s <= '9') || *s == '-'))
			return false;
	return true;
}

/* Parse one origin-form HTTP/1.1 request. Connections are never reused. */
static int parse_head(struct request *q, char *buf)
{
	char *end = strstr(buf, "\r\n"), *path, *version;
	bool content_length = false;

	if (!end || end - buf > LINE_MAX_BYTES)
		return 400;
	*end = 0;
	if (!(path = strchr(buf, ' ')))
		return 400;
	*path++ = 0;
	if (!(version = strchr(path, ' ')))
		return 400;
	*version++ = 0;
	if (strcmp(version, "HTTP/1.1") || path[0] != '/' || path[1] == '/' || strchr(path, '#'))
		return 400;
	for (const unsigned char *p = (const unsigned char *)path; *p; p++)
		if (*p <= ' ' || *p >= 0x7f)
			return 400;
	if (strcmp(buf, "GET") && strcmp(buf, "POST"))
		return 405;
	q->post = !strcmp(buf, "POST");
	q->path = path;
	q->query = strchr(path, '?');
	if (q->query)
		*q->query++ = 0;
	char *line = end + 2;
	for (unsigned field = 0; strcmp(line, "\r\n"); field++, line = end + 2) {
		char *value, **dst = NULL;
		if (field >= HEADER_FIELDS || !(end = strstr(line, "\r\n")) || end - line > 2048)
			return 400;
		*end = 0;
		value = strchr(line, ':');
		if (!value || value == line)
			return 400;
		*value++ = 0;
		if (!header_name(line))
			return 400;
		for (const unsigned char *p = (const unsigned char *)value; *p; p++)
			if ((*p < 0x20 && *p != '\t') || *p == 0x7f)
				return 400;
		value += strspn(value, " \t");
		for (char *tail = end; tail > value && (tail[-1] == ' ' || tail[-1] == '\t'); )
			*--tail = 0;
		if (!strcasecmp(line, "Host"))
			dst = &q->host;
		else if (!strcasecmp(line, "Origin"))
			dst = &q->origin;
		else if (!strcasecmp(line, "Cookie"))
			dst = &q->cookie;
		else if (!strcasecmp(line, "Content-Type"))
			dst = &q->type;
		else if (!strcasecmp(line, "X-Discweb-CSRF") && drop_route(q))
			dst = &q->csrf;
		else if (!strcasecmp(line, "Content-Length")) {
			unsigned n;
			if (content_length)
				return 400;
			if (!*value || value[strspn(value, "0123456789")])
				return 400;
			if (!parse_uint(value, UINT32_MAX, &n))
				return 413;
			q->length = n;
			content_length = true;
		} else if (!strcasecmp(line, "Transfer-Encoding") || !strcasecmp(line, "Expect")) {
			return 400;
		}
		if (dst) {
			if (*dst)
				return 400;
			*dst = value;
		}
	}
	if (!q->host || strcasecmp(q->host, host))
		return 421;
	if (q->post && (!q->origin || strcasecmp(q->origin, origin)))
		return 403;
	if ((!q->post && q->length) || (q->post && !content_length))
		return 400;
	return 0;
}

static int check_route(struct client *c)
{
	static const struct route {
		const char *path;
		bool post;
		size_t max;
	} routes[] = {
		{ "/api/pair", true, 32 }, { "/api/state", false, 0 }, { "/api/events", false, 0 },
		{ "/api/queue", false, 0 }, { "/api/library", false, 0 }, { "/api/art", false, 0 },
		{ "/api/action", true, URI_MAX }, { "/api/eq", false, 0 }, { "/api/eq", true, 128 },
		{ "/api/lyrics", false, 0 }, { "/api/lyrics", true, LRC_MAX },
		{ "/api/upload", true, DROP_TRACK_MAX }, { "/api/drop-info", false, 0 },
		{ "/api/drop-rescan", true, 0 }
	};
	struct request *q = &c->req;
	const struct route *route = NULL;
	bool known = false;

	if (find_asset(q->path))
		return q->post ? 405 : 0;
	for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++)
		if (!strcmp(q->path, routes[i].path)) {
			known = true;
			if (q->post == routes[i].post) {
				route = &routes[i];
				break;
			}
		}
	if (!route)
		return known ? 405 : 404;
	if (strcmp(q->path, "/api/pair") && !(c->session = authenticate(q->cookie)))
		return 401;
	if (q->post && drop_route(q) &&
	    (!q->csrf || strlen(q->csrf) != TOKEN_LEN || !secret_equal(q->csrf, c->session->csrf, TOKEN_LEN)))
		return 403;
	if (q->length > route->max)
		return 413;
	if (q->post && q->length) {
		const char *type = !strcmp(q->path, "/api/lyrics") || !strcmp(q->path, "/api/upload") ?
			"application/octet-stream" : "text/plain";
		if (!q->type || strcasecmp(q->type, type))
			return 415;
	}
	return 0;
}

static void release_upload(struct client *c)
{
	drop_abort(c->upload);
	c->upload = NULL;
}

static void feed_upload(struct client *c, const void *data, size_t len)
{
	uint64_t now = now_ms();

	if (now >= c->session->expires || now >= c->deadline) {
		release_upload(c);
		int status = now >= c->session->expires ? 401 : 504;
		send_error(c, status, status == 401 ? "Pair to continue" : "Upload timed out");
		return;
	}
	if (drop_write(c->upload, &c->res, data, len)) {
		c->received += len;
		if (c->received < c->req.length) {
			c->deadline = now_ms() + DROP_IDLE_MS;
			if (c->deadline > c->upload_limit)
				c->deadline = c->upload_limit;
			return;
		}
		unsigned char extra;
		ssize_t n;
		do {
			n = recv(c->req.fd, &extra, 1, MSG_PEEK);
		} while (n < 0 && errno == EINTR && !stopping);
		if (n > 0)
			drop_error(&c->res, 400, "Unexpected request bytes");
		else if (!stopping && n < 0 && errno == EAGAIN) {
			now = now_ms();
			if (now >= c->session->expires)
				drop_error(&c->res, 401, "Pair to continue");
			else if (now >= c->upload_limit)
				drop_error(&c->res, 504, "Upload timed out");
			else
				drop_finish(c->upload, &c->res);
		} else {
			close_client(c);
			return;
		}
	}
	release_upload(c);
	start_reply(c);
}

static void read_upload(struct client *c)
{
	unsigned char chunk[DROP_CHUNK];
	size_t left = c->req.length - c->received;
	ssize_t got = recv(c->req.fd, chunk, left < sizeof(chunk) ? left : sizeof(chunk), 0);

	if (got > 0)
		feed_upload(c, chunk, (size_t)got);
	else if (!got || (errno != EAGAIN && errno != EINTR))
		close_client(c);
}

static void drain_request(struct client *c)
{
	unsigned char discard[4096];
	size_t left = DRAIN_MAX - c->received;
	ssize_t got = recv(c->req.fd, discard, left < sizeof(discard) ? left : sizeof(discard), 0);

	if (got > 0) {
		c->received += (size_t)got;
		if (c->received == DRAIN_MAX)
			close_client(c);
	} else if (!got || (errno != EAGAIN && errno != EINTR)) {
		close_client(c);
	}
}

static void read_head(struct client *c)
{
	size_t left = HEAD_MAX - c->received;
	ssize_t n = recv(c->req.fd, c->head + c->received, left, 0);

	if (n < 0 && (errno == EAGAIN || errno == EINTR))
		return;
	if (n <= 0) {
		close_client(c);
		return;
	}
	c->received += (size_t)n;
	char *end = memmem(c->head, c->received, "\r\n\r\n", 4);
	if (!end) {
		if (c->received == HEAD_MAX)
			send_error(c, 413, "Headers too large");
		return;
	}
	if (memchr(c->head, 0, (size_t)(end - c->head))) {
		send_error(c, 400, "Invalid headers");
		return;
	}
	char *tail = end + 4;
	/* Terminate after the final CRLF while preserving any body already read. */
	char first = *tail;
	*tail = 0;
	int error = parse_head(&c->req, c->head);
	*tail = first;
	if (!error)
		error = check_route(c);
	if (error) {
		send_error(c, error, reason(error));
		return;
	}
	size_t buffered = (size_t)(c->head + c->received - tail);
	if (buffered > c->req.length) {
		send_error(c, 400, "Unexpected request bytes");
		return;
	}
	if (!strcmp(c->req.path, "/api/upload")) {
		uint64_t now = now_ms();
		c->upload = drop_begin(&c->req, &c->res, &c->session->batch);
		if (!c->upload) {
			start_reply(c);
			return;
		}
		c->received = 0;
		c->phase = UPLOAD;
		c->upload_limit = now + DROP_TOTAL_MS;
		if (c->upload_limit > c->session->expires)
			c->upload_limit = c->session->expires;
		c->deadline = now + DROP_IDLE_MS;
		if (c->deadline > c->upload_limit)
			c->deadline = c->upload_limit;
		feed_upload(c, tail, buffered);
		return;
	}
	if (!c->req.length) {
		handle_request(c);
		return;
	}
	c->req.body = malloc(c->req.length + 1);
	if (!c->req.body) {
		send_error(c, 503, "Memory unavailable");
		return;
	}
	memcpy(c->req.body, tail, buffered);
	c->req.body[c->req.length] = 0;
	c->received = buffered;
	c->phase = BODY;
	c->deadline = now_ms() + BODY_MS;
	if (buffered == c->req.length)
		handle_request(c);
}

static void read_body(struct client *c)
{
	ssize_t n = recv(c->req.fd, c->req.body + c->received, c->req.length - c->received, 0);

	if (n < 0 && (errno == EAGAIN || errno == EINTR))
		return;
	if (n <= 0) {
		close_client(c);
		return;
	}
	c->received += (size_t)n;
	if (c->received == c->req.length) {
		if (c->session && c->session->expires <= now_ms())
			send_error(c, 401, "Pair to continue");
		else
			handle_request(c);
	}
}

static void accept_clients(int listener)
{
	for (int i = 0; i < CLIENTS; i++) {
		struct client *c = &clients[i];
		if (c->req.fd >= 0)
			continue;
		int fd = accept4(listener, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
		if (fd < 0)
			return;
		memset(c, 0, sizeof(*c));
		c->req.fd = fd;
		c->deadline = now_ms() + HEADER_MS;
	}
}

static void sys_event(struct lconn *c, char *line, void *arg)
{
	(void)c;
	(void)arg;
	if (!strncmp(line, "!vol ", 5) || !strncmp(line, "!output ", 8) ||
	    !strncmp(line, "!state ", 7) || !strcmp(line, "!eq") ||
	    (!strncmp(line, "!set ", 5) &&
	     (!strncmp(line + 5, "key=eq.", 7) || !strncmp(line + 5, "key=audio.vol_max ", 18))))
		revision++;
}

static void drop_idle(struct mpd_connection **idle, uint64_t *retry)
{
	mpd_connection_free(*idle);
	*idle = NULL;
	*retry = now_ms() + RECONNECT_MS;
	revision++;
}

static void server_loop(int listener)
{
	struct mpd_connection *idle = NULL;
	struct lconn sys = { .fd = -1 };
	uint64_t mpd_retry = 0, sys_retry = 0;

	for (int i = 0; i < CLIENTS; i++)
		clients[i].req.fd = -1;
	while (!stopping) {
		uint64_t now = now_ms();
		if (!idle && now >= mpd_retry) {
			idle = player_connect();
			if (idle && !mpd_send_idle_mask(idle, MPD_IDLE_PLAYER | MPD_IDLE_OPTIONS | MPD_IDLE_MIXER |
							    MPD_IDLE_QUEUE | MPD_IDLE_DATABASE | MPD_IDLE_OUTPUT))
				drop_idle(&idle, &mpd_retry);
			else if (idle) {
				revision++;
				library_revision++;
			} else {
				mpd_retry = now_ms() + RECONNECT_MS;
			}
		}
		if (sys.fd < 0 && now >= sys_retry) {
			int fd = unix_connect(DISCSYS_SOCK, 500);
			if (fd >= 0 && fcntl(fd, F_SETFL, O_NONBLOCK) == 0) {
				lc_init(&sys, fd, 128);
				if (!lc_puts(&sys, "hello\n"))
					lc_close(&sys);
			} else if (fd >= 0) {
				close(fd);
			}
			sys_retry = now_ms() + RECONNECT_MS;
		}

		struct pollfd fds[3 + CLIENTS] = {
			{ listener, 0, 0 },
			{ idle ? mpd_connection_get_fd(idle) : -1, POLLIN, 0 },
			{ sys.fd, POLLIN | (lc_pending(&sys) ? POLLOUT : 0), 0 }
		};
		uint64_t next = UINT64_MAX;
		if (!idle)
			next = mpd_retry;
		if (sys.fd < 0 && sys_retry < next)
			next = sys_retry;
		now = now_ms();
		for (int i = 0; i < CLIENTS; i++) {
			struct client *c = &clients[i];
			if (c->req.fd >= 0 && c->phase == WAIT && (c->deadline <= now || c->since != revision))
				event_reply(c);
			else if (c->req.fd >= 0 && c->phase == UPLOAD && c->deadline <= now) {
				release_upload(c);
				int status = now >= c->session->expires ? 401 : 504;
				send_error(c, status, status == 401 ? "Pair to continue" : "Upload timed out");
			} else if (c->req.fd >= 0 && c->deadline <= now)
				close_client(c);
			if (c->req.fd < 0)
				fds[0].events = POLLIN;
			else if (c->deadline < next)
				next = c->deadline;
			fds[i + 3] = (struct pollfd){ c->req.fd, c->phase == WRITE ? POLLOUT : POLLIN, 0 };
		}
		int timeout = next == UINT64_MAX ? -1 : next <= now ? 0 : (int)(next - now);
		if (poll(fds, 3 + CLIENTS, timeout) < 0) {
			if (errno == EINTR)
				continue;
			break;
		}

		if (idle && fds[1].revents) {
			enum mpd_idle changed = fds[1].revents & POLLIN ? mpd_recv_idle(idle, false) : 0;
			if (!changed || !mpd_send_idle_mask(idle, MPD_IDLE_PLAYER | MPD_IDLE_OPTIONS | MPD_IDLE_MIXER |
									 MPD_IDLE_QUEUE | MPD_IDLE_DATABASE | MPD_IDLE_OUTPUT)) {
				drop_idle(&idle, &mpd_retry);
			} else {
				revision++;
				if (changed & MPD_IDLE_DATABASE)
					library_revision++;
			}
		}
		if (sys.fd >= 0 && fds[2].revents) {
			if (fds[2].revents & (POLLIN | POLLHUP))
				lc_read(&sys, sys_event, NULL);
			if (fds[2].revents & POLLOUT)
				lc_flush(&sys);
			if (sys.dead || sys.eof || fds[2].revents & (POLLERR | POLLNVAL)) {
				lc_close(&sys);
				sys_retry = now_ms() + RECONNECT_MS;
				revision++;
			}
		}
		for (int i = 0; i < CLIENTS; i++) {
			struct client *c = &clients[i];
			short events = fds[i + 3].revents;
			if (c->req.fd < 0 || !events)
				continue;
			if (events & (POLLERR | POLLNVAL))
				close_client(c);
			else if (c->phase == WRITE && (events & POLLOUT))
				write_reply(c);
			else if (c->phase == HEAD && (events & POLLIN))
				read_head(c);
			else if (c->phase == BODY && (events & POLLIN))
				read_body(c);
			else if (c->phase == UPLOAD && (events & POLLIN))
				read_upload(c);
			else if (c->phase == DRAIN && (events & POLLIN))
				drain_request(c);
			else
				close_client(c);
		}
		if (fds[0].revents & POLLIN)
			accept_clients(listener);
	}
	if (idle)
		mpd_connection_free(idle);
	lc_close(&sys);
	for (int i = 0; i < CLIENTS; i++)
		if (clients[i].req.fd >= 0)
			close_client(&clients[i]);
}

static void terminate(int sig)
{
	(void)sig;
	stopping = 1;
}

static bool make_pin(void)
{
	uint32_t n;

	do {
		if (!random_bytes(&n, sizeof(n)))
			return false;
	} while (n >= UINT32_MAX - UINT32_MAX % 1000000);
	snprintf(pin, sizeof(pin), "%06u", n % 1000000);
	return true;
}

static bool set_address(bool local, unsigned port)
{
	char name[64] = "localhost";

	if (!local) {
		memset(name, 0, sizeof(name));
		if (gethostname(name, sizeof(name) - 1) || !name[0])
			return false;
		for (const unsigned char *p = (const unsigned char *)name; *p; p++)
			if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
			      (*p >= '0' && *p <= '9') || *p == '-'))
				return false;
	}
	snprintf(host, sizeof(host), "%s%s:%u", name, local ? "" : ".local", port);
	snprintf(origin, sizeof(origin), "http://%s", host);
	return true;
}

static int listen_http(bool local, unsigned port)
{
	struct sockaddr_in addr = {
		.sin_family = AF_INET,
		.sin_port = htons((uint16_t)port),
		.sin_addr.s_addr = htonl(local ? INADDR_LOOPBACK : INADDR_ANY)
	};
	int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0), yes = 1;

	if (fd < 0)
		return -1;
	if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) ||
	    (!local && setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, "wlan0", sizeof("wlan0"))) ||
	    bind(fd, (struct sockaddr *)&addr, sizeof(addr)) || listen(fd, CLIENTS)) {
		close(fd);
		return -1;
	}
	return fd;
}

int main(int argc, char **argv)
{
	unsigned port = DEFAULT_PORT;
	bool local = argc > 1 && !strcmp(argv[1], "--local");
	struct sigaction sa = { .sa_handler = terminate };
	char info[128];

	if ((!local && argc != 1) ||
	    (local && (argc > 3 || (argc == 3 && (!parse_uint(argv[2], 65535, &port) || !port))))) {
		fputs("Usage: discweb [--local [PORT]]\n", stderr);
		return 2;
	}
	umask(077);
	int lock = open(disc_run_path("discweb.lock"), O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB))
		return 1;
	/* Recheck after taking the lock in case enable and lease events overlapped. */
	if (!local && (settings_load(SETTINGS_PATH) < 0 || !set_get_bool("net.web_remote") ||
		       access(disc_run_path("dhcp.wlan0.ssid"), F_OK) || strcmp(disc_boot_mode(), "player")))
		return 0;
	unlink(disc_run_path("discweb.info"));
	if (!set_address(local, port) || !make_pin())
		return 1;
	int listener = listen_http(local, port);
	if (listener < 0) {
		perror("discweb listen");
		return 1;
	}
	sigemptyset(&sa.sa_mask);
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	snprintf(info, sizeof(info), "url=%s\npin=%s\n", origin, pin);
	if (!disc_write_atomic(disc_run_path("discweb.info"), info))
		return 1;
	server_loop(listener);
	close(listener);
	unlink(disc_run_path("discweb.info"));
	close(lock);
	return 0;
}
