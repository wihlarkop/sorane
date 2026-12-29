/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Ported from diskOS (ui/cast_discovery). */
#include "discover.h"
#include "avahi_text.h"
#include <arpa/inet.h>

static void line_done(struct discovery *d)
{
	char *f[10], *p = d->line;
	struct receiver r = { 0 };
	char svc[64], id[64], fn[300], md[300];
	struct in_addr a;

	for (int i = 0; i < 9; i++) { /* the TXT list is the remainder: it may hold ';' */
		f[i] = p;
		if (!(p = strchr(p, ';')))
			return;
		*p++ = 0;
	}
	f[9] = p;
	const char *s = f[3];
	if (strcmp(f[0], "=") || strcmp(f[2], "IPv4") || strcmp(f[4], "_googlecast._tcp") || (!d->loopback && !strcmp(f[1], "lo")))
		return;
	if (unesc(&s, svc, sizeof(svc), 0) < 1 || *s)
		return;
	int port = port_of(f[8]);
	if (!port || inet_pton(AF_INET, f[7], &a) != 1 || strlen(f[7]) > 15)
		return;
	uint32_t h = ntohl(a.s_addr);
	if (h >> 24 == 0 || (h >> 24 == 127 && !d->loopback) || h >> 24 >= 224 || (h & UINT32_C(0xffff0000)) == UINT32_C(0xa9fe0000))
		return;
	if (txt_get(f[9], "id", id, sizeof(id)) < 0 || txt_get(f[9], "fn", fn, sizeof(fn)) < 0 || txt_get(f[9], "md", md, sizeof(md)) < 0)
		return;
	if (put(r.id, sizeof(r.id), *id ? id : svc, 0) || put(r.name, sizeof(r.name), *fn ? fn : svc, 1) ||
	    put(r.model, sizeof(r.model), md, 1))
		return;
	for (char *c = r.name; *c; c++)
		if ((unsigned char)*c < 32 || *c == 127)
			*c = ' ';
	strcpy(r.addr, f[7]);
	r.port = (uint16_t)port;
	for (size_t i = 0; i < d->n; i++)
		if (!strcmp(d->r[i].id, r.id)) {
			d->r[i] = r;
			return;
		}
	if (d->n < CD_MAX)
		d->r[d->n++] = r;
}

void disc_feed(struct discovery *d, const char *b, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		if (b[i] == '\n') {
			d->line[d->used] = 0;
			if (!d->bad && strlen(d->line) == d->used)
				line_done(d);
			d->used = 0;
			d->bad = 0;
		} else if (d->used + 1 >= sizeof(d->line)) {
			d->bad = 1;
		} else {
			d->line[d->used++] = b[i];
		}
	}
}
