/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Pure C Album Roulette core: bounded reservoir sampler, filter matching,
 * uniform wheel slot builder, and ease-out spin curve math.
 * Zero LVGL or MPD dependencies so host unit tests run directly.
 */
#include "roulette.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static uint64_t splitmix64(uint64_t *x)
{
	uint64_t z = (*x += 0x9e3779b97f4a7c15ULL);

	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
	z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
	return z ^ (z >> 31);
}

void roulette_rng_seed(struct roulette_rng *rng, uint64_t seed)
{
	if (!rng)
		return;
	rng->state = seed ? seed : 0x517cc1b727220a95ULL;
	(void)splitmix64(&rng->state);
}

uint32_t roulette_rng_u32(struct roulette_rng *rng)
{
	return (uint32_t)(splitmix64(&rng->state) >> 32);
}

uint64_t roulette_rng_bound64(struct roulette_rng *rng, uint64_t bound)
{
	uint64_t threshold;

	if (!rng || bound <= 1)
		return 0;
	threshold = (0ULL - bound) % bound;
	for (;;) {
		uint64_t r = splitmix64(&rng->state);
		if (r >= threshold)
			return r % bound;
	}
}

uint32_t roulette_rng_bound(struct roulette_rng *rng, uint32_t bound)
{
	return (uint32_t)roulette_rng_bound64(rng, (uint64_t)bound);
}

const char *roulette_filter_name(enum roulette_filter_kind kind)
{
	switch (kind) {
	case ROULETTE_FILTER_ALL:
		return "All";
	case ROULETTE_FILTER_FAVORITES:
		return "Favorites";
	case ROULETTE_FILTER_ERA_80S:
		return "80s";
	case ROULETTE_FILTER_ERA_90S:
		return "90s";
	case ROULETTE_FILTER_ERA_00S:
		return "00s";
	case ROULETTE_FILTER_ERA_10S:
		return "10s";
	case ROULETTE_FILTER_ERA_20S:
		return "20s";
	case ROULETTE_FILTER_GENRE:
		return "Genre";
	case ROULETTE_FILTER_FULL_ALBUMS:
		return "Full (4+)";
	default:
		return "All";
	}
}

void roulette_filter_label(const struct roulette_filter *f, char *buf, size_t len)
{
	if (!buf || !len)
		return;
	if (!f) {
		snprintf(buf, len, "All");
		return;
	}
	if (f->kind == ROULETTE_FILTER_GENRE && f->genre[0]) {
		snprintf(buf, len, "%s", f->genre);
		return;
	}
	snprintf(buf, len, "%s", roulette_filter_name(f->kind));
}

static bool genre_matches(const char *haystack, const char *needle)
{
	const char *p = haystack;
	size_t nlen;

	if (!needle[0])
		return haystack[0] != '\0';
	if (!haystack[0])
		return false;
	if (!strcasecmp(haystack, needle))
		return true;
	nlen = strlen(needle);
	while (*p) {
		const char *end, *trim_end;
		size_t tok_len;

		while (*p == ' ' || *p == '\t' || *p == ',' || *p == ';')
			p++;
		if (!*p)
			break;
		end = p;
		while (*end && *end != ',' && *end != ';')
			end++;
		trim_end = end;
		while (trim_end > p && (trim_end[-1] == ' ' || trim_end[-1] == '\t'))
			trim_end--;
		tok_len = (size_t)(trim_end - p);
		if (tok_len == nlen && !strncasecmp(p, needle, nlen))
			return true;
		p = *end ? end + 1 : end;
	}
	return false;
}

bool roulette_matches_filter(const struct roulette_filter *f, const struct roulette_album *a)
{
	if (!a || !a->album[0])
		return false;
	if (!f || f->kind == ROULETTE_FILTER_ALL)
		return true;
	switch (f->kind) {
	case ROULETTE_FILTER_FAVORITES:
		return a->is_favorite;
	case ROULETTE_FILTER_ERA_80S:
		return a->year >= 1980 && a->year <= 1989;
	case ROULETTE_FILTER_ERA_90S:
		return a->year >= 1990 && a->year <= 1999;
	case ROULETTE_FILTER_ERA_00S:
		return a->year >= 2000 && a->year <= 2009;
	case ROULETTE_FILTER_ERA_10S:
		return a->year >= 2010 && a->year <= 2019;
	case ROULETTE_FILTER_ERA_20S:
		return a->year >= 2020 && a->year <= 2029;
	case ROULETTE_FILTER_GENRE:
		return genre_matches(a->genre, f->genre);
	case ROULETTE_FILTER_FULL_ALBUMS:
		return a->track_count >= 4;
	default:
		return true;
	}
}

void roulette_reservoir_init(struct roulette_reservoir *r, uint64_t seed, const struct roulette_filter *f)
{
	if (!r)
		return;
	memset(r, 0, sizeof(*r));
	if (f)
		r->filter = *f;
	else
		r->filter.kind = ROULETTE_FILTER_ALL;
	roulette_rng_seed(&r->rng, seed);
}

static void copy_album(struct roulette_album *dst, const struct roulette_album *src)
{
	snprintf(dst->album, sizeof(dst->album), "%s", src->album);
	snprintf(dst->artist, sizeof(dst->artist), "%s", src->artist);
	snprintf(dst->albumartist, sizeof(dst->albumartist), "%s", src->albumartist);
	snprintf(dst->genre, sizeof(dst->genre), "%s", src->genre);
	snprintf(dst->sample_uri, sizeof(dst->sample_uri), "%s", src->sample_uri);
	dst->year = src->year;
	dst->track_count = src->track_count;
	dst->is_favorite = src->is_favorite;
}

bool roulette_reservoir_push(struct roulette_reservoir *r, const struct roulette_album *a)
{
	uint64_t slot;

	if (!r || !a || !a->album[0])
		return false;
	r->total_seen++;
	if (!roulette_matches_filter(&r->filter, a))
		return false;
	r->total_matched++;
	if (r->count < ROULETTE_CAP) {
		copy_album(&r->items[r->count++], a);
		return true;
	}
	/* Vitter's Algorithm R: exact uniform probability ROULETTE_CAP / total_matched. */
	slot = roulette_rng_bound64(&r->rng, r->total_matched);
	if (slot < ROULETTE_CAP) {
		copy_album(&r->items[slot], a);
		return true;
	}
	return false;
}

int roulette_wheel_build(struct roulette_reservoir *r, struct roulette_wheel *w, const char *avoid_album)
{
	uint8_t idx[ROULETTE_CAP];
	size_t n;
	int k, target_slots;

	if (!w)
		return 0;
	memset(w, 0, sizeof(*w));
	if (!r || !r->count)
		return 0;

	n = r->count > ROULETTE_CAP ? ROULETTE_CAP : r->count;
	for (size_t i = 0; i < n; i++)
		idx[i] = (uint8_t)i;

	k = (int)(n > ROULETTE_WHEEL_SLOTS ? ROULETTE_WHEEL_SLOTS : n);
	for (int i = 0; i < k; i++) {
		size_t j = (size_t)i + (size_t)roulette_rng_bound(&r->rng, (uint32_t)(n - (size_t)i));
		uint8_t tmp = idx[i];
		idx[i] = idx[j];
		idx[j] = tmp;
	}

	/* Keep 5..8 segments when >=2 albums exist so the dial feels balanced and each album appears equally often. */
	if (n == 1)
		target_slots = 1;
	else if (n == 2 || n == 3)
		target_slots = 6;
	else if (n == 4)
		target_slots = 8;
	else
		target_slots = k;

	for (int i = 0; i < target_slots; i++)
		w->slots[i] = r->items[idx[i % k]];
	w->n_slots = target_slots;
	w->winner_slot = (int)roulette_rng_bound(&r->rng, (uint32_t)target_slots);

	if (avoid_album && avoid_album[0] && n > 1 && !strcmp(w->slots[w->winner_slot].album, avoid_album)) {
		for (int step = 1; step < target_slots; step++) {
			int alt = (w->winner_slot + step) % target_slots;
			if (strcmp(w->slots[alt].album, avoid_album) != 0) {
				w->winner_slot = alt;
				break;
			}
		}
	}
	return w->n_slots;
}

static float wrap360(float deg)
{
	float r = fmodf(deg, 360.0f);

	return r < 0.0f ? r + 360.0f : r;
}

float roulette_ease_out(float t)
{
	float inv;

	if (t <= 0.0f)
		return 0.0f;
	if (t >= 1.0f)
		return 1.0f;
	inv = 1.0f - t;
	return 1.0f - inv * inv * inv * inv;
}

void roulette_spin_start(struct roulette_spin *s, const struct roulette_wheel *w, float start_deg, int dir, int turns,
			 uint32_t duration_ms, struct roulette_rng *rng)
{
	float seg_deg, jitter = 0.0f, start_mod, target_mod, delta;
	int rev;

	if (!s)
		return;
	memset(s, 0, sizeof(*s));
	if (!w || w->n_slots <= 0 || w->winner_slot < 0 || w->winner_slot >= w->n_slots)
		return;

	seg_deg = 360.0f / (float)w->n_slots;
	if (rng && w->n_slots > 1) {
		uint32_t u = roulette_rng_bound(rng, 1001U);
		jitter = (((float)u / 1000.0f) - 0.5f) * 0.56f * seg_deg;
	}
	start_mod = wrap360(start_deg);
	target_mod = wrap360(360.0f - (float)w->winner_slot * seg_deg + jitter);
	rev = turns > 0 ? turns : ROULETTE_DEFAULT_TURNS;
	if (dir < 0) {
		float backward = wrap360(start_mod - target_mod);
		delta = -((float)rev * 360.0f + backward);
	} else {
		float forward = wrap360(target_mod - start_mod);
		delta = (float)rev * 360.0f + forward;
	}

	s->start_deg = start_mod;
	s->total_delta = delta;
	s->duration_ms = duration_ms > 0 ? duration_ms : ROULETTE_DEFAULT_SPIN_MS;
	s->winner_slot = w->winner_slot;
	s->n_slots = w->n_slots;
	s->active = true;
}

float roulette_spin_eval(const struct roulette_spin *s, uint32_t elapsed_ms)
{
	float t;

	if (!s)
		return 0.0f;
	if (!s->active || !s->duration_ms)
		return wrap360(s->start_deg + s->total_delta);
	if (elapsed_ms >= s->duration_ms)
		return wrap360(s->start_deg + s->total_delta);
	t = (float)elapsed_ms / (float)s->duration_ms;
	return wrap360(s->start_deg + s->total_delta * roulette_ease_out(t));
}

bool roulette_spin_done(const struct roulette_spin *s, uint32_t elapsed_ms)
{
	return !s || !s->active || !s->duration_ms || elapsed_ms >= s->duration_ms;
}

int roulette_slot_at_angle(float wheel_deg, int n_slots)
{
	float seg_deg, local_deg, shifted;
	int slot;

	if (n_slots <= 1)
		return 0;
	seg_deg = 360.0f / (float)n_slots;
	local_deg = wrap360(360.0f - wrap360(wheel_deg));
	shifted = wrap360(local_deg + seg_deg * 0.5f);
	slot = (int)(shifted / seg_deg);
	if (slot < 0)
		slot = 0;
	if (slot >= n_slots)
		slot %= n_slots;
	return slot;
}

void roulette_album_initial(const char *album, char *out, size_t len)
{
	const unsigned char *p;
	size_t clen = 1;

	if (!out || !len)
		return;
	if (!album || !album[0]) {
		snprintf(out, len, "?");
		return;
	}
	p = (const unsigned char *)album;
	while (*p == ' ' || *p == '\t')
		p++;
	if (!*p) {
		snprintf(out, len, "?");
		return;
	}
	if (*p < 0x80) {
		unsigned char ch = (unsigned char)toupper(*p);
		if (len >= 2) {
			out[0] = (char)ch;
			out[1] = 0;
		} else {
			out[0] = 0;
		}
		return;
	}
	if ((p[0] & 0xe0) == 0xc0 && (p[1] & 0xc0) == 0x80)
		clen = 2;
	else if ((p[0] & 0xf0) == 0xe0 && (p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80)
		clen = 3;
	else if ((p[0] & 0xf8) == 0xf0 && (p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80 && (p[3] & 0xc0) == 0x80)
		clen = 4;
	if (clen >= len)
		clen = len - 1;
	memcpy(out, p, clen);
	out[clen] = 0;
}
