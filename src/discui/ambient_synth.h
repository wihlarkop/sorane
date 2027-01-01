#pragma once

#include <stddef.h>
#include <stdint.h>

#define AMBIENT_RATE 22050
#define AMBIENT_FRAMES (12 * AMBIENT_RATE)
#define AMBIENT_PEAK 8230
#define AMBIENT_DIR "/run/discfw/ambient"
#define AMBIENT_FILENAME "sanctuary.wav"
#define AMBIENT_PATH AMBIENT_DIR "/" AMBIENT_FILENAME

enum ambient_layer {
	AMBIENT_RAIN, AMBIENT_PINK, AMBIENT_BROWN, AMBIENT_OCEAN,
	AMBIENT_FIRE, AMBIENT_VINYL, AMBIENT_LAYERS
};

enum ambient_result { AMBIENT_DONE, AMBIENT_FAILED, AMBIENT_UNAVAILABLE };

enum ambient_result ambient_render(int16_t *pcm, size_t frames, const unsigned levels[AMBIENT_LAYERS]);
enum ambient_result ambient_write(const unsigned levels[AMBIENT_LAYERS]);
void ambient_remove(void);
