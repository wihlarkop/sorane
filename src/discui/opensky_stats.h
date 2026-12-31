/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#define OPENSKY_STATS_CAP 64
#define OPENSKY_STATS_NAME 96

enum opensky_stats_kind { SKY_ARTIST, SKY_ALBUM };

struct opensky_stats_entry {
	uint32_t seconds, night_seconds, day;
	char name[OPENSKY_STATS_NAME];
	char album_artist[OPENSKY_STATS_NAME];
};

struct opensky_stats {
	uint32_t total, month_seconds, week_seconds, month, week, day, streak;
	struct opensky_stats_entry entries[OPENSKY_STATS_CAP];
};

struct opensky_stats_summary {
	uint32_t total, month_seconds, week_seconds, streak;
	const struct opensky_stats_entry *artist, *album;
};

uint32_t opensky_stats_day(const struct tm *local);
void opensky_stats_record_tick(struct opensky_stats *stats, const struct tm *local,
                               const char *artist, const char *album, const char *album_artist,
                               unsigned seconds);
struct opensky_stats_summary opensky_stats_summary(const struct opensky_stats *stats,
                                                   const struct tm *local);
const struct opensky_stats_entry *opensky_stats_find(const struct opensky_stats *stats,
                                                    enum opensky_stats_kind kind,
                                                    const char *name, const char *album_artist);
bool opensky_stats_load(struct opensky_stats *stats, const char *path);
bool opensky_stats_save(const struct opensky_stats *stats, const char *path);

#ifndef OPENSKY_V12_HOST_TEST
void opensky_stats_init(void);
void opensky_stats_show(void);
const struct opensky_stats *opensky_stats_current(void);
#endif
