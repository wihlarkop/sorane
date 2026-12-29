/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Serves exactly one open file at an unguessable path, for the length of a Cast session.
 * No path from the network ever reaches the filesystem. */
#pragma once
#include <poll.h>
#include <stddef.h>
#include <stdint.h>

#define BH_CLIENTS 4
#define BH_REQ 2048
#define BH_CHUNK 16384

struct bh_client {
	int fd, head;
	int64_t left, pos, used_at;
	size_t in, out_len, out_at;
	char req[BH_REQ], out[BH_CHUNK];
};

struct beam_http {
	int lfd, file, port, idle_ms;
	int64_t size;
	char ip[16], path[48];
	const char *mime;
	struct bh_client c[BH_CLIENTS];
};

int bh_start(struct beam_http *h, const char *ip);
int bh_serve(struct beam_http *h, int fd, const char *mime, char *url, size_t len);
int bh_pollfds(struct beam_http *h, struct pollfd *p);
void bh_step(struct beam_http *h);
void bh_stop(struct beam_http *h);
