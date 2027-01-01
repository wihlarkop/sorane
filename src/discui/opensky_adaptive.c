/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "opensky_adaptive.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

enum opensky_preset opensky_adaptive_read(const char *path)
{
	static const char *const names[] = {
		"default", "tokyo-dusk", "alpine-dawn", "nordic-snow",
	};
	char text[64], *start = text;
	FILE *f = fopen(path, "rb");
	size_t n;

	if (!f)
		return SKY_DEFAULT;
	n = fread(text, 1, sizeof(text), f);
	bool valid = !ferror(f) && n < sizeof(text) && !memchr(text, 0, n);
	fclose(f);
	if (!valid)
		return SKY_DEFAULT;
	while (n && isspace((unsigned char)text[n - 1]))
		n--;
	text[n] = 0;
	while (isspace((unsigned char)*start))
		start++;
	for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		if (!strcmp(start, names[i]))
			return (enum opensky_preset)i;
	return SKY_DEFAULT;
}

bool opensky_adaptive_sample(const uint8_t *bgra, size_t bytes, unsigned w,
                             unsigned h, unsigned stride, uint32_t *rgb)
{
	/* Split samples by dominant channel and its second strongest channel. */
	struct { unsigned n, r, g, b; } bins[6] = {0};
	unsigned nx = w < 12 ? w : 12, ny = h < 12 ? h : 12, best = 0;

	if (!bgra || !rgb || !nx || !ny || w > stride / 4 || h > bytes / stride)
		return false;
	for (unsigned y = 0; y < ny; y++) {
		const uint8_t *row = bgra + ((uint64_t)(2 * y + 1) * h / (2 * ny)) * stride;
		for (unsigned x = 0; x < nx; x++) {
			const uint8_t *p = row + ((uint64_t)(2 * x + 1) * w / (2 * nx)) * 4;
			unsigned hi = p[0], lo = p[0], max_ch = 0, min_ch = 0;
			unsigned luma = (19 * p[0] + 183 * p[1] + 54 * p[2]) / 256;
			for (unsigned ch = 1; ch < 3; ch++) {
				if (p[ch] > hi) { hi = p[ch]; max_ch = ch; }
				if (p[ch] <= lo) { lo = p[ch]; min_ch = ch; }
			}
			if (p[3] < 200 || luma < 34 || luma > 227 || hi - lo < 28)
				continue;
			unsigned bin = max_ch * 2 + (min_ch > (max_ch == 0 ? 1u : 0u));
			bins[bin].n++;
			bins[bin].r += p[2];
			bins[bin].g += p[1];
			bins[bin].b += p[0];
			if (bins[bin].n > bins[best].n)
				best = bin;
		}
	}
	unsigned count = bins[best].n;
	if (!count || count * 16 < nx * ny)
		return false;
	*rgb = (bins[best].r / count << 16) | (bins[best].g / count << 8) | (bins[best].b / count);
	return true;
}

uint32_t opensky_adaptive_blend(uint32_t base, uint32_t tint)
{
	uint32_t rgb = 0;
	int base_y = (54 * ((base >> 16) & 255) + 183 * ((base >> 8) & 255) + 19 * (base & 255)) / 256;
	int tint_y = (54 * ((tint >> 16) & 255) + 183 * ((tint >> 8) & 255) + 19 * (tint & 255)) / 256;

	for (unsigned shift = 0; shift <= 16; shift += 8) {
		int channel = (tint >> shift) & 255;
		channel += base_y - tint_y;
		if (channel < 0) channel = 0;
		if (channel > 255) channel = 255;
		rgb |= ((((base >> shift) & 255) * 4 + channel + 2) / 5) << shift;
	}
	return rgb;
}

#ifndef OPENSKY_V12_HOST_TEST
#include "ui.h"
#include <disc/paths.h>

static lv_color_t adapt(lv_color_t base, lv_color_t text, uint32_t preset, bool cover, uint32_t tint)
{
	uint32_t orig = lv_color_to_u32(base) & 0xffffffu, result = orig;
	uint32_t fg = lv_color_to_u32(text) & 0xffffffu;

	if (preset)
		result = opensky_adaptive_blend(result, preset);
	if (cover)
		result = opensky_adaptive_blend(result, tint);
	double initial = sor_color_contrast(fg, orig);
	double required = initial < 4.5 ? initial : 4.5;
	return sor_color_contrast(fg, result) >= required ? lv_color_hex(result) : base;
}

void opensky_adaptive_apply(lv_color_t *top, lv_color_t *mid, lv_color_t *bot)
{
	static const uint32_t presets[][3] = {
		[SKY_TOKYO_DUSK] = { 0x715398, 0xa56996, 0xf3a585 },
		[SKY_ALPINE_DAWN] = { 0x639eaa, 0x8fb4a4, 0xf1c999 },
		[SKY_NORDIC_SNOW] = { 0x789cc7, 0xa2c6df, 0xdbebf2 },
	};
	static bool loaded;
	static enum opensky_preset preset;
	const lv_image_dsc_t *cover;
	uint32_t tint = 0;
	bool sampled;
	lv_color_t text;

	if (!ui_theme_is_opensky())
		return;
	if (!loaded) {
		preset = opensky_adaptive_read(disc_data_path("sky.preset"));
		loaded = true;
	}
	cover = cover_current();
	sampled = cover && cover->header.cf == LV_COLOR_FORMAT_ARGB8888 &&
		opensky_adaptive_sample(cover->data, cover->data_size, cover->header.w,
		                        cover->header.h, cover->header.stride, &tint);
	text = ui_color_sky_text();
	if (top) *top = adapt(*top, text, presets[preset][0], sampled, tint);
	if (mid) *mid = adapt(*mid, text, presets[preset][1], sampled, tint);
	if (bot) *bot = adapt(*bot, text, presets[preset][2], sampled, tint);
}
#endif
