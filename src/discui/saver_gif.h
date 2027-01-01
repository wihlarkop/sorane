/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdbool.h>
#include <stdint.h>

enum saver_gif_result {
	GIF_OK,
	GIF_END,
	GIF_MISSING,
	GIF_TOO_LARGE,
	GIF_BAD,
	GIF_NO_MEMORY,
};

struct saver_gif;

/* Takes ownership of fd, including on failure. */
enum saver_gif_result saver_gif_open(int fd, struct saver_gif **out);
void saver_gif_close(struct saver_gif *gif);
enum saver_gif_result saver_gif_next(struct saver_gif *gif, unsigned *delay_ms);
/* Render to a square buffer no larger than 360 × 360. */
void saver_gif_render(const struct saver_gif *gif, uint16_t *out, unsigned side, bool fit);
