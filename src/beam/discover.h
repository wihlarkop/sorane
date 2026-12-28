/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Cast speakers from `avahi-browse -rpt _googlecast._tcp` lines (ported from diskOS ui/cast_discovery). */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define CD_MAX 16

struct receiver {
	char id[64], name[64], model[64], addr[16];
	uint16_t port;
};

struct discovery {
	struct receiver r[CD_MAX];
	size_t n, used;
	int bad, loopback;
	char line[2048];
};

void disc_feed(struct discovery *d, const char *b, size_t n);
