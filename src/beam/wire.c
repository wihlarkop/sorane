/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "wire.h"
#include <stdint.h>
#include <string.h>

static size_t varint(unsigned char *p, uint32_t v)
{
	size_t n = 0;

	for (; v >= 128; v >>= 7)
		p[n++] = (unsigned char)(v | 128);
	p[n++] = (unsigned char)v;
	return n;
}

static int put_str(unsigned char *out, size_t cap, size_t *at, int field, const char *s)
{
	size_t len = strlen(s);

	if (len >= CW_MAX_FRAME || cap - *at < len + 6)
		return 0;
	out[(*at)++] = (unsigned char)(field << 3 | 2);
	*at += varint(out + *at, (uint32_t)len);
	memcpy(out + *at, s, len);
	*at += len;
	return 1;
}

size_t cw_encode(unsigned char *out, size_t cap, const char *src, const char *dst, const char *ns, const char *payload)
{
	size_t at = 4;

	if (cap < 16)
		return 0;
	out[at++] = 0x08; /* protocol_version CASTV2_1_0 */
	out[at++] = 0;
	if (!put_str(out, cap, &at, 2, src) || !put_str(out, cap, &at, 3, dst) || !put_str(out, cap, &at, 4, ns) || cap - at < 2)
		return 0;
	out[at++] = 0x28; /* payload_type STRING */
	out[at++] = 0;
	if (!put_str(out, cap, &at, 6, payload) || at - 4 > CW_MAX_FRAME)
		return 0;
	out[0] = out[1] = 0;
	out[2] = (unsigned char)((at - 4) >> 8);
	out[3] = (unsigned char)(at - 4);
	return at;
}

static int get_varint(const unsigned char **p, const unsigned char *e, uint32_t *v)
{
	*v = 0;
	for (int shift = 0; shift < 35; shift += 7) {
		if (*p == e)
			return 0;
		unsigned char c = *(*p)++;
		*v |= (uint32_t)(c & 127) << shift;
		if (!(c & 128))
			return 1;
	}
	return 0;
}

int cw_decode(const unsigned char *body, size_t len, struct cw_msg *m)
{
	const unsigned char *p = body, *e = body + len;
	unsigned seen = 0;

	m->src[0] = m->dst[0] = m->ns[0] = m->payload[0] = 0;
	while (p < e) {
		uint32_t key, v;
		if (!get_varint(&p, e, &key) || !get_varint(&p, e, &v))
			return 0;
		int field = (int)(key >> 3), type = (int)(key & 7);
		if (field == 7 || field == 8 || field == 9 || (type != 0 && type != 2))
			return 0; /* binary or chunked payloads are not used by the namespaces we speak */
		if (type == 0) {
			if ((field == 1 || field == 5) && v)
				return 0;
			if (field >= 2 && field <= 6 && field != 5)
				return 0;
		} else {
			char *dst = field == 2 ? m->src : field == 3 ? m->dst : field == 4 ? m->ns : field == 6 ? m->payload : NULL;
			size_t cap = field == 6 ? sizeof(m->payload) : CW_ID;
			if (v > (size_t)(e - p) || field == 1 || field == 5)
				return 0;
			if (dst) {
				if (v >= cap || memchr(p, 0, v))
					return 0;
				memcpy(dst, p, v);
				dst[v] = 0;
			}
			p += v;
		}
		if (field >= 1 && field <= 6)
			seen |= 1u << field;
	}
	return seen == 0x7e && m->src[0] && m->dst[0] && m->ns[0];
}

int cw_next(struct cw_rx *rx, struct cw_msg *m)
{
	if (rx->used < 4)
		return 0;
	uint32_t n = (uint32_t)rx->buf[0] << 24 | (uint32_t)rx->buf[1] << 16 | (uint32_t)rx->buf[2] << 8 | rx->buf[3];
	if (!n || n > CW_MAX_FRAME)
		return -1;
	if (rx->used < 4 + n)
		return 0;
	if (!cw_decode(rx->buf + 4, n, m))
		return -1;
	rx->used -= 4 + n;
	memmove(rx->buf, rx->buf + 4 + n, rx->used);
	return 1;
}
