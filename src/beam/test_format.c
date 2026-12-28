/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "format.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const unsigned char *src;

static int rd(void *ctx, uint64_t off, void *b, size_t n)
{
	(void)ctx;
	memcpy(b, src + off, n);
	return (int)n;
}

static cast_format_info run(const unsigned char *d, size_t n, int cue)
{
	cast_format_src s = { rd, NULL, n, cue, 0 };
	cast_format_info o;

	src = d;
	cast_format_classify(&s, &o);
	return o;
}

/* fLaC, a last STREAMINFO block for 16-bit stereo at the rate given, one frame sync */
static size_t flac(unsigned char *d, unsigned rate)
{
	memset(d, 0, 64);
	memcpy(d, "fLaC\x80\x00\x00\x22", 8);
	d[18] = (unsigned char)(rate >> 12);
	d[19] = (unsigned char)(rate >> 4);
	d[20] = (unsigned char)((rate & 15) << 4 | 1 << 1);
	d[21] = 15 << 4;
	d[42] = 0xff;
	d[43] = 0xf8;
	return 64;
}

int main(void)
{
	unsigned char d[64];
	int reason;

	size_t n = flac(d, 44100);
	cast_format_info o = run(d, n, 0);
	assert(o.verdict == CF_V_OK && !strcmp(o.mime, "audio/flac") && o.rate == 44100);
	assert(run(d, n, 1).reason == CF_R_CUE);
	flac(d, 192000);
	assert(run(d, n, 0).reason == CF_R_RATE_TOO_HIGH);
	flac(d, 96000);
	o = run(d, n, 0);
	assert(o.verdict == CF_V_OK && cast_format_profile("Google Home Mini", &o, &reason) == CF_V_EXCLUDED && reason == CF_R_RECEIVER);
	assert(run((const unsigned char *)"DSD \0\0\0\0\0\0\0\0\0\0\0\0", 16, 0).reason == CF_R_FORMAT);
	assert(run((const unsigned char *)"garbage garbage garbage garbage", 31, 0).verdict != CF_V_OK);
	assert(run((const unsigned char *)"fLaC\x00\xff\xff\xff", 8, 0).verdict != CF_V_OK);
	puts("test_format: ok");
	return 0;
}
