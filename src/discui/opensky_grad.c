/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "app.h"
#include "theme_opensky.h"

#include <stdlib.h>
#include <string.h>

#define GRAD_CACHE 6

struct grad_entry {
	uint32_t top, bot, age;
	lv_image_dsc_t dsc;
	uint16_t *px;
};

static struct grad_entry cache[GRAD_CACHE];
static uint32_t grad_age;

static const uint8_t bayer8[8][8] = {
	{  0, 32,  8, 40,  2, 34, 10, 42 },
	{ 48, 16, 56, 24, 50, 18, 58, 26 },
	{ 12, 44,  4, 36, 14, 46,  6, 38 },
	{ 60, 28, 52, 20, 62, 30, 54, 22 },
	{  3, 35, 11, 43,  1, 33,  9, 41 },
	{ 51, 19, 59, 27, 49, 17, 57, 25 },
	{ 15, 47,  7, 39, 13, 45,  5, 37 },
	{ 63, 31, 55, 23, 61, 29, 53, 21 },
};

static uint32_t dither_chan(uint32_t c0, uint32_t c1, int y, int max_q, uint8_t b)
{
	uint32_t fp = c0 * (uint32_t)(SCR_H - 1 - y) + c1 * (uint32_t)y;
	uint32_t denom = (uint32_t)(SCR_H - 1) * 255u * 64u;
	uint32_t q = (fp * (uint32_t)max_q * 64u + ((uint32_t)b * 2u + 1u) * (uint32_t)(SCR_H - 1) * 255u / 2u) / denom;

	return q > (uint32_t)max_q ? (uint32_t)max_q : q;
}

static void fill_grad(uint16_t *dst, uint32_t top, uint32_t bot)
{
	uint32_t r0 = (top >> 16) & 0xff, g0 = (top >> 8) & 0xff, b0 = top & 0xff;
	uint32_t r1 = (bot >> 16) & 0xff, g1 = (bot >> 8) & 0xff, b1 = bot & 0xff;

	for (int y = 0; y < SCR_H; y++) {
		uint16_t row8[8];
		uint16_t *out = dst + (size_t)y * SCR_W;
		const uint8_t *brow = bayer8[y & 7];

		for (int x = 0; x < 8; x++) {
			uint32_t r = dither_chan(r0, r1, y, 31, brow[x]);
			uint32_t g = dither_chan(g0, g1, y, 63, brow[x]);
			uint32_t b = dither_chan(b0, b1, y, 31, brow[x]);
			row8[x] = (uint16_t)((r << 11) | (g << 5) | b);
		}
		for (int x = 0; x < SCR_W; x++)
			out[x] = row8[x & 7];
	}
}

const lv_image_dsc_t *opensky_grad_image(uint32_t top_rgb24, uint32_t bottom_rgb24)
{
	int slot = 0;

	top_rgb24 &= 0xffffffu;
	bottom_rgb24 &= 0xffffffu;
	for (int i = 0; i < GRAD_CACHE; i++) {
		if (cache[i].px && cache[i].top == top_rgb24 && cache[i].bot == bottom_rgb24) {
			cache[i].age = ++grad_age;
			return &cache[i].dsc;
		}
	}
	for (int i = 0; i < GRAD_CACHE; i++) {
		if (!cache[i].px) {
			slot = i;
			break;
		}
		if (cache[i].age < cache[slot].age)
			slot = i;
	}
	if (!cache[slot].px) {
		cache[slot].px = malloc((size_t)SCR_W * SCR_H * sizeof(uint16_t));
		if (!cache[slot].px)
			return NULL;
		memset(&cache[slot].dsc, 0, sizeof(cache[slot].dsc));
		cache[slot].dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
		cache[slot].dsc.header.cf = LV_COLOR_FORMAT_RGB565;
		cache[slot].dsc.header.w = SCR_W;
		cache[slot].dsc.header.h = SCR_H;
		cache[slot].dsc.header.stride = SCR_W * sizeof(uint16_t);
		cache[slot].dsc.data_size = (uint32_t)(SCR_W * SCR_H * sizeof(uint16_t));
		cache[slot].dsc.data = (const uint8_t *)cache[slot].px;
	}
	cache[slot].top = top_rgb24;
	cache[slot].bot = bottom_rgb24;
	cache[slot].age = ++grad_age;
	fill_grad(cache[slot].px, top_rgb24, bottom_rgb24);
	return &cache[slot].dsc;
}
