/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "check.h"
#include "roulette.h"

#include <stdio.h>
#include <string.h>

static struct roulette_album make_album(const char *name, const char *artist, const char *genre, int year,
					uint16_t tracks, bool fav)
{
	struct roulette_album a;

	memset(&a, 0, sizeof(a));
	snprintf(a.album, sizeof(a.album), "%s", name);
	snprintf(a.artist, sizeof(a.artist), "%s", artist);
	snprintf(a.albumartist, sizeof(a.albumartist), "%s", artist);
	snprintf(a.genre, sizeof(a.genre), "%s", genre);
	a.year = year;
	a.track_count = tracks;
	a.is_favorite = fav;
	return a;
}

static void test_filters(void)
{
	struct roulette_album a89 = make_album("Bleach", "Nirvana", "Grunge; Rock", 1989, 11, false);
	struct roulette_album a91 = make_album("Nevermind", "Nirvana", "Rock, Alternative", 1991, 13, true);
	struct roulette_album a01 = make_album("Discovery", "Daft Punk", "Electronic", 2001, 14, false);
	struct roulette_album a15 = make_album("Currents", "Tame Impala", "Psychedelic", 2015, 13, true);
	struct roulette_album a24 = make_album("Single", "Artist", "", 2024, 2, false);
	struct roulette_album empty = make_album("", "Artist", "Rock", 1995, 10, true);
	struct roulette_filter f;

	memset(&f, 0, sizeof(f));
	f.kind = ROULETTE_FILTER_ALL;
	CHECK(roulette_matches_filter(&f, &a89));
	CHECK(!roulette_matches_filter(&f, &empty));

	f.kind = ROULETTE_FILTER_FAVORITES;
	CHECK(!roulette_matches_filter(&f, &a89));
	CHECK(roulette_matches_filter(&f, &a91));

	f.kind = ROULETTE_FILTER_ERA_80S;
	CHECK(roulette_matches_filter(&f, &a89));
	CHECK(!roulette_matches_filter(&f, &a91));

	f.kind = ROULETTE_FILTER_ERA_90S;
	CHECK(roulette_matches_filter(&f, &a91));
	CHECK(!roulette_matches_filter(&f, &a01));

	f.kind = ROULETTE_FILTER_ERA_00S;
	CHECK(roulette_matches_filter(&f, &a01));
	CHECK(!roulette_matches_filter(&f, &a15));

	f.kind = ROULETTE_FILTER_ERA_10S;
	CHECK(roulette_matches_filter(&f, &a15));
	CHECK(!roulette_matches_filter(&f, &a24));

	f.kind = ROULETTE_FILTER_ERA_20S;
	CHECK(roulette_matches_filter(&f, &a24));
	CHECK(!roulette_matches_filter(&f, &a15));

	f.kind = ROULETTE_FILTER_GENRE;
	snprintf(f.genre, sizeof(f.genre), "rock");
	CHECK(roulette_matches_filter(&f, &a89));
	CHECK(roulette_matches_filter(&f, &a91));
	CHECK(!roulette_matches_filter(&f, &a01));
	CHECK(!roulette_matches_filter(&f, &a24));

	f.genre[0] = 0;
	CHECK(roulette_matches_filter(&f, &a01));
	CHECK(!roulette_matches_filter(&f, &a24));

	f.kind = ROULETTE_FILTER_FULL_ALBUMS;
	CHECK(roulette_matches_filter(&f, &a89));
	CHECK(!roulette_matches_filter(&f, &a24));
	a24.track_count = 4;
	CHECK(roulette_matches_filter(&f, &a24));
}

static void test_huge_stream_bounded_and_uniform(void)
{
	struct roulette_reservoir r;
	struct roulette_filter f = { .kind = ROULETTE_FILTER_ALL };
	uint32_t buckets[10] = { 0 };
	char name[32];

	/* 100,000 synthetic album stream fits strictly inside ROULETTE_CAP (128). */
	roulette_reservoir_init(&r, 0x12345678ULL, &f);
	for (uint32_t i = 0; i < 100000U; i++) {
		struct roulette_album a;
		snprintf(name, sizeof(name), "Album-%u", i);
		a = make_album(name, "Artist", "Rock", 1990 + (int)(i % 35), 10, false);
		roulette_reservoir_push(&r, &a);
		CHECK(r.count <= ROULETTE_CAP);
	}
	CHECK(r.count == ROULETTE_CAP);
	CHECK(r.total_seen == 100000ULL);
	CHECK(r.total_matched == 100000ULL);

	/* Uniformity across 1,000 albums and 2,000 seeds (256,000 draws -> ~25,600 per decile). */
	for (uint32_t s = 1; s <= 2000U; s++) {
		roulette_reservoir_init(&r, (uint64_t)s * 0x9e3779b97f4a7c15ULL, &f);
		for (uint32_t i = 0; i < 1000U; i++) {
			struct roulette_album a;
			snprintf(name, sizeof(name), "%04u", i);
			a = make_album(name, "A", "G", 2000, 8, false);
			roulette_reservoir_push(&r, &a);
		}
		for (size_t k = 0; k < r.count; k++) {
			unsigned id = (unsigned)atoi(r.items[k].album);
			buckets[id / 100U]++;
		}
	}
	for (int b = 0; b < 10; b++) {
		CHECK(buckets[b] >= 23040U);
		CHECK(buckets[b] <= 28160U);
	}
}

static void test_wheel_and_spin_math(void)
{
	struct roulette_reservoir r;
	struct roulette_wheel w;
	struct roulette_spin s;
	struct roulette_filter f = { .kind = ROULETTE_FILTER_ALL };
	char name[32];

	roulette_reservoir_init(&r, 42, &f);
	CHECK(roulette_wheel_build(&r, &w, NULL) == 0);

	for (int count = 1; count <= 10; count++) {
		roulette_reservoir_init(&r, (uint64_t)count * 97ULL, &f);
		for (int i = 0; i < count; i++) {
			struct roulette_album a;
			snprintf(name, sizeof(name), "Alb %d", i);
			a = make_album(name, "Art", "Pop", 2005, 8, false);
			roulette_reservoir_push(&r, &a);
		}
		int n_slots = roulette_wheel_build(&r, &w, count > 1 ? "Alb 0" : NULL);
		CHECK(n_slots >= 1 && n_slots <= ROULETTE_WHEEL_SLOTS);
		if (count > 1)
			CHECK(strcmp(w.slots[w.winner_slot].album, "Alb 0") != 0);

		for (int dir = -1; dir <= 1; dir += 2) {
			roulette_spin_start(&s, &w, 37.5f, dir, 4, 1500, &r.rng);
			CHECK(s.active);
			CHECK(!roulette_spin_done(&s, 0));
			CHECK(!roulette_spin_done(&s, 1499));
			CHECK(roulette_spin_done(&s, 1500));
			float end_deg = roulette_spin_eval(&s, 1500);
			CHECK(roulette_slot_at_angle(end_deg, w.n_slots) == w.winner_slot);
		}
	}

	CHECK(roulette_ease_out(0.0f) == 0.0f);
	CHECK(roulette_ease_out(1.0f) == 1.0f);
	CHECK(roulette_ease_out(0.5f) > 0.5f);
}

static void test_initials(void)
{
	char out[8];

	roulette_album_initial("dark side", out, sizeof(out));
	CHECK(!strcmp(out, "D"));
	roulette_album_initial("  1989", out, sizeof(out));
	CHECK(!strcmp(out, "1"));
	roulette_album_initial("Альфа", out, sizeof(out));
	CHECK(!strcmp(out, "А"));
	roulette_album_initial("", out, sizeof(out));
	CHECK(!strcmp(out, "?"));
}

int main(void)
{
	test_filters();
	test_huge_stream_bounded_and_uniform();
	test_wheel_and_spin_math();
	test_initials();
	CHECK_DONE();
}
