/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ROULETTE_CAP 128
#define ROULETTE_WHEEL_SLOTS 8
#define ROULETTE_NAME_MAX 96
#define ROULETTE_ARTIST_MAX 64
#define ROULETTE_GENRE_MAX 64
#define ROULETTE_URI_MAX 256
#define ROULETTE_DEFAULT_SPIN_MS 1500U
#define ROULETTE_DEFAULT_TURNS 4

enum roulette_filter_kind {
	ROULETTE_FILTER_ALL = 0,
	ROULETTE_FILTER_FAVORITES,
	ROULETTE_FILTER_ERA_80S,
	ROULETTE_FILTER_ERA_90S,
	ROULETTE_FILTER_ERA_00S,
	ROULETTE_FILTER_ERA_10S,
	ROULETTE_FILTER_ERA_20S,
	ROULETTE_FILTER_GENRE,
	ROULETTE_FILTER_FULL_ALBUMS,
	ROULETTE_FILTER_COUNT
};

struct roulette_filter {
	enum roulette_filter_kind kind;
	char genre[ROULETTE_GENRE_MAX];
};

struct roulette_album {
	char album[ROULETTE_NAME_MAX];
	char artist[ROULETTE_ARTIST_MAX];
	char albumartist[ROULETTE_ARTIST_MAX];
	char genre[ROULETTE_GENRE_MAX];
	char sample_uri[ROULETTE_URI_MAX];
	int year;
	uint16_t track_count;
	bool is_favorite;
};

struct roulette_rng {
	uint64_t state;
};

struct roulette_reservoir {
	struct roulette_album items[ROULETTE_CAP];
	size_t count;
	uint64_t total_seen;
	uint64_t total_matched;
	struct roulette_filter filter;
	struct roulette_rng rng;
};

struct roulette_wheel {
	struct roulette_album slots[ROULETTE_WHEEL_SLOTS];
	int n_slots;
	int winner_slot;
};

struct roulette_spin {
	float start_deg;
	float total_delta;
	uint32_t duration_ms;
	int winner_slot;
	int n_slots;
	bool active;
};

void roulette_rng_seed(struct roulette_rng *rng, uint64_t seed);
uint32_t roulette_rng_u32(struct roulette_rng *rng);
uint64_t roulette_rng_bound64(struct roulette_rng *rng, uint64_t bound);
uint32_t roulette_rng_bound(struct roulette_rng *rng, uint32_t bound);

const char *roulette_filter_name(enum roulette_filter_kind kind);
void roulette_filter_label(const struct roulette_filter *f, char *buf, size_t len);
bool roulette_matches_filter(const struct roulette_filter *f, const struct roulette_album *a);

void roulette_reservoir_init(struct roulette_reservoir *r, uint64_t seed, const struct roulette_filter *f);
bool roulette_reservoir_push(struct roulette_reservoir *r, const struct roulette_album *a);

int roulette_wheel_build(struct roulette_reservoir *r, struct roulette_wheel *w, const char *avoid_album);

void roulette_spin_start(struct roulette_spin *s, const struct roulette_wheel *w, float start_deg, int dir, int turns,
			 uint32_t duration_ms, struct roulette_rng *rng);
float roulette_ease_out(float t);
float roulette_spin_eval(const struct roulette_spin *s, uint32_t elapsed_ms);
bool roulette_spin_done(const struct roulette_spin *s, uint32_t elapsed_ms);
int roulette_slot_at_angle(float wheel_deg, int n_slots);

void roulette_album_initial(const char *album, char *out, size_t len);
