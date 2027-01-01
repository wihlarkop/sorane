#include "ambient_synth.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/magic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>

#define SEAM (AMBIENT_RATE / 4)
#define WAV_BYTES (44 + 2 * AMBIENT_FRAMES)
#define TEMP_NAME "sanctuary.tmp"

_Static_assert(WAV_BYTES <= 900 * 1024, "ambient WAV exceeds its byte budget");

struct noise {
	uint32_t rng;
	float fast, slow, drop, ember, pop, input, high;
	float pink[7];
	unsigned tick;
};

static float white(struct noise *n)
{
	n->rng ^= n->rng << 13;
	n->rng ^= n->rng >> 17;
	n->rng ^= n->rng << 5;
	return (float)(n->rng >> 8) * (1.0f / 8388608.0f) - 1.0f;
}

static float sample(struct noise *n, const float gain[AMBIENT_LAYERS], unsigned frame)
{
	float w = white(n), click = white(n);
	float pink = w;
	unsigned changed = ++n->tick;

	/* Stagger octave-band sample-and-hold updates. */
	for (unsigned i = 0; i < 7; i++, changed >>= 1) {
		if ((changed & 1) && !(n->tick & ((1u << i) - 1)))
			n->pink[i] = white(n);
		pink += n->pink[i];
	}
	n->fast += 0.12f * (w - n->fast);
	n->slow += 0.012f * (w - n->slow);
	n->drop *= 0.992f;
	n->ember *= 0.966f;
	n->pop *= 0.58f;
	if (click > 0.993f)
		n->drop = 0.45f + 0.55f * white(n);
	if (click < -0.9982f)
		n->ember = white(n);
	if (click > 0.9991f)
		n->pop = 0.5f * white(n);

	/* A smooth triangular swell repeats three times in twelve seconds. */
	float phase = (float)(frame % (4 * AMBIENT_RATE)) / (4 * AMBIENT_RATE);
	float swell = phase < 0.5f ? 2.0f * phase : 2.0f - 2.0f * phase;
	swell = swell * swell * (3.0f - 2.0f * swell);
	float mix = gain[AMBIENT_RAIN] * ((0.42f + 0.50f * n->drop) * (w - n->fast) + n->fast)
		+ gain[AMBIENT_PINK] * (0.28f * pink)
		+ gain[AMBIENT_BROWN] * (4.0f * n->slow)
		+ gain[AMBIENT_OCEAN] * ((0.22f + 0.95f * swell) * (2.4f * n->fast + 1.6f * n->slow))
		+ gain[AMBIENT_FIRE] * (2.3f * n->slow + n->ember * (0.6f * w + 1.2f * n->fast))
		+ gain[AMBIENT_VINYL] * (0.12f * w + 0.38f * n->fast + n->pop);
	n->high = mix - n->input + 0.997f * n->high;
	n->input = mix;
	return n->high;
}

static int16_t limit(float x)
{
	/* Leave headroom for removing the residual mean of the finite loop. */
	float mag = x < 0.0f ? -x : x;
	return (int16_t)(0.95f * AMBIENT_PEAK * x / (0.8f + mag));
}

enum ambient_result ambient_render(int16_t *pcm, size_t frames, const unsigned levels[AMBIENT_LAYERS])
{
	struct noise noise = { .rng = 0x57ec9a31u };
	float gain[AMBIENT_LAYERS], head[SEAM];
	int64_t sum = 0;
	unsigned total = 0;

	if (!pcm || !levels || frames != AMBIENT_FRAMES)
		return AMBIENT_FAILED;
	for (unsigned i = 0; i < AMBIENT_LAYERS; i++) {
		if (levels[i] > 100)
			return AMBIENT_FAILED;
		total += levels[i];
	}
	for (unsigned i = 0; i < AMBIENT_LAYERS; i++)
		gain[i] = (float)levels[i] / (total > 100 ? total : 100);

	for (unsigned i = 0; i < SEAM; i++)
		head[i] = sample(&noise, gain, i);
	for (unsigned i = 0; i < AMBIENT_FRAMES; i++) {
		float x = sample(&noise, gain, i + SEAM);

		if (i >= AMBIENT_FRAMES - SEAM) {
			unsigned j = i - (AMBIENT_FRAMES - SEAM);
			float t = (float)j / (SEAM - 1);
			t = t * t * (3.0f - 2.0f * t);
			x += t * (head[j] - x);
		}
		pcm[i] = limit(x);
		sum += pcm[i];
	}
	int mean = (int)(sum / AMBIENT_FRAMES);
	for (unsigned i = 0; i < AMBIENT_FRAMES; i++) {
		int v = pcm[i] - mean;
		pcm[i] = v < -AMBIENT_PEAK ? -AMBIENT_PEAK : v > AMBIENT_PEAK ? AMBIENT_PEAK : v;
	}
	return AMBIENT_DONE;
}

static int open_dir(bool create)
{
	struct stat st;
	struct statfs fs;
	int run = open("/run", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	int parent, dir;

	if (run < 0)
		return -1;
	if (fstatfs(run, &fs) < 0 || fs.f_type != TMPFS_MAGIC ||
	    (create && mkdirat(run, "discfw", 0755) < 0 && errno != EEXIST)) {
		close(run);
		return -1;
	}
	parent = openat(run, "discfw", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	close(run);
	if (parent < 0)
		return -1;
	if (fstat(parent, &st) < 0 || st.st_uid != geteuid() || (st.st_mode & 022) ||
	    fstatfs(parent, &fs) < 0 || fs.f_type != TMPFS_MAGIC ||
	    (create && mkdirat(parent, "ambient", 0700) < 0 && errno != EEXIST)) {
		close(parent);
		return -1;
	}
	dir = openat(parent, "ambient", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	close(parent);
	if (dir >= 0 && (fstat(dir, &st) < 0 || st.st_uid != geteuid() || (st.st_mode & 077) ||
			fstatfs(dir, &fs) < 0 || fs.f_type != TMPFS_MAGIC)) {
		close(dir);
		return -1;
	}
	return dir;
}

static void le(unsigned char *p, uint32_t value, unsigned bytes)
{
	for (unsigned i = 0; i < bytes; i++)
		p[i] = (unsigned char)(value >> (8 * i));
}

static bool write_wav(FILE *f, const int16_t *pcm)
{
	unsigned char header[44] = {
		[0] = 'R', 'I', 'F', 'F', [8] = 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ',
		[16] = 16, [20] = 1, [22] = 1, [32] = 2, [34] = 16, [36] = 'd', 'a', 't', 'a',
	};
	unsigned char chunk[1024];

	le(header + 4, WAV_BYTES - 8, 4);
	le(header + 24, AMBIENT_RATE, 4);
	le(header + 28, AMBIENT_RATE * 2, 4);
	le(header + 40, AMBIENT_FRAMES * 2, 4);
	if (fwrite(header, 1, sizeof(header), f) != sizeof(header))
		return false;
	for (size_t off = 0; off < AMBIENT_FRAMES;) {
		size_t n = AMBIENT_FRAMES - off;
		if (n > sizeof(chunk) / 2)
			n = sizeof(chunk) / 2;
		for (size_t i = 0; i < n; i++)
			le(chunk + 2 * i, (uint16_t)pcm[off + i], 2);
		if (fwrite(chunk, 2, n, f) != n)
			return false;
		off += n;
	}
	return true;
}

enum ambient_result ambient_write(const unsigned levels[AMBIENT_LAYERS])
{
	int dir = open_dir(true);
	enum ambient_result result = AMBIENT_FAILED;

	if (dir < 0)
		return AMBIENT_UNAVAILABLE;
	int16_t *pcm = malloc(AMBIENT_FRAMES * sizeof(*pcm));
	if (pcm && ambient_render(pcm, AMBIENT_FRAMES, levels) == AMBIENT_DONE) {
		/* The application owns this single file slot and has one writer. */
		unlinkat(dir, TEMP_NAME, 0);
		int fd = openat(dir, TEMP_NAME, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
		if (fd >= 0) {
			FILE *f = fdopen(fd, "wb");
			if (f) {
				bool ok = write_wav(f, pcm);
				if (fclose(f) == 0 && ok && renameat(dir, TEMP_NAME, dir, AMBIENT_FILENAME) == 0)
					result = AMBIENT_DONE;
			} else {
				close(fd);
			}
			if (result != AMBIENT_DONE)
				unlinkat(dir, TEMP_NAME, 0);
		}
	}
	free(pcm);
	close(dir);
	return result;
}

void ambient_remove(void)
{
	int dir = open_dir(false);
	if (dir >= 0) {
		unlinkat(dir, AMBIENT_FILENAME, 0);
		unlinkat(dir, TEMP_NAME, 0);
		close(dir);
	}
}
