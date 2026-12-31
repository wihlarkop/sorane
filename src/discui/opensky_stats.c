/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "opensky_stats.h"

#include <disc/fs.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PER_KIND (OPENSKY_STATS_CAP / 2)
#define ROW_BYTES 256

_Static_assert(sizeof(struct opensky_stats) < 16384, "stats ledger exceeds memory budget");
_Static_assert(OPENSKY_STATS_CAP * (2 * OPENSKY_STATS_NAME + 40) + ROW_BYTES < 16384,
               "stats TSV exceeds storage budget");

uint32_t opensky_stats_day(const struct tm *local)
{
	if (!local || local->tm_year < 124 || local->tm_year > 8099)
		return 0;
	unsigned y = (unsigned)(1900 + local->tm_year - 1);
	return y * 365 + y / 4 - y / 100 + y / 400 + local->tm_yday + 1;
}

static uint32_t month_id(const struct tm *local)
{
	return (uint32_t)local->tm_year * 12 + local->tm_mon;
}

static uint32_t week_id(uint32_t day, const struct tm *local)
{
	return day - (local->tm_wday + 6) % 7;
}

static uint32_t add_seconds(uint32_t value, uint32_t add)
{
	return value > UINT32_MAX - add ? UINT32_MAX : value + add;
}

static void clean_name(char out[OPENSKY_STATS_NAME], const char *name)
{
	size_t len = name ? strnlen(name, OPENSKY_STATS_NAME - 1) : 0;

	/* Do not leave a partial UTF-8 character when truncating a tag. */
	while (len && ((unsigned char)name[len] & 0xc0) == 0x80)
		len--;
	for (size_t i = 0; i < len; i++)
		out[i] = (unsigned char)name[i] < 32 ? ' ' : name[i];
	out[len] = 0;
}

static unsigned first_of(enum opensky_stats_kind kind)
{
	return kind == SKY_ARTIST ? 0 : PER_KIND;
}

static bool matches(const struct opensky_stats_entry *entry, const char *name, const char *artist)
{
	return entry->seconds && !strcmp(entry->name, name) && !strcmp(entry->album_artist, artist);
}

const struct opensky_stats_entry *opensky_stats_find(const struct opensky_stats *stats,
                                                    enum opensky_stats_kind kind,
                                                    const char *name, const char *album_artist)
{
	char key[OPENSKY_STATS_NAME], artist[OPENSKY_STATS_NAME];
	unsigned first = first_of(kind);

	clean_name(key, name);
	clean_name(artist, kind == SKY_ALBUM ? album_artist : NULL);
	if (key[0])
		for (unsigned i = first; i < first + PER_KIND; i++)
			if (matches(&stats->entries[i], key, artist))
				return &stats->entries[i];
	return NULL;
}

static struct opensky_stats_entry *insert_slot(struct opensky_stats *stats, unsigned first)
{
	struct opensky_stats_entry *lowest = &stats->entries[first];

	for (unsigned i = first + 1; i < first + PER_KIND; i++) {
		struct opensky_stats_entry *entry = &stats->entries[i];
		if (entry->seconds < lowest->seconds ||
		    (entry->seconds == lowest->seconds && entry->day < lowest->day))
			lowest = entry;
	}
	return lowest;
}

static void record_entry(struct opensky_stats *stats, enum opensky_stats_kind kind,
                         const char *name, const char *album_artist, uint32_t day,
                         unsigned seconds, bool night)
{
	char key[OPENSKY_STATS_NAME], artist[OPENSKY_STATS_NAME];
	unsigned first = first_of(kind);
	struct opensky_stats_entry *entry;

	clean_name(key, name);
	clean_name(artist, album_artist);
	if (!key[0])
		return;
	for (unsigned i = first; i < first + PER_KIND; i++)
		if (matches(&stats->entries[i], key, artist)) {
			entry = &stats->entries[i];
			goto update;
		}
	entry = insert_slot(stats, first);
	*entry = (struct opensky_stats_entry){0};
	strcpy(entry->name, key);
	strcpy(entry->album_artist, artist);
update:
	entry->seconds = add_seconds(entry->seconds, seconds);
	if (night)
		entry->night_seconds = add_seconds(entry->night_seconds, seconds);
	if (day > entry->day)
		entry->day = day;
}

void opensky_stats_record_tick(struct opensky_stats *stats, const struct tm *local,
                               const char *artist, const char *album, const char *album_artist,
                               unsigned seconds)
{
	uint32_t day = opensky_stats_day(local);
	bool night = false;

	if (!seconds)
		return;
	stats->total = add_seconds(stats->total, seconds);
	if (day) {
		uint32_t month = month_id(local), week = week_id(day, local);
		if (month > stats->month) {
			stats->month = month;
			stats->month_seconds = 0;
		}
		if (week > stats->week) {
			stats->week = week;
			stats->week_seconds = 0;
		}
		if (month == stats->month)
			stats->month_seconds = add_seconds(stats->month_seconds, seconds);
		if (week == stats->week)
			stats->week_seconds = add_seconds(stats->week_seconds, seconds);
		if (day > stats->day) {
			stats->streak = stats->day == day - 1 ? add_seconds(stats->streak, 1) : 1;
			stats->day = day;
		}
		night = local->tm_hour >= 22 || local->tm_hour < 5;
	}
	record_entry(stats, SKY_ARTIST, artist, NULL, day, seconds, night);
	record_entry(stats, SKY_ALBUM, album, album_artist, day, seconds, night);
}

struct opensky_stats_summary opensky_stats_summary(const struct opensky_stats *stats,
                                                   const struct tm *local)
{
	uint32_t day = opensky_stats_day(local);
	struct opensky_stats_summary summary = { .total = stats->total };

	if (day) {
		if (stats->month == month_id(local)) summary.month_seconds = stats->month_seconds;
		if (stats->week == week_id(day, local)) summary.week_seconds = stats->week_seconds;
		if (stats->day == day || stats->day == day - 1) summary.streak = stats->streak;
	}
	for (unsigned i = 0; i < OPENSKY_STATS_CAP; i++) {
		const struct opensky_stats_entry *e = &stats->entries[i];
		const struct opensky_stats_entry **best = i < PER_KIND ? &summary.artist : &summary.album;
		if (e->seconds && (!*best || e->seconds > (*best)->seconds))
			*best = e;
	}
	return summary;
}

static bool values(char **p, uint32_t *out, unsigned n, char last)
{
	for (unsigned i = 0; i < n; i++) {
		char *end;
		if (**p < '0' || **p > '9')
			return false;
		errno = 0;
		uintmax_t v = strtoumax(*p, &end, 10);
		if (errno || v > UINT32_MAX || *end != (i + 1 == n ? last : '\t'))
			return false;
		out[i] = (uint32_t)v;
		*p = end + 1;
	}
	return true;
}

bool opensky_stats_load(struct opensky_stats *stats, const char *path)
{
	unsigned counts[2] = {0};
	char row[ROW_BYTES], buffer[512], *p;
	uint32_t header[7], fields[4];
	FILE *f = fopen(path, "r");
	bool ok = false;

	memset(stats, 0, sizeof(*stats));
	if (!f)
		return false;
	setvbuf(f, buffer, _IOFBF, sizeof(buffer));
	if (!fgets(row, sizeof(row), f) || strncmp(row, "v1\t", 3))
		goto done;
	p = row + 3;
	if (!values(&p, header, 7, '\n') || *p)
		goto done;
	stats->total = header[0];
	stats->month_seconds = header[1];
	stats->week_seconds = header[2];
	stats->month = header[3];
	stats->week = header[4];
	stats->day = header[5];
	stats->streak = header[6];

	while (fgets(row, sizeof(row), f)) {
		char *sep, *newline;
		p = row;
		if (!values(&p, fields, 4, '\t') || fields[0] > 1 || !fields[1] ||
		    fields[2] > fields[1] || counts[fields[0]] >= PER_KIND ||
		    !(sep = strchr(p, '\t')) || sep == p || sep - p >= OPENSKY_STATS_NAME ||
		    !(newline = strchr(sep + 1, '\n')) || newline[1] ||
		    newline - sep > OPENSKY_STATS_NAME || strcspn(sep + 1, "\t\r\n") != (size_t)(newline - sep - 1))
			goto done;
		*sep = *newline = 0;
		struct opensky_stats_entry *entry = &stats->entries[first_of(fields[0]) + counts[fields[0]]++];
		entry->seconds = fields[1];
		entry->night_seconds = fields[2];
		entry->day = fields[3];
		clean_name(entry->name, p);
		clean_name(entry->album_artist, sep + 1);
	}
	ok = !ferror(f);
done:
	fclose(f);
	if (!ok)
		memset(stats, 0, sizeof(*stats));
	return ok;
}

bool opensky_stats_save(const struct opensky_stats *stats, const char *path)
{
	char tmp[512], buffer[512];
	FILE *f;
	bool ok;
	int n = snprintf(tmp, sizeof(tmp), "%s.new", path);

	if (n < 0 || (size_t)n >= sizeof(tmp) || !(f = fopen(tmp, "w")))
		return false;
	setvbuf(f, buffer, _IOFBF, sizeof(buffer));
	ok = fprintf(f, "v1\t%" PRIu32 "\t%" PRIu32 "\t%" PRIu32 "\t%" PRIu32 "\t%" PRIu32
	             "\t%" PRIu32 "\t%" PRIu32 "\n", stats->total, stats->month_seconds, stats->week_seconds,
	             stats->month, stats->week, stats->day, stats->streak) >= 0;
	for (unsigned i = 0; ok && i < OPENSKY_STATS_CAP; i++) {
		const struct opensky_stats_entry *e = &stats->entries[i];
		if (e->seconds)
			ok = fprintf(f, "%u\t%" PRIu32 "\t%" PRIu32 "\t%" PRIu32 "\t%s\t%s\n",
			             i < PER_KIND ? 0u : 1u, e->seconds, e->night_seconds, e->day,
			             e->name, e->album_artist) >= 0;
	}
	return disc_finish_atomic(f, tmp, path, ok);
}

#ifndef OPENSKY_V12_HOST_TEST
#include "lang.h"
#include "ui.h"
#include <disc/paths.h>

static struct opensky_stats current;
static bool dirty;
static int64_t last_sample, last_save;
static int last_song_id;
static unsigned remainder_ms;
static bool was_playing;

static void flush(void)
{
	if (dirty && opensky_stats_save(&current, disc_data_path("stats.tsv")))
		dirty = false;
}

static struct tm local_now(void)
{
	time_t now = time(NULL);
	struct tm tm = {0};

	localtime_r(&now, &tm);
	return tm;
}

static void stats_event(uint32_t evs, void *ctx)
{
	(void)evs;
	(void)ctx;
	int64_t now = mono_ms(), gap = now - last_sample;
	bool enabled = ui_theme_is_opensky();
	bool playing = enabled && app.mpd.connected && app.mpd.state == PS_PLAY && app.mpd.cur.uri[0];
	const struct song *s = &app.mpd.cur;

	if (playing && was_playing && last_song_id == app.mpd.song_id && gap > 0 && gap <= 3000) {
		remainder_ms += (unsigned)gap;
		if (remainder_ms >= 1000) {
			struct tm tm = local_now();
			opensky_stats_record_tick(&current, &tm, s->artist, s->album,
			                          s->albumartist[0] ? s->albumartist : s->artist, remainder_ms / 1000);
			remainder_ms %= 1000;
			dirty = true;
		}
	} else {
		remainder_ms = 0;
	}
	if (dirty && (now - last_save >= 60000 || (was_playing && !playing) || app.sys.shutting_down)) {
		last_save = now;
		flush();
	}
	was_playing = playing;
	last_song_id = app.mpd.song_id;
	last_sample = now;
}

void opensky_stats_init(void)
{
	static bool initialized;

	if (!ui_theme_is_opensky() || initialized)
		return;
	initialized = true;
	last_save = mono_ms();
	opensky_stats_load(&current, disc_data_path("stats.tsv"));
	app_listen(lv_layer_top(), EV_SECOND | EV_STATUS | EV_SONG | EV_SYS, stats_event, NULL);
	atexit(flush);
}

const struct opensky_stats *opensky_stats_current(void)
{
	return &current;
}

static void close_stats(lv_event_t *e)
{
	(void)e;
	ui_modal_close();
}

static void stat_label(lv_obj_t *card, const lv_font_t *font, const char *text, int y)
{
	lv_obj_t *label = ui_label(card, font, text);

	lv_obj_set_width(label, 222);
	lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_style_text_color(label, ui_color_text(), 0);
	lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_align(label, LV_ALIGN_TOP_MID, 0, y);
}

static void stat_time(lv_obj_t *card, const char *label, uint32_t seconds, int y)
{
	char text[96];

	if (seconds < 3600)
		snprintf(text, sizeof(text), "%s  %" PRIu32 " m %02" PRIu32 " s", label, seconds / 60, seconds % 60);
	else
		snprintf(text, sizeof(text), "%s  %" PRIu32 " h %02" PRIu32 " m", label,
		         seconds / 3600, (seconds / 60) % 60);
	stat_label(card, app.font.s, text, y);
}

void opensky_stats_show(void)
{
	struct tm tm = local_now();
	char text[160];
	lv_obj_t *root, *card, *close;
	struct opensky_stats_summary summary;

	if (!ui_theme_is_opensky())
		return;
	summary = opensky_stats_summary(&current, &tm);
	root = ui_modal(NULL, NULL);
	card = lv_obj_create(root);
	lv_obj_set_size(card, 252, 272);
	lv_obj_center(card);
	lv_obj_set_scrollable(card, false);
	discui_opensky_style_glass_card(card, 24);
	lv_obj_set_style_pad_all(card, 0, 0);
	stat_label(card, app.font.m, tr("Listening Stats"), 16);
	stat_time(card, tr("All time"), summary.total, 54);
	stat_time(card, tr("This month"), summary.month_seconds, 78);
	stat_time(card, tr("This week"), summary.week_seconds, 102);
	snprintf(text, sizeof(text), tr("Streak  %" PRIu32 " days"), summary.streak);
	stat_label(card, app.font.s, text, 126);
	snprintf(text, sizeof(text), "%s  %s", tr("Top artist"), summary.artist ? summary.artist->name : "—");
	stat_label(card, app.font.s, text, 158);
	snprintf(text, sizeof(text), "%s  %s", tr("Top album"), summary.album ? summary.album->name : "—");
	stat_label(card, app.font.s, text, 182);
	close = ui_round_button(card, LV_SYMBOL_CLOSE, 36, close_stats, NULL);
	lv_obj_align(close, LV_ALIGN_BOTTOM_MID, 0, -12);
}
#endif
