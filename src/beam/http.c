/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Single-threaded, non-blocking; bounded as diskOS ui/cast_http: few clients, short requests, fixed chunks. */
#include "http.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int64_t now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void drop(struct bh_client *c)
{
	if (c->fd >= 0)
		close(c->fd);
	c->fd = -1;
}

int bh_start(struct beam_http *h, const char *ip)
{
	struct sockaddr_in a = { .sin_family = AF_INET };
	socklen_t len = sizeof(a);

	memset(h, 0, sizeof(*h));
	h->file = -1;
	h->idle_ms = 20000;
	for (int i = 0; i < BH_CLIENTS; i++)
		h->c[i].fd = -1;
	snprintf(h->ip, sizeof(h->ip), "%s", ip);
	if (inet_pton(AF_INET, ip, &a.sin_addr) != 1 || (h->lfd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0)) < 0)
		return -1;
	if (bind(h->lfd, (struct sockaddr *)&a, sizeof(a)) || listen(h->lfd, 8) || getsockname(h->lfd, (struct sockaddr *)&a, &len)) {
		close(h->lfd);
		h->lfd = -1;
		return -1;
	}
	h->port = ntohs(a.sin_port);
	return 0;
}

/* Takes ownership of fd. Clients still reading the previous file are cut off. */
int bh_serve(struct beam_http *h, int fd, const char *mime, char *url, size_t len)
{
	unsigned char r[16];
	struct stat st;
	int u = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	int ok = u >= 0 && read(u, r, sizeof(r)) == sizeof(r);

	if (u >= 0)
		close(u);
	for (int i = 0; i < BH_CLIENTS; i++)
		drop(&h->c[i]);
	if (h->file >= 0)
		close(h->file);
	h->file = -1;
	h->path[0] = 0;
	if (!ok || fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode)) {
		if (fd >= 0)
			close(fd);
		return -1;
	}
	h->file = fd;
	h->size = st.st_size;
	h->mime = mime;
	strcpy(h->path, "/m/");
	for (int i = 0; i < 16; i++)
		sprintf(h->path + 3 + i * 2, "%02x", r[i]);
	snprintf(url, len, "http://%s:%d%s", h->ip, h->port, h->path);
	return 0;
}

static void reply(struct bh_client *c, const char *status)
{
	c->out_len = (size_t)snprintf(c->out, sizeof(c->out), "HTTP/1.1 %s\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", status);
	c->out_at = 0;
	c->left = 0;
}

/* "bytes=a-b", "bytes=a-" or "bytes=-n" against size: 1 range, 0 none or unusable (serve all), -1 unsatisfiable */
static int range(const char *req, int64_t size, int64_t *from, int64_t *to)
{
	const char *p = req;
	char *end;

	while ((p = strstr(p, "\r\n")) && strncasecmp(p += 2, "Range:", 6))
		;
	if (!p)
		return 0;
	for (p += 6; *p == ' '; p++)
		;
	if (strncmp(p, "bytes=", 6))
		return 0;
	p += 6;
	if (*p == '-') {
		long long n = strtoll(p + 1, &end, 10);
		if (end == p + 1 || (*end != '\r') || n <= 0)
			return 0;
		*from = n < size ? size - n : 0;
		*to = size - 1;
	} else {
		if (*p < '0' || *p > '9')
			return 0;
		long long a = strtoll(p, &end, 10), b = size - 1;
		if (*end != '-')
			return 0;
		p = end + 1;
		if (*p != '\r') {
			b = strtoll(p, &end, 10);
			if (end == p || *end != '\r' || b < a)
				return 0;
		}
		*from = a;
		*to = b < size ? b : size - 1;
	}
	return *from < size ? 1 : -1;
}

static void request(struct beam_http *h, struct bh_client *c)
{
	int head = !strncmp(c->req, "HEAD ", 5);
	const char *p = c->req + (head ? 5 : 4);
	size_t n = strlen(h->path);
	int64_t from = 0, to = h->size - 1;

	if (!head && strncmp(c->req, "GET ", 4)) {
		reply(c, "405 Method Not Allowed");
		return;
	}
	if (!n || strncmp(p, h->path, n) || p[n] != ' ') {
		reply(c, "404 Not Found");
		return;
	}
	int r = range(c->req, h->size, &from, &to);
	if (r < 0) {
		reply(c, "416 Range Not Satisfiable");
		return;
	}
	char cr[96] = "";
	if (r)
		snprintf(cr, sizeof(cr), "Content-Range: bytes %lld-%lld/%lld\r\n", (long long)from, (long long)to, (long long)h->size);
	c->out_len = (size_t)snprintf(c->out, sizeof(c->out),
				      "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %lld\r\n%sAccept-Ranges: bytes\r\n"
				      "Access-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n",
				      r ? "206 Partial Content" : "200 OK", h->mime, (long long)(to - from + 1), cr);
	c->out_at = 0;
	c->pos = from;
	c->left = head ? 0 : to - from + 1;
}

static void client_step(struct beam_http *h, struct bh_client *c, int64_t t)
{
	if (!c->out_len) {
		ssize_t r = recv(c->fd, c->req + c->in, sizeof(c->req) - 1 - c->in, MSG_DONTWAIT);
		if (!r || (r < 0 && errno != EAGAIN && errno != EINTR)) {
			drop(c);
			return;
		}
		if (r > 0) {
			c->in += (size_t)r;
			c->req[c->in] = 0;
			c->used_at = t;
			if (strstr(c->req, "\r\n\r\n"))
				request(h, c);
			else if (c->in == sizeof(c->req) - 1)
				reply(c, "431 Request Header Fields Too Large");
		}
	}
	while (c->out_len) {
		if (c->out_at == c->out_len) {
			if (!c->left) {
				shutdown(c->fd, SHUT_WR);
				drop(c);
				return;
			}
			ssize_t n = pread(h->file, c->out, c->left < (int64_t)sizeof(c->out) ? (size_t)c->left : sizeof(c->out), c->pos);
			if (n <= 0) {
				drop(c);
				return;
			}
			c->out_len = (size_t)n;
			c->out_at = 0;
			c->pos += n;
			c->left -= n;
		}
		ssize_t w = send(c->fd, c->out + c->out_at, c->out_len - c->out_at, MSG_DONTWAIT | MSG_NOSIGNAL);
		if (w < 0) {
			if (errno != EAGAIN && errno != EINTR)
				drop(c);
			break;
		}
		c->out_at += (size_t)w;
		c->used_at = t;
	}
	if (c->fd >= 0 && t - c->used_at > h->idle_ms)
		drop(c);
}

void bh_step(struct beam_http *h)
{
	int64_t t = now_ms();

	for (int i = 0; i < BH_CLIENTS; i++)
		if (h->c[i].fd >= 0)
			client_step(h, &h->c[i], t);
	int fd;
	while (h->lfd >= 0 && (fd = accept4(h->lfd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC)) >= 0) {
		struct bh_client *c = NULL;
		for (int i = 0; i < BH_CLIENTS && !c; i++)
			if (h->c[i].fd < 0)
				c = &h->c[i];
		if (!c) {
			const char *busy = "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
			char skip[512];
			(void)!recv(fd, skip, sizeof(skip), MSG_DONTWAIT);
			(void)!send(fd, busy, strlen(busy), MSG_DONTWAIT | MSG_NOSIGNAL);
			shutdown(fd, SHUT_WR);
			close(fd);
			continue;
		}
		memset(c, 0, sizeof(*c));
		c->fd = fd;
		c->used_at = t;
		client_step(h, c, t);
	}
}

int bh_pollfds(struct beam_http *h, struct pollfd *p)
{
	int n = 0;

	if (h->lfd >= 0)
		p[n++] = (struct pollfd){ h->lfd, POLLIN, 0 };
	for (int i = 0; i < BH_CLIENTS; i++)
		if (h->c[i].fd >= 0)
			p[n++] = (struct pollfd){ h->c[i].fd, (short)(h->c[i].out_len ? POLLOUT : POLLIN), 0 };
	return n;
}

void bh_stop(struct beam_http *h)
{
	for (int i = 0; i < BH_CLIENTS; i++)
		drop(&h->c[i]);
	if (h->lfd >= 0)
		close(h->lfd);
	if (h->file >= 0)
		close(h->file);
	h->lfd = h->file = -1;
	h->path[0] = 0;
}
