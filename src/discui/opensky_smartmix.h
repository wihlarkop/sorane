/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "opensky_stats.h"

enum opensky_mix_kind { MIX_RECENT, MIX_HEAVY, MIX_FORGOTTEN, MIX_NIGHT, MIX_COUNT };

#define OPENSKY_MIX_CAP 24
#define OPENSKY_MIX_URI 1024

struct opensky_mix {
	enum opensky_mix_kind kind;
	uint32_t day;
	unsigned count;
	struct {
		char uri[OPENSKY_MIX_URI];
		uint64_t score;
	} tracks[OPENSKY_MIX_CAP];
};

void opensky_smartmix_offer(struct opensky_mix *mix, const struct opensky_stats *stats,
                            const char *uri, const char *artist, const char *album,
                            const char *album_artist, long added);
#ifndef OPENSKY_V12_HOST_TEST
void opensky_smartmix_show(void);
#endif
