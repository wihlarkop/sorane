/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "http.h"
#include <arpa/inet.h>
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static struct beam_http h;

static int dial(void)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)h.port) };
	int fd = socket(AF_INET, SOCK_STREAM, 0);

	inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
	assert(!connect(fd, (struct sockaddr *)&a, sizeof(a)));
	return fd;
}

static size_t drain(int fd, char *out, size_t cap)
{
	size_t n = 0;

	for (int i = 0; i < 2000; i++) {
		bh_step(&h);
		ssize_t r = recv(fd, out + n, cap - 1 - n, MSG_DONTWAIT);
		if (!r)
			break;
		if (r > 0)
			n += (size_t)r;
		else
			usleep(500);
	}
	out[n] = 0;
	close(fd);
	return n;
}

static size_t ask(const char *req, char *out, size_t cap)
{
	int fd = dial();

	assert(write(fd, req, strlen(req)) == (ssize_t)strlen(req));
	return drain(fd, out, cap);
}

static const char *body(const char *r)
{
	const char *b = strstr(r, "\r\n\r\n");
	assert(b);
	return b + 4;
}

int main(void)
{
	static char data[100000], out[200000], req[5000];
	char tmp[] = "/tmp/bhXXXXXX", url[128], url2[128], *path;
	int fd = mkstemp(tmp);

	for (size_t i = 0; i < sizeof(data); i++)
		data[i] = (char)('a' + i % 23);
	assert(write(fd, data, sizeof(data)) == (ssize_t)sizeof(data));
	assert(!bh_start(&h, "127.0.0.1"));
	assert(!bh_serve(&h, open(tmp, O_RDONLY), "audio/flac", url, sizeof(url)));
	path = strchr(url + 7, '/');
	assert(path && strlen(path) == 3 + 32);

	snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\n\r\n", path);
	size_t n = ask(req, out, sizeof(out));
	assert(!strncmp(out, "HTTP/1.1 200", 12) && strstr(out, "Content-Type: audio/flac"));
	assert(n - (size_t)(body(out) - out) == sizeof(data) && !memcmp(body(out), data, sizeof(data)));

	snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nRange: bytes=10-19\r\n\r\n", path);
	ask(req, out, sizeof(out));
	assert(!strncmp(out, "HTTP/1.1 206", 12) && strstr(out, "Content-Range: bytes 10-19/100000"));
	assert(!memcmp(body(out), data + 10, 10) && !body(out)[10]);
	snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nRange: bytes=-5\r\n\r\n", path);
	ask(req, out, sizeof(out));
	assert(!memcmp(body(out), data + sizeof(data) - 5, 5) && !body(out)[5]);
	snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nRange: bytes=100000-\r\n\r\n", path);
	ask(req, out, sizeof(out));
	assert(!strncmp(out, "HTTP/1.1 416", 12));
	snprintf(req, sizeof(req), "HEAD %s HTTP/1.1\r\n\r\n", path);
	ask(req, out, sizeof(out));
	assert(!strncmp(out, "HTTP/1.1 200", 12) && !body(out)[0]);

	/* only the token path, only GET and HEAD, bounded requests */
	const char *bad[] = { "GET / HTTP/1.1\r\n\r\n", "GET /m/ HTTP/1.1\r\n\r\n", "GET /../etc/passwd HTTP/1.1\r\n\r\n",
			      "GET /m/00000000000000000000000000000000 HTTP/1.1\r\n\r\n" };
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		ask(bad[i], out, sizeof(out));
		assert(!strncmp(out, "HTTP/1.1 404", 12));
	}
	snprintf(req, sizeof(req), "GET %s/../x HTTP/1.1\r\n\r\n", path);
	ask(req, out, sizeof(out));
	assert(!strncmp(out, "HTTP/1.1 404", 12));
	snprintf(req, sizeof(req), "POST %s HTTP/1.1\r\n\r\n", path);
	ask(req, out, sizeof(out));
	assert(!strncmp(out, "HTTP/1.1 405", 12));
	memset(req, 'a', sizeof(req) - 1);
	ask(req, out, sizeof(out));
	assert(!strncmp(out, "HTTP/1.1 431", 12));

	/* at most BH_CLIENTS held open: one more is turned away */
	int held[BH_CLIENTS];
	for (int i = 0; i < BH_CLIENTS; i++) {
		held[i] = dial();
		bh_step(&h);
	}
	int extra = dial();
	drain(extra, out, sizeof(out));
	assert(!strncmp(out, "HTTP/1.1 503", 12));
	/* and idle ones are dropped */
	h.idle_ms = 10;
	usleep(30000);
	bh_step(&h);
	for (int i = 0; i < BH_CLIENTS; i++)
		assert(drain(held[i], out, sizeof(out)) == 0);

	/* the next song gets a new token; the old one is gone */
	assert(!bh_serve(&h, open(tmp, O_RDONLY), "audio/mpeg", url2, sizeof(url2)));
	assert(strcmp(url, url2));
	snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\n\r\n", path);
	ask(req, out, sizeof(out));
	assert(!strncmp(out, "HTTP/1.1 404", 12));

	bh_stop(&h);
	unlink(tmp);
	close(fd);
	puts("test_http: ok");
	return 0;
}
