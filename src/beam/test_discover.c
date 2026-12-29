/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "discover.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define LINE(addr, port, txt) "=;wlan0;IPv4;Living\\032room;_googlecast._tcp;local;x.local;" addr ";" port ";" txt "\n"

static void feed(struct discovery *d, const char *s)
{
	disc_feed(d, s, strlen(s));
}

int main(void)
{
	static struct discovery d;
	static char longline[5000];

	feed(&d, LINE("192.168.1.9", "8009", "\"id=abc\" \"fn=Kitchen speaker\" \"md=Google Home Mini\""));
	assert(d.n == 1 && !strcmp(d.r[0].name, "Kitchen speaker") && !strcmp(d.r[0].model, "Google Home Mini"));
	assert(!strcmp(d.r[0].addr, "192.168.1.9") && d.r[0].port == 8009);
	/* same id again updates, never duplicates */
	feed(&d, LINE("192.168.1.10", "8009", "\"id=abc\" \"fn=Kitchen\""));
	assert(d.n == 1 && !strcmp(d.r[0].addr, "192.168.1.10"));
	/* no fn: the service name */
	feed(&d, LINE("192.168.1.11", "8009", "\"id=def\""));
	assert(d.n == 2 && !strcmp(d.r[1].name, "Living room"));
	/* refused: loopback, multicast, bad port, bad TXT, not resolved, other service */
	feed(&d, LINE("127.0.0.1", "8009", "\"id=l\""));
	feed(&d, LINE("224.0.0.1", "8009", "\"id=m\""));
	feed(&d, LINE("192.168.1.12", "70000", "\"id=p\""));
	feed(&d, LINE("192.168.1.12", "8009", "\"id=t"));
	feed(&d, "+;wlan0;IPv4;x;_googlecast._tcp;local\n");
	memset(longline, 'a', sizeof(longline) - 2);
	longline[sizeof(longline) - 2] = '\n';
	feed(&d, longline);
	assert(d.n == 2);
	for (int i = 0; i < 40; i++) {
		char l[256];
		snprintf(l, sizeof(l), LINE("192.168.1.20", "8009", "\"id=n%d\""), i);
		feed(&d, l);
	}
	assert(d.n == CD_MAX);
	puts("test_discover: ok");
	return 0;
}
