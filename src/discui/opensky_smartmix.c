/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "opensky_smartmix.h"

#include <string.h>

static uint64_t rank(const struct opensky_mix *mix, const struct opensky_stats *stats,
                     const char *artist, const char *album, const char *album_artist, long added)
{
	if (mix->kind == MIX_RECENT)
		return added > 0 ? (uint64_t)added : 0;
	const struct opensky_stats_entry *entry = opensky_stats_find(stats, SKY_ALBUM, album, album_artist);
	if (!entry)
		entry = opensky_stats_find(stats, SKY_ARTIST, artist, NULL);
	if (!entry)
		return 0;
	switch (mix->kind) {
	case MIX_HEAVY:
		return entry->seconds;
	case MIX_FORGOTTEN:
		/* Only rediscover known music the listener has not heard in 30 days. */
		return entry->day && mix->day > entry->day && mix->day - entry->day >= 30 ?
		       ((uint64_t)(mix->day - entry->day) << 32) | entry->seconds : 0;
	case MIX_NIGHT:
		return entry->night_seconds;
	default:
		return 0;
	}
}

void opensky_smartmix_offer(struct opensky_mix *mix, const struct opensky_stats *stats,
                            const char *uri, const char *artist, const char *album,
                            const char *album_artist, long added)
{
	size_t len;
	uint64_t score;
	unsigned pos, count = mix->count;

	if (!uri || !(len = strnlen(uri, OPENSKY_MIX_URI)) || len >= OPENSKY_MIX_URI || strstr(uri, "://"))
		return;
	score = rank(mix, stats, artist, album, album_artist, added);
	if (!score || (count == OPENSKY_MIX_CAP && score < mix->tracks[count - 1].score))
		return;
	for (unsigned i = 0; i < count; i++)
		if (!strcmp(uri, mix->tracks[i].uri))
			return;
	for (pos = 0; pos < count; pos++)
		if (score > mix->tracks[pos].score ||
		    (score == mix->tracks[pos].score && strcmp(uri, mix->tracks[pos].uri) < 0))
			break;
	if (pos == OPENSKY_MIX_CAP)
		return;
	if (count < OPENSKY_MIX_CAP)
		count++;
	memmove(&mix->tracks[pos + 1], &mix->tracks[pos], (count - pos - 1) * sizeof(mix->tracks[0]));
	memcpy(mix->tracks[pos].uri, uri, len + 1);
	mix->tracks[pos].score = score;
	mix->count = count;
}

#ifndef OPENSKY_V12_HOST_TEST
#include "lang.h"
#include "mpdc.h"
#include "ui.h"
#include <disc/mpddb.h>
#include <disc/paths.h>
#include <disc/settings.h>
#include <stdio.h>
#include <stdlib.h>

static const char *const labels[MIX_COUNT] = {
	"Recently Added", "Heavy Rotation", "Forgotten Gems", "Late Night",
};

static void offer_song(void *ctx, const struct mpddb_song *s)
{
	opensky_smartmix_offer(ctx, opensky_stats_current(), s->uri, s->artist, s->album,
	                      s->albumartist && s->albumartist[0] ? s->albumartist : s->artist, s->added);
}

static void play_mix(int picked, void *ctx)
{
	(void)ctx;
	char *uris[OPENSKY_MIX_CAP], origin[64];
	time_t now = time(NULL);
	struct tm tm = {0};
	struct opensky_mix *mix;
	FILE *db;
	int rc;

	if (!ui_theme_is_opensky() || picked < 0 || picked >= MIX_COUNT)
		return;
	if (!app.mpd.connected) {
		ui_toast(tr("Music service not running"));
		return;
	}
	db = fopen(disc_data_path("mpd/database"), "r");
	if (!db) {
		ui_toast(tr("Local library index unavailable"));
		return;
	}
	mix = calloc(1, sizeof(*mix));
	if (!mix) {
		fclose(db);
		ui_toast(tr("Out of memory"));
		return;
	}
	localtime_r(&now, &tm);
	mix->kind = picked;
	mix->day = opensky_stats_day(&tm);
	rc = mpddb_read(db, offer_song, mix);
	fclose(db);
	if (rc < 0) {
		ui_toast(tr("Could not read local library"));
	} else if (!mix->count) {
		ui_toast(tr("No tracks for this mix yet"));
	} else {
		for (unsigned i = 0; i < mix->count; i++)
			uris[i] = mix->tracks[i].uri;
		snprintf(origin, sizeof(origin), "library:%s", labels[picked]);
		mpdc_set_order(set_get("play.order"));
		if (!mpdc_play_uris(uris, (int)mix->count, 0, origin))
			nav_push(&scr_np, NULL);
	}
	free(mix);
}

void opensky_smartmix_show(void)
{
	const char *items[MIX_COUNT];

	if (!ui_theme_is_opensky())
		return;
	for (unsigned i = 0; i < MIX_COUNT; i++)
		items[i] = tr(labels[i]);
	ui_menu(tr("Smart Mix"), items, MIX_COUNT, play_mix, NULL);
}
#endif
