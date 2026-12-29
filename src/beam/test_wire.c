/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "wire.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct cw_msg m;
static struct cw_rx rx;

static void feed(const unsigned char *p, size_t n)
{
	memcpy(rx.buf + rx.used, p, n);
	rx.used += n;
}

int main(void)
{
	unsigned char f[512], two[1024];
	size_t n = cw_encode(f, sizeof(f), "sender-0", "receiver-0", "urn:x", "{\"type\":\"PING\"}");

	assert(n > 4 && ((size_t)f[2] << 8 | f[3]) == n - 4);
	assert(cw_decode(f + 4, n - 4, &m));
	assert(!strcmp(m.src, "sender-0") && !strcmp(m.dst, "receiver-0") && !strcmp(m.ns, "urn:x"));
	assert(!strcmp(m.payload, "{\"type\":\"PING\"}"));

	/* every truncation fails and never reads past the end (exact-size heap copy for ASan) */
	for (size_t k = 0; k < n - 4; k++) {
		unsigned char *p = malloc(k ? k : 1);
		memcpy(p, f + 4, k);
		assert(!cw_decode(p, k, &m));
		free(p);
	}
	/* a length that claims more than is there, an unterminated varint, a binary payload */
	assert(!cw_decode((const unsigned char *)"\x12\xff\xff\xff\xff\x0f", 6, &m));
	assert(!cw_decode((const unsigned char *)"\x08\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff", 12, &m));
	memcpy(two, f + 4, n - 4);
	memcpy(two + n - 4, "\x3a\x01x", 3);
	assert(!cw_decode(two, n - 4 + 3, &m));
	/* an embedded NUL in a string */
	assert(!cw_decode((const unsigned char *)"\x08\x00\x12\x03a\x00b", 7, &m));

	/* partial, then two frames at once */
	feed(f, 3);
	assert(cw_next(&rx, &m) == 0);
	feed(f + 3, n - 3);
	feed(f, n);
	assert(cw_next(&rx, &m) == 1 && cw_next(&rx, &m) == 1 && cw_next(&rx, &m) == 0 && !rx.used);

	/* hostile sizes are refused from the prefix alone */
	feed((const unsigned char *)"\xff\xff\xff\xff", 4);
	assert(cw_next(&rx, &m) == -1);
	rx.used = 0;
	feed((const unsigned char *)"\x00\x00\x80\x01", 4);
	assert(cw_next(&rx, &m) == -1);
	rx.used = 0;
	feed((const unsigned char *)"\x00\x00\x00\x00", 4);
	assert(cw_next(&rx, &m) == -1);
	assert(!cw_encode(f, 8, "a", "b", "c", "d"));
	puts("test_wire: ok");
	return 0;
}
