/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Bounded GIF87a/89a streaming decoder for SD-card screensavers. */
#include "saver_gif.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_SIDE 360
#define MAX_FILE_BYTES 2000000
#define MAX_FRAME_BYTES (256 * 1024)
#define LZW_CODES 4096

struct rect {
	unsigned x, y, w, h;
};

struct control {
	unsigned delay, disposal;
	int transparent;
};

struct saver_gif {
	FILE *file;
	size_t remaining, budget;
	unsigned w, h, global_n, colors, bg;
	uint16_t global[256], local[256];
	const uint16_t *palette;
	uint16_t *canvas, *restore;
	struct rect frame, previous;
	struct control gce, previous_gce;
	bool shown;
	uint16_t prefix[LZW_CODES];
	uint8_t suffix[LZW_CODES], stack[LZW_CODES];
};

static bool take(struct saver_gif *g, void *out, size_t n)
{
	if (n > g->remaining || n > g->budget || fread(out, 1, n, g->file) != n)
		return false;
	g->remaining -= n;
	g->budget -= n;
	return true;
}

static int byte(struct saver_gif *g)
{
	if (!g->remaining || !g->budget)
		return -1;
	int c = getc_unlocked(g->file);

	if (c != EOF) {
		g->remaining--;
		g->budget--;
	}
	return c;
}

static unsigned le16(const uint8_t *p)
{
	return p[0] | ((unsigned)p[1] << 8);
}

static bool read_palette(struct saver_gif *g, uint16_t *palette, unsigned n)
{
	uint8_t rgb[256 * 3];

	if (!take(g, rgb, n * 3))
		return false;
	for (unsigned i = 0; i < n; i++) {
		const uint8_t *p = &rgb[i * 3];

		palette[i] = ((p[0] & 248) << 8) | ((p[1] & 252) << 3) | (p[2] >> 3);
	}
	return true;
}

void saver_gif_close(struct saver_gif *g)
{
	if (!g)
		return;
	fclose(g->file);
	free(g->canvas);
	free(g->restore);
	free(g);
}

enum saver_gif_result saver_gif_open(int fd, struct saver_gif **out)
{
	struct stat st;
	struct saver_gif *g;
	uint8_t header[13];
	enum saver_gif_result error = GIF_BAD;

	*out = NULL;
	if (fd < 0)
		return GIF_MISSING;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < (off_t)sizeof(header)) {
		close(fd);
		return GIF_BAD;
	}
	if (st.st_size > MAX_FILE_BYTES) {
		close(fd);
		return GIF_TOO_LARGE;
	}
	g = calloc(1, sizeof(*g));
	if (!g) {
		close(fd);
		return GIF_NO_MEMORY;
	}
	g->file = fdopen(fd, "rb");
	if (!g->file) {
		close(fd);
		free(g);
		return GIF_BAD;
	}
	g->remaining = (size_t)st.st_size;
	g->budget = sizeof(header) + 256 * 3;
	g->gce.transparent = -1;
	if (!take(g, header, sizeof(header)) ||
	    (memcmp(header, "GIF87a", 6) && memcmp(header, "GIF89a", 6)))
		goto fail;
	g->w = le16(header + 6);
	g->h = le16(header + 8);
	if (!g->w || !g->h)
		goto fail;
	if (g->w > MAX_SIDE || g->h > MAX_SIDE) {
		error = GIF_TOO_LARGE;
		goto fail;
	}
	if (header[10] & 0x80) {
		g->global_n = 2u << (header[10] & 7);
		if (header[11] >= g->global_n || !read_palette(g, g->global, g->global_n))
			goto fail;
		g->bg = g->global[header[11]];
	}
	g->canvas = calloc(g->w * g->h, sizeof(*g->canvas));
	if (!g->canvas) {
		error = GIF_NO_MEMORY;
		goto fail;
	}
	*out = g;
	return GIF_OK;
fail:
	saver_gif_close(g);
	return error;
}

static bool skip_blocks(struct saver_gif *g, unsigned remaining)
{
	uint8_t junk[255];

	if (remaining && !take(g, junk, remaining))
		return false;
	for (;;) {
		int n = byte(g);

		if (n <= 0)
			return n == 0;
		if (!take(g, junk, (unsigned)n))
			return false;
	}
}

static bool extension(struct saver_gif *g)
{
	int label = byte(g);
	uint8_t b[4];

	if (label < 0)
		return false;
	if (label == 0xf9) {
		if (byte(g) != 4 || !take(g, b, sizeof(b)) || byte(g) != 0)
			return false;
		g->gce.disposal = (b[0] >> 2) & 7;
		g->gce.delay = le16(b + 1) * 10;
		g->gce.transparent = (b[0] & 1) ? b[3] : -1;
		return g->gce.disposal <= 3;
	}
	/* Plain Text is a graphic block with its own GCE. It is not rendered. */
	if (label == 0x01)
		g->gce = (struct control){ .transparent = -1 };
	/* Comment, application (including repeat counts), and other extensions. */
	return skip_blocks(g, 0);
}

struct lzw_stream {
	unsigned bits, count, block;
};

static int read_code(struct saver_gif *g, struct lzw_stream *s, unsigned width)
{
	while (s->count < width) {
		if (!s->block) {
			int n = byte(g);

			if (n <= 0)
				return -1;
			s->block = (unsigned)n;
		}
		int b = byte(g);

		if (b < 0)
			return -1;
		s->block--;
		s->bits |= (unsigned)b << s->count;
		s->count += 8;
	}
	int code = s->bits & ((1u << width) - 1);

	s->bits >>= width;
	s->count -= width;
	return code;
}

static bool decode_pixels(struct saver_gif *g, bool interlace)
{
	static const unsigned start[] = { 0, 4, 2, 1 }, step[] = { 8, 8, 4, 2 };
	struct lzw_stream stream = {0};
	int minimum = byte(g);
	unsigned x = 0, y = 0, pass = 0, left = g->frame.w * g->frame.h;
	uint16_t *row = g->canvas + g->frame.y * g->w + g->frame.x;

	if (minimum < 2 || minimum > 8)
		return false;
	unsigned clear = 1u << minimum, end = clear + 1, next = end + 1;
	unsigned width = minimum + 1, previous = LZW_CODES, first = 0;

	for (;;) {
		int code = read_code(g, &stream, width);

		if (code < 0)
			return false;
		unsigned value = (unsigned)code, depth = 0;

		if (value == clear) {
			width = minimum + 1;
			next = end + 1;
			previous = LZW_CODES;
			continue;
		}
		if (value == end)
			return !left && skip_blocks(g, stream.block);
		if (!left || value > next || (previous == LZW_CODES && value >= clear))
			return false;
		if (value == next) {
			g->stack[depth++] = first;
			value = previous;
		}
		while (value >= clear) {
			/* Prefixes are strictly older entries. Also cap output before
			 * expanding a string that could overrun the frame. */
			if (value <= end || value >= next || depth >= left || depth >= LZW_CODES - 1 ||
			    g->prefix[value] >= value)
				return false;
			g->stack[depth++] = g->suffix[value];
			value = g->prefix[value];
		}
		if (depth >= left)
			return false;
		first = value;
		g->stack[depth++] = first;
		if (previous != LZW_CODES && next < LZW_CODES) {
			g->prefix[next] = previous;
			g->suffix[next++] = first;
			if (next == (1u << width) && width < 12)
				width++;
		}
		previous = (unsigned)code;
		left -= depth;
		while (depth) {
			unsigned color = g->stack[--depth];

			if (color >= g->colors)
				return false;
			if ((int)color != g->gce.transparent)
				row[x] = g->palette[color];
			if (++x == g->frame.w) {
				x = 0;
				if (interlace) {
					y += step[pass];
					while (y >= g->frame.h && pass < 3)
						y = start[++pass];
				} else {
					y++;
				}
				if (y < g->frame.h)
					row = g->canvas + (g->frame.y + y) * g->w + g->frame.x;
				else if (depth || left)
					return false;
			}
		}
	}
}

static void fill_rect(struct saver_gif *g, struct rect r, uint16_t color)
{
	for (unsigned y = r.y; y < r.y + r.h; y++)
		for (unsigned x = r.x; x < r.x + r.w; x++)
			g->canvas[y * g->w + x] = color;
}

enum saver_gif_result saver_gif_next(struct saver_gif *g, unsigned *delay_ms)
{
	uint8_t desc[9];
	int marker;
	size_t bytes = g->w * g->h * sizeof(*g->canvas);

	g->budget = MAX_FRAME_BYTES;
	while ((marker = byte(g)) == 0x21)
		if (!extension(g))
			return GIF_BAD;
	if (marker == 0x3b)
		return g->shown ? GIF_END : GIF_BAD;
	if (marker != 0x2c || !take(g, desc, sizeof(desc)))
		return GIF_BAD;
	g->frame = (struct rect){ le16(desc), le16(desc + 2), le16(desc + 4), le16(desc + 6) };
	if (!g->frame.w || !g->frame.h || g->frame.x + g->frame.w > g->w || g->frame.y + g->frame.h > g->h)
		return GIF_BAD;
	g->palette = g->global;
	g->colors = g->global_n;
	if (desc[8] & 0x80) {
		g->palette = g->local;
		g->colors = 2u << (desc[8] & 7);
		if (!read_palette(g, g->local, g->colors))
			return GIF_BAD;
	}
	if (!g->colors || g->gce.transparent >= (int)g->colors)
		return GIF_BAD;
	if (!g->shown)
		fill_rect(g, (struct rect){ 0, 0, g->w, g->h }, g->gce.transparent < 0 ? g->bg : 0);
	else if (g->previous_gce.disposal == 2)
		fill_rect(g, g->previous, g->previous_gce.transparent < 0 ? g->bg : 0);
	else if (g->previous_gce.disposal == 3)
		memcpy(g->canvas, g->restore, bytes);
	if (g->gce.disposal == 3) {
		if (!g->restore && !(g->restore = malloc(bytes)))
			return GIF_NO_MEMORY;
		memcpy(g->restore, g->canvas, bytes);
	}
	if (!decode_pixels(g, desc[8] & 0x40))
		return GIF_BAD;
	*delay_ms = g->gce.delay < 67 ? 67 : g->gce.delay;
	g->previous = g->frame;
	g->previous_gce = g->gce;
	g->gce = (struct control){ .transparent = -1 };
	g->shown = true;
	return GIF_OK;
}

void saver_gif_render(const struct saver_gif *g, uint16_t *out, unsigned side, bool fit)
{
	/* Map output pixels back into the source rectangle. Keeping the draw
	 * buffer panel-sized bounds work even for extreme aspect ratios. */
	unsigned sw = g->w, sh = g->h, dw = side, dh = side, sx = 0, sy = 0;
	unsigned xmap[MAX_SIDE];

	if (!side || side > MAX_SIDE)
		return;
	if (sw == side && sh == side) {
		memcpy(out, g->canvas, side * side * sizeof(*out));
		return;
	}
	if (fit) {
		if (sw > sh)
			dh = sh * side / sw;
		else
			dw = sw * side / sh;
		memset(out, 0, side * side * sizeof(*out));
	} else if (sw > sh) {
		sw = sh;
		sx = (g->w - sw) / 2;
	} else {
		sh = sw;
		sy = (g->h - sh) / 2;
	}
	for (unsigned x = 0; x < dw; x++)
		xmap[x] = x * sw / dw;
	for (unsigned y = 0; y < dh; y++) {
		const uint16_t *src = g->canvas + (sy + y * sh / dh) * g->w + sx;
		uint16_t *dst = out + (y + (side - dh) / 2) * side + (side - dw) / 2;

		for (unsigned x = 0; x < dw; x++)
			dst[x] = src[xmap[x]];
	}
}
