/* SPDX-License-Identifier: GPL-3.0-or-later */
/* CastV2 framing: a 4-byte big-endian length and a protobuf CastMessage (ported from diskOS ui/cast_wire). */
#pragma once
#include <stddef.h>

#define CW_MAX_FRAME 32768
#define CW_ID 128

struct cw_msg {
	char src[CW_ID], dst[CW_ID], ns[CW_ID];
	char payload[CW_MAX_FRAME];
};

struct cw_rx {
	unsigned char buf[4 + CW_MAX_FRAME];
	size_t used;
};

size_t cw_encode(unsigned char *out, size_t cap, const char *src, const char *dst, const char *ns, const char *payload);
int cw_decode(const unsigned char *body, size_t len, struct cw_msg *m);
int cw_next(struct cw_rx *rx, struct cw_msg *m);
