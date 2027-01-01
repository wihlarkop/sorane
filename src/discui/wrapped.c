/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Offline "Sorane Wrapped" listening recap aggregator and JSON/SVG exporter.
 *
 * Pure ISO C11 / POSIX: zero LVGL dependencies, strictly bounded buffers
 * and Space-Saving top-N tables suited to 117.5 MiB RAM with no swap.
 */
#include "wrapped.h"

#include <ctype.h>
#include <dirent.h>
#include <disc/cardio.h>
#include <disc/paths.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#define WRAPPED_TABLE_CAP    256u
#define WRAPPED_LINE_MAX     2048u
#define WRAPPED_DAY_BITS     32768u /* 2024-01-01 .. 2113-09-14 (4 KiB bitset) */
#define WRAPPED_MAX_ROW_SEC  (86400UL * 7UL)
#define WRAPPED_IO_BUF       (16u << 10)
#define WRAPPED_MIN_YEAR     2024
#define WRAPPED_MAX_YEAR     2112

struct agg_slot {
	bool used;
	char name[WRAPPED_NAME_MAX];
	char sub[WRAPPED_SUB_MAX];
	uint32_t est_plays;
	uint32_t real_plays;
	uint64_t seconds;
};

struct agg_table {
	struct agg_slot slots[WRAPPED_TABLE_CAP];
	size_t count;
};

struct wrapped_workspace {
	struct agg_table artists;
	struct agg_table albums;
	struct agg_table tracks;
	uint8_t day_bits[WRAPPED_DAY_BITS / 8u];
	char line[WRAPPED_LINE_MAX];
};

static void copy_utf8_trunc(char *dst, size_t cap, const char *src)
{
	size_t i = 0;

	if (!dst || cap == 0)
		return;
	if (!src) {
		dst[0] = '\0';
		return;
	}
	while (src[i] != '\0' && i + 1u < cap) {
		dst[i] = src[i];
		i++;
	}
	if (src[i] != '\0' && ((unsigned char)src[i] & 0xC0u) == 0x80u) {
		while (i > 0 && ((unsigned char)dst[i - 1u] & 0xC0u) == 0x80u)
			i--;
		if (i > 0)
			i--;
	}
	dst[i] = '\0';
}

/* Howard Hinnant's civil-from-epoch day count, pure integer arithmetic. */
static int64_t days_from_civil(int y, int m, int d)
{
	y -= (m <= 2);
	int era = (y >= 0 ? y : y - 399) / 400;
	unsigned yoe = (unsigned)(y - era * 400);
	unsigned doy = (153u * (unsigned)(m + (m > 2 ? -3 : 9)) + 2u) / 5u + (unsigned)d - 1u;
	unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
	return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

static bool parse_month_filename(const char *name, int *year_out, int *mon_out)
{
	int y, m;

	if (!name || strlen(name) != 11u)
		return false;
	if (!isdigit((unsigned char)name[0]) || !isdigit((unsigned char)name[1]) ||
	    !isdigit((unsigned char)name[2]) || !isdigit((unsigned char)name[3]) ||
	    name[4] != '-' ||
	    !isdigit((unsigned char)name[5]) || !isdigit((unsigned char)name[6]) ||
	    strcmp(name + 7, ".tsv") != 0)
		return false;
	y = (name[0] - '0') * 1000 + (name[1] - '0') * 100 +
	    (name[2] - '0') * 10 + (name[3] - '0');
	m = (name[5] - '0') * 10 + (name[6] - '0');
	if (y < WRAPPED_MIN_YEAR || y > WRAPPED_MAX_YEAR || m < 1 || m > 12)
		return false;
	*year_out = y;
	*mon_out = m;
	return true;
}

static bool file_matches_period(int fy, int fm, enum wrapped_period period,
				const struct tm *now_tm)
{
	int ny = now_tm->tm_year + 1900;
	int nm = now_tm->tm_mon + 1;

	if (period == WRAPPED_ALL)
		return true;
	if (period == WRAPPED_YEAR)
		return fy == ny;
	/* WRAPPED_MONTH: include adjacent month for TZ boundary safety; rows are still exact-filtered. */
	if (fy == ny && fm == nm)
		return true;
	if (nm == 1 && fy == ny - 1 && fm == 12)
		return true;
	if (nm > 1 && fy == ny && fm == nm - 1)
		return true;
	if (nm == 12 && fy == ny + 1 && fm == 1)
		return true;
	if (nm < 12 && fy == ny && fm == nm + 1)
		return true;
	return false;
}

static void agg_add(struct agg_table *t, const char *name, const char *sub,
		    uint64_t seconds)
{
	char norm_name[WRAPPED_NAME_MAX];
	char norm_sub[WRAPPED_SUB_MAX];
	size_t min_idx = 0;

	if (!name || !name[0])
		return;
	copy_utf8_trunc(norm_name, sizeof(norm_name), name);
	copy_utf8_trunc(norm_sub, sizeof(norm_sub), sub ? sub : "");
	if (!norm_name[0])
		return;

	for (size_t i = 0; i < t->count; i++) {
		if (!strcmp(t->slots[i].name, norm_name) &&
		    !strcmp(t->slots[i].sub, norm_sub)) {
			t->slots[i].est_plays++;
			t->slots[i].real_plays++;
			t->slots[i].seconds += seconds;
			return;
		}
	}

	if (t->count < WRAPPED_TABLE_CAP) {
		struct agg_slot *s = &t->slots[t->count++];
		s->used = true;
		memcpy(s->name, norm_name, sizeof(s->name));
		memcpy(s->sub, norm_sub, sizeof(s->sub));
		s->est_plays = 1u;
		s->real_plays = 1u;
		s->seconds = seconds;
		return;
	}

	/* Bounded Space-Saving replacement of lowest-weight slot. */
	for (size_t i = 1; i < WRAPPED_TABLE_CAP; i++) {
		if (t->slots[i].est_plays < t->slots[min_idx].est_plays ||
		    (t->slots[i].est_plays == t->slots[min_idx].est_plays &&
		     t->slots[i].seconds < t->slots[min_idx].seconds))
			min_idx = i;
	}
	{
		struct agg_slot *s = &t->slots[min_idx];
		memcpy(s->name, norm_name, sizeof(s->name));
		memcpy(s->sub, norm_sub, sizeof(s->sub));
		s->est_plays += 1u;
		s->real_plays = 1u;
		s->seconds = seconds;
	}
}

static int cmp_agg_slot(const void *a, const void *b)
{
	const struct agg_slot *x = (const struct agg_slot *)a;
	const struct agg_slot *y = (const struct agg_slot *)b;
	int c;

	if (x->real_plays != y->real_plays)
		return x->real_plays > y->real_plays ? -1 : 1;
	if (x->seconds != y->seconds)
		return x->seconds > y->seconds ? -1 : 1;
	c = strcmp(x->name, y->name);
	if (c != 0)
		return c;
	return strcmp(x->sub, y->sub);
}

static int extract_top(struct agg_table *t, struct wrapped_item *out)
{
	int n;

	if (t->count > 1u)
		qsort(t->slots, t->count, sizeof(t->slots[0]), cmp_agg_slot);
	n = (int)(t->count < WRAPPED_TOP_MAX ? t->count : WRAPPED_TOP_MAX);
	for (int i = 0; i < n; i++) {
		copy_utf8_trunc(out[i].name, sizeof(out[i].name), t->slots[i].name);
		copy_utf8_trunc(out[i].sub, sizeof(out[i].sub), t->slots[i].sub);
		out[i].plays = t->slots[i].real_plays;
		out[i].seconds = t->slots[i].seconds;
	}
	return n;
}

static void fallback_title_from_uri(const char *uri, char *out, size_t cap)
{
	const char *base, *dot;
	size_t len;

	if (!out || cap == 0)
		return;
	out[0] = '\0';
	if (!uri || !uri[0])
		return;
	base = strrchr(uri, '/');
	base = base ? base + 1 : uri;
	if (!base[0])
		return;
	dot = strrchr(base, '.');
	len = (dot && dot > base) ? (size_t)(dot - base) : strlen(base);
	if (len >= cap)
		len = cap - 1u;
	memcpy(out, base, len);
	out[len] = '\0';
	copy_utf8_trunc(out, cap, out);
}

static bool parse_i64(const char *s, long long *out)
{
	char *end = NULL;
	long long v;

	if (!s || !s[0])
		return false;
	errno = 0;
	v = strtoll(s, &end, 10);
	if (errno != 0 || !end || *end != '\0')
		return false;
	*out = v;
	return true;
}

static bool parse_u64(const char *s, unsigned long *out)
{
	char *end = NULL;
	unsigned long v;

	if (!s || !s[0] || s[0] == '-')
		return false;
	errno = 0;
	v = strtoul(s, &end, 10);
	if (errno != 0 || !end || *end != '\0')
		return false;
	*out = v;
	return true;
}

static void stream_tsv_file(const char *path, enum wrapped_period period,
			    const struct tm *now_tm, int64_t base_day,
			    struct wrapped_workspace *ws,
			    struct wrapped_summary *out)
{
	FILE *f = fopen(path, "r");

	if (!f)
		return;
	out->files_read++;
	while (fgets(ws->line, sizeof(ws->line), f)) {
		size_t len = strlen(ws->line);
		bool has_nl = (len > 0u && ws->line[len - 1u] == '\n');
		char *cols[7];
		char *p;
		int ncol = 0;
		long long started_ll = 0, counted_ll = 0;
		unsigned long sec_ul = 0;
		time_t started_t;
		struct tm row_tm;
		int ry;
		int64_t day_idx;

		if (!has_nl && !feof(f)) {
			int ch;
			while ((ch = fgetc(f)) != '\n' && ch != EOF)
				;
			out->lines_skipped++;
			continue;
		}
		while (len > 0u && (ws->line[len - 1u] == '\n' || ws->line[len - 1u] == '\r'))
			ws->line[--len] = '\0';
		if (len == 0u || ws->line[0] == '#')
			continue;

		p = ws->line;
		cols[ncol++] = p;
		while (ncol < 7 && (p = strchr(p, '\t'))) {
			*p++ = '\0';
			cols[ncol++] = p;
		}
		if (ncol < 7) {
			out->lines_skipped++;
			continue;
		}
		if ((p = strchr(cols[6], '\t')))
			*p = '\0';

		if (!parse_i64(cols[0], &started_ll) || started_ll <= 0 ||
		    !parse_u64(cols[1], &sec_ul) || sec_ul == 0 || sec_ul > WRAPPED_MAX_ROW_SEC ||
		    !parse_i64(cols[2], &counted_ll) || (counted_ll != 0 && counted_ll != 1)) {
			out->lines_skipped++;
			continue;
		}
		started_t = (time_t)started_ll;
		if (!localtime_r(&started_t, &row_tm)) {
			out->lines_skipped++;
			continue;
		}
		ry = row_tm.tm_year + 1900;
		if (ry < WRAPPED_MIN_YEAR || ry > WRAPPED_MAX_YEAR) {
			out->lines_skipped++;
			continue;
		}

		if (period == WRAPPED_MONTH &&
		    (row_tm.tm_year != now_tm->tm_year || row_tm.tm_mon != now_tm->tm_mon))
			continue;
		if (period == WRAPPED_YEAR && row_tm.tm_year != now_tm->tm_year)
			continue;

		out->lines_valid++;
		out->total_seconds += (uint64_t)sec_ul;
		if (row_tm.tm_hour >= 0 && row_tm.tm_hour < 24)
			out->hour_seconds[row_tm.tm_hour] += (uint64_t)sec_ul;

		if (counted_ll != 0 || sec_ul >= 30u) {
			day_idx = days_from_civil(ry, row_tm.tm_mon + 1, row_tm.tm_mday) - base_day;
			if (day_idx >= 0 && (uint64_t)day_idx < WRAPPED_DAY_BITS)
				ws->day_bits[(size_t)day_idx >> 3] |= (uint8_t)(1u << ((size_t)day_idx & 7u));
		}

		if (counted_ll != 0) {
			char title_buf[WRAPPED_NAME_MAX];
			const char *title = cols[6];

			out->total_plays++;
			if (!title[0]) {
				fallback_title_from_uri(cols[3], title_buf, sizeof(title_buf));
				title = title_buf;
			}
			if (cols[4][0])
				agg_add(&ws->artists, cols[4], "", (uint64_t)sec_ul);
			if (cols[5][0])
				agg_add(&ws->albums, cols[5], cols[4], (uint64_t)sec_ul);
			if (title[0])
				agg_add(&ws->tracks, title, cols[4], (uint64_t)sec_ul);
		}
	}
	fclose(f);
}

static uint32_t compute_longest_streak(const uint8_t *bits, size_t nbytes)
{
	uint32_t cur = 0, best = 0;

	for (size_t i = 0; i < nbytes; i++) {
		uint8_t b = bits[i];

		if (b == 0u) {
			cur = 0;
			continue;
		}
		if (b == 0xFFu) {
			cur += 8u;
			if (cur > best)
				best = cur;
			continue;
		}
		for (int bit = 0; bit < 8; bit++) {
			if (b & (1u << bit)) {
				cur++;
				if (cur > best)
					best = cur;
			} else {
				cur = 0;
			}
		}
	}
	return best;
}

static void pick_archetype(struct wrapped_summary *s)
{
	uint64_t night_sec = 0, early_sec = 0;

	if (!s->has_data || s->total_seconds == 0) {
		copy_utf8_trunc(s->archetype, sizeof(s->archetype), "Fresh Listener");
		copy_utf8_trunc(s->archetype_desc, sizeof(s->archetype_desc),
				"Play tracks to discover your vibe");
		return;
	}

	for (int h = 0; h < 24; h++) {
		if (h >= 22 || h <= 4)
			night_sec += s->hour_seconds[h];
		else if (h >= 5 && h <= 9)
			early_sec += s->hour_seconds[h];
	}

	if (night_sec * 100ULL >= s->total_seconds * 40ULL ||
	    (s->has_busiest_hour && (s->busiest_hour >= 22 || s->busiest_hour <= 4) &&
	     night_sec * 100ULL >= s->total_seconds * 30ULL)) {
		copy_utf8_trunc(s->archetype, sizeof(s->archetype), "Night Owl");
		copy_utf8_trunc(s->archetype_desc, sizeof(s->archetype_desc),
				"Most active late at night");
		return;
	}

	if (early_sec * 100ULL >= s->total_seconds * 40ULL ||
	    (s->has_busiest_hour && s->busiest_hour >= 5 && s->busiest_hour <= 9 &&
	     early_sec * 100ULL >= s->total_seconds * 30ULL)) {
		copy_utf8_trunc(s->archetype, sizeof(s->archetype), "Early Bird");
		copy_utf8_trunc(s->archetype_desc, sizeof(s->archetype_desc),
				"Up early with the music");
		return;
	}

	if (s->total_plays >= 10u && s->n_albums > 0 &&
	    s->top_albums[0].plays >= 6u &&
	    (uint64_t)s->top_albums[0].plays * 100ULL >= (uint64_t)s->total_plays * 35ULL) {
		copy_utf8_trunc(s->archetype, sizeof(s->archetype), "Album Purist");
		copy_utf8_trunc(s->archetype_desc, sizeof(s->archetype_desc),
				"Loves full album journeys");
		return;
	}

	if (s->total_plays >= 10u && s->n_artists > 0 &&
	    (uint64_t)s->top_artists[0].plays * 100ULL >= (uint64_t)s->total_plays * 40ULL) {
		copy_utf8_trunc(s->archetype, sizeof(s->archetype), "Loyal Fan");
		copy_utf8_trunc(s->archetype_desc, sizeof(s->archetype_desc),
				"Dedicated to favorite artists");
		return;
	}

	if (s->longest_streak_days >= 5u || s->total_seconds >= 36000ULL ||
	    (s->total_plays >= 5u && s->total_seconds / s->total_plays >= 300ULL)) {
		copy_utf8_trunc(s->archetype, sizeof(s->archetype), "Deep Diver");
		copy_utf8_trunc(s->archetype_desc, sizeof(s->archetype_desc),
				"Long sessions and steady streaks");
		return;
	}

	copy_utf8_trunc(s->archetype, sizeof(s->archetype), "Explorer");
	copy_utf8_trunc(s->archetype_desc, sizeof(s->archetype_desc),
			"Wide taste across artists");
}

static void init_period_labels(enum wrapped_period period, const struct tm *now_tm,
			       bool clock_ok, struct wrapped_summary *out)
{
	static const char *const months[12] = {
		"Jan", "Feb", "Mar", "Apr", "May", "Jun",
		"Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
	};

	if (period == WRAPPED_ALL) {
		copy_utf8_trunc(out->period_label, sizeof(out->period_label), "All Time");
		copy_utf8_trunc(out->file_stem, sizeof(out->file_stem), "wrapped-all-time");
		return;
	}
	if (!clock_ok) {
		copy_utf8_trunc(out->period_label, sizeof(out->period_label),
				period == WRAPPED_MONTH ? "This Month" : "This Year");
		copy_utf8_trunc(out->file_stem, sizeof(out->file_stem),
				period == WRAPPED_MONTH ? "wrapped-month" : "wrapped-year");
		return;
	}
	if (period == WRAPPED_MONTH) {
		int m = (now_tm->tm_mon >= 0 && now_tm->tm_mon < 12) ? now_tm->tm_mon : 0;
		snprintf(out->period_label, sizeof(out->period_label), "%s %d",
			 months[m], now_tm->tm_year + 1900);
		snprintf(out->file_stem, sizeof(out->file_stem), "wrapped-%04d-%02d",
			 now_tm->tm_year + 1900, m + 1);
	} else {
		snprintf(out->period_label, sizeof(out->period_label), "%d",
			 now_tm->tm_year + 1900);
		snprintf(out->file_stem, sizeof(out->file_stem), "wrapped-%04d",
			 now_tm->tm_year + 1900);
	}
}

void wrapped_aggregate_dir(const char *listening_dir, enum wrapped_period period,
			   time_t now, struct wrapped_summary *out)
{
	struct tm now_tm;
	bool clock_ok;
	DIR *dp;
	struct dirent *de;
	struct wrapped_workspace *ws;
	int64_t base_day;
	uint64_t best_hour_sec = 0;

	if (!out)
		return;
	memset(out, 0, sizeof(*out));
	if (period < WRAPPED_MONTH || period > WRAPPED_ALL)
		period = WRAPPED_ALL;
	out->period = period;

	if (now == 0)
		now = time(NULL);
	clock_ok = (now > 0 && localtime_r(&now, &now_tm) != NULL &&
		    now_tm.tm_year + 1900 >= WRAPPED_MIN_YEAR);
	init_period_labels(period, &now_tm, clock_ok, out);

	if (period != WRAPPED_ALL && !clock_ok) {
		out->clock_unset = true;
		out->status = SOR_UNAVAILABLE;
		out->err_code = SOR_ERR_UNSUPPORTED_MODE;
		pick_archetype(out);
		return;
	}

	if (!listening_dir || !listening_dir[0]) {
		out->status = SOR_DONE;
		out->err_code = SOR_ERR_NONE;
		pick_archetype(out);
		return;
	}

	dp = opendir(listening_dir);
	if (!dp) {
		out->status = (errno == ENOENT || errno == ENOTDIR) ? SOR_DONE : SOR_FAILED;
		out->err_code = (out->status == SOR_DONE) ? SOR_ERR_NONE : SOR_ERR_IO;
		pick_archetype(out);
		return;
	}

	ws = (struct wrapped_workspace *)calloc(1, sizeof(*ws));
	if (!ws) {
		closedir(dp);
		out->status = SOR_FAILED;
		out->err_code = SOR_ERR_NO_MEMORY;
		pick_archetype(out);
		return;
	}

	base_day = days_from_civil(WRAPPED_MIN_YEAR, 1, 1);
	while ((de = readdir(dp)) != NULL) {
		int fy = 0, fm = 0;
		char path[1024];
		int n;

		if (!parse_month_filename(de->d_name, &fy, &fm))
			continue;
		if (!file_matches_period(fy, fm, period, &now_tm))
			continue;
		n = snprintf(path, sizeof(path), "%s/%s", listening_dir, de->d_name);
		if (n < 0 || (size_t)n >= sizeof(path))
			continue;
		stream_tsv_file(path, period, &now_tm, base_day, ws, out);
	}
	closedir(dp);

	out->has_data = (out->total_plays > 0u || out->total_seconds > 0ULL);
	out->longest_streak_days = compute_longest_streak(ws->day_bits, sizeof(ws->day_bits));
	for (int h = 0; h < 24; h++) {
		if (out->hour_seconds[h] > best_hour_sec) {
			best_hour_sec = out->hour_seconds[h];
			out->busiest_hour = (uint8_t)h;
			out->has_busiest_hour = true;
		}
	}
	out->n_artists = extract_top(&ws->artists, out->top_artists);
	out->n_albums = extract_top(&ws->albums, out->top_albums);
	out->n_tracks = extract_top(&ws->tracks, out->top_tracks);
	free(ws);

	pick_archetype(out);
	out->status = SOR_DONE;
	out->err_code = SOR_ERR_NONE;
}

void wrapped_aggregate(enum wrapped_period period, time_t now,
		       struct wrapped_summary *out)
{
	char dir[1024];
	int n;

	n = snprintf(dir, sizeof(dir), "%s/.discfw/listening", disc_music_root());
	if (n < 0 || (size_t)n >= sizeof(dir)) {
		wrapped_aggregate_dir(NULL, period, now, out);
		return;
	}
	wrapped_aggregate_dir(dir, period, now, out);
}

const char *wrapped_fmt_duration(uint64_t seconds, char *buf, size_t len)
{
	uint64_t mins = seconds / 60ULL;
	uint64_t hours = mins / 60ULL;

	if (!buf || len == 0)
		return "";
	if (hours > 0)
		snprintf(buf, len, "%lluh %llum",
			 (unsigned long long)hours, (unsigned long long)(mins % 60ULL));
	else if (mins > 0)
		snprintf(buf, len, "%llum", (unsigned long long)mins);
	else
		snprintf(buf, len, "%llus", (unsigned long long)seconds);
	return buf;
}

struct str_writer {
	char *buf;
	size_t cap;
	size_t pos;
	bool overflow;
};

static void sw_putc(struct str_writer *w, char ch)
{
	if (w->buf && w->cap > 0u && w->pos + 1u < w->cap)
		w->buf[w->pos] = ch;
	if (w->pos == SIZE_MAX)
		w->overflow = true;
	else
		w->pos++;
}

static void sw_puts(struct str_writer *w, const char *s)
{
	if (!s)
		return;
	while (*s)
		sw_putc(w, *s++);
}

static void sw_printf(struct str_writer *w, const char *fmt, ...)
	__attribute__((format(printf, 2, 3)));

static void sw_printf(struct str_writer *w, const char *fmt, ...)
{
	char tmp[512];
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
	va_end(ap);
	if (n <= 0)
		return;
	if ((size_t)n < sizeof(tmp)) {
		sw_puts(w, tmp);
		return;
	}
	char *dyn = (char *)malloc((size_t)n + 1u);
	if (!dyn) {
		w->overflow = true;
		return;
	}
	va_start(ap, fmt);
	vsnprintf(dyn, (size_t)n + 1u, fmt, ap);
	va_end(ap);
	sw_puts(w, dyn);
	free(dyn);
}

static size_t sw_finish(struct str_writer *w)
{
	if (w->buf && w->cap > 0u) {
		size_t end = w->pos < w->cap ? w->pos : w->cap - 1u;
		w->buf[end] = '\0';
	}
	return w->pos;
}

size_t wrapped_escape_json(const char *src, char *dst, size_t cap)
{
	struct str_writer w = { .buf = dst, .cap = cap, .pos = 0, .overflow = false };
	const unsigned char *p = (const unsigned char *)(src ? src : "");
	static const char hex[] = "0123456789abcdef";

	for (; *p != '\0'; p++) {
		unsigned char c = *p;
		switch (c) {
		case '"':  sw_puts(&w, "\\\""); break;
		case '\\': sw_puts(&w, "\\\\"); break;
		case '\b': sw_puts(&w, "\\b"); break;
		case '\f': sw_puts(&w, "\\f"); break;
		case '\n': sw_puts(&w, "\\n"); break;
		case '\r': sw_puts(&w, "\\r"); break;
		case '\t': sw_puts(&w, "\\t"); break;
		default:
			if (c < 0x20u || c == 0x7Fu) {
				sw_puts(&w, "\\u00");
				sw_putc(&w, hex[(c >> 4) & 0x0Fu]);
				sw_putc(&w, hex[c & 0x0Fu]);
			} else {
				sw_putc(&w, (char)c);
			}
			break;
		}
	}
	return sw_finish(&w);
}

size_t wrapped_escape_xml(const char *src, char *dst, size_t cap)
{
	struct str_writer w = { .buf = dst, .cap = cap, .pos = 0, .overflow = false };
	const unsigned char *p = (const unsigned char *)(src ? src : "");

	for (; *p != '\0'; p++) {
		unsigned char c = *p;
		if (c == '\t' || c == '\n' || c == '\r') {
			sw_putc(&w, ' ');
			continue;
		}
		if (c < 0x20u || c == 0x7Fu)
			continue;
		switch (c) {
		case '&':  sw_puts(&w, "&amp;"); break;
		case '<':  sw_puts(&w, "&lt;"); break;
		case '>':  sw_puts(&w, "&gt;"); break;
		case '"':  sw_puts(&w, "&quot;"); break;
		case '\'': sw_puts(&w, "&apos;"); break;
		default:   sw_putc(&w, (char)c); break;
		}
	}
	return sw_finish(&w);
}

static void sw_json_str(struct str_writer *w, const char *s)
{
	char esc[WRAPPED_NAME_MAX * 6u + 8u];

	wrapped_escape_json(s, esc, sizeof(esc));
	sw_putc(w, '"');
	sw_puts(w, esc);
	sw_putc(w, '"');
}

static void sw_xml_trunc_esc(struct str_writer *w, const char *s, size_t max_bytes)
{
	char trunc[WRAPPED_NAME_MAX];
	char esc[WRAPPED_NAME_MAX * 6u + 8u];
	size_t cap = max_bytes + 1u;

	if (cap > sizeof(trunc))
		cap = sizeof(trunc);
	copy_utf8_trunc(trunc, cap, s ? s : "");
	wrapped_escape_xml(trunc, esc, sizeof(esc));
	sw_puts(w, esc);
}

static const char *period_token(enum wrapped_period p)
{
	switch (p) {
	case WRAPPED_MONTH: return "month";
	case WRAPPED_YEAR:  return "year";
	default:            return "all";
	}
}

int wrapped_format_json(const struct wrapped_summary *s, char *buf, size_t len)
{
	struct str_writer w = { .buf = buf, .cap = len, .pos = 0, .overflow = false };

	if (!s || (!buf && len > 0u))
		return -1;

	sw_puts(&w, "{\n");
	sw_puts(&w, "  \"version\": 1,\n");
	sw_puts(&w, "  \"generator\": \"sorane-wrapped\",\n");
	sw_puts(&w, "  \"period\": ");
	sw_json_str(&w, period_token(s->period));
	sw_puts(&w, ",\n");
	sw_puts(&w, "  \"period_label\": ");
	sw_json_str(&w, s->period_label);
	sw_puts(&w, ",\n");
	sw_printf(&w, "  \"total_seconds\": %llu,\n", (unsigned long long)s->total_seconds);
	sw_printf(&w, "  \"total_plays\": %u,\n", s->total_plays);
	sw_printf(&w, "  \"longest_streak_days\": %u,\n", s->longest_streak_days);
	if (s->has_busiest_hour)
		sw_printf(&w, "  \"busiest_hour\": %u,\n", (unsigned)s->busiest_hour);
	else
		sw_puts(&w, "  \"busiest_hour\": null,\n");
	sw_puts(&w, "  \"archetype\": ");
	sw_json_str(&w, s->archetype);
	sw_puts(&w, ",\n");
	sw_puts(&w, "  \"archetype_desc\": ");
	sw_json_str(&w, s->archetype_desc);
	sw_puts(&w, ",\n");

	sw_puts(&w, "  \"top_artists\": [");
	for (int i = 0; i < s->n_artists && i < WRAPPED_TOP_MAX; i++) {
		sw_puts(&w, i ? ",\n    {" : "\n    {");
		sw_puts(&w, "\"name\": ");
		sw_json_str(&w, s->top_artists[i].name);
		sw_printf(&w, ", \"plays\": %u, \"seconds\": %llu}",
			  s->top_artists[i].plays,
			  (unsigned long long)s->top_artists[i].seconds);
	}
	sw_puts(&w, s->n_artists > 0 ? "\n  ],\n" : "],\n");

	sw_puts(&w, "  \"top_albums\": [");
	for (int i = 0; i < s->n_albums && i < WRAPPED_TOP_MAX; i++) {
		sw_puts(&w, i ? ",\n    {" : "\n    {");
		sw_puts(&w, "\"name\": ");
		sw_json_str(&w, s->top_albums[i].name);
		sw_puts(&w, ", \"artist\": ");
		sw_json_str(&w, s->top_albums[i].sub);
		sw_printf(&w, ", \"plays\": %u, \"seconds\": %llu}",
			  s->top_albums[i].plays,
			  (unsigned long long)s->top_albums[i].seconds);
	}
	sw_puts(&w, s->n_albums > 0 ? "\n  ],\n" : "],\n");

	sw_puts(&w, "  \"top_tracks\": [");
	for (int i = 0; i < s->n_tracks && i < WRAPPED_TOP_MAX; i++) {
		sw_puts(&w, i ? ",\n    {" : "\n    {");
		sw_puts(&w, "\"title\": ");
		sw_json_str(&w, s->top_tracks[i].name);
		sw_puts(&w, ", \"artist\": ");
		sw_json_str(&w, s->top_tracks[i].sub);
		sw_printf(&w, ", \"plays\": %u, \"seconds\": %llu}",
			  s->top_tracks[i].plays,
			  (unsigned long long)s->top_tracks[i].seconds);
	}
	sw_puts(&w, s->n_tracks > 0 ? "\n  ]\n" : "]\n");
	sw_puts(&w, "}\n");

	sw_finish(&w);
	if (w.overflow || w.pos > (size_t)INT_MAX)
		return -1;
	return (int)w.pos;
}

int wrapped_format_svg(const struct wrapped_summary *s, char *buf, size_t len)
{
	struct str_writer w = { .buf = buf, .cap = len, .pos = 0, .overflow = false };
	char dur[32], peak[16];
	uint32_t max_art_plays = 1u;

	if (!s || (!buf && len > 0u))
		return -1;

	wrapped_fmt_duration(s->total_seconds, dur, sizeof(dur));
	if (s->has_busiest_hour)
		snprintf(peak, sizeof(peak), "%02u:00", (unsigned)s->busiest_hour);
	else
		snprintf(peak, sizeof(peak), "--");
	if (s->n_artists > 0 && s->top_artists[0].plays > 0u)
		max_art_plays = s->top_artists[0].plays;

	sw_puts(&w,
		"<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 600 600\" width=\"600\" height=\"600\">\n"
		"  <defs>\n"
		"    <linearGradient id=\"sky\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">\n"
		"      <stop offset=\"0%\" stop-color=\"#0C1F38\"/>\n"
		"      <stop offset=\"55%\" stop-color=\"#1A3E63\"/>\n"
		"      <stop offset=\"100%\" stop-color=\"#295D85\"/>\n"
		"    </linearGradient>\n"
		"    <linearGradient id=\"accent\" x1=\"0\" y1=\"0\" x2=\"1\" y2=\"0\">\n"
		"      <stop offset=\"0%\" stop-color=\"#51CEE3\"/>\n"
		"      <stop offset=\"100%\" stop-color=\"#90EBF7\"/>\n"
		"    </linearGradient>\n"
		"  </defs>\n"
		"  <rect width=\"600\" height=\"600\" fill=\"url(#sky)\"/>\n"
		"  <circle cx=\"510\" cy=\"80\" r=\"140\" fill=\"#51CEE3\" fill-opacity=\"0.08\"/>\n"
		"  <circle cx=\"300\" cy=\"300\" r=\"278\" fill=\"none\" stroke=\"#8AD8FA\" stroke-opacity=\"0.14\" stroke-width=\"1.5\"/>\n"
		"  <g font-family=\"-apple-system,BlinkMacSystemFont,Segoe UI,Roboto,sans-serif\">\n");

	/* Header + Archetype pill */
	sw_puts(&w, "    <text x=\"32\" y=\"48\" fill=\"#7EE2F5\" font-size=\"13\" font-weight=\"700\" letter-spacing=\"2\">SORANE WRAPPED</text>\n");
	sw_puts(&w, "    <text x=\"32\" y=\"78\" fill=\"#F4FAFF\" font-size=\"28\" font-weight=\"700\">");
	sw_xml_trunc_esc(&w, s->period_label, 28u);
	sw_puts(&w, "</text>\n");

	sw_puts(&w,
		"    <rect x=\"414\" y=\"36\" width=\"154\" height=\"34\" rx=\"17\" fill=\"#51CEE3\" fill-opacity=\"0.20\" stroke=\"#7EE2F5\" stroke-opacity=\"0.55\"/>\n"
		"    <text x=\"491\" y=\"58\" text-anchor=\"middle\" fill=\"#E6F9FF\" font-size=\"14\" font-weight=\"600\">");
	sw_xml_trunc_esc(&w, s->archetype, 20u);
	sw_puts(&w, "</text>\n");

	/* 4 Stat tiles */
	sw_printf(&w,
		  "    <rect x=\"32\" y=\"104\" width=\"126\" height=\"78\" rx=\"16\" fill=\"#FFFFFF\" fill-opacity=\"0.08\" stroke=\"#B8E6FF\" stroke-opacity=\"0.22\"/>\n"
		  "    <text x=\"46\" y=\"130\" fill=\"#9CC6E6\" font-size=\"12\">LISTENING</text>\n"
		  "    <text x=\"46\" y=\"162\" fill=\"#FFFFFF\" font-size=\"22\" font-weight=\"700\">%s</text>\n"
		  "    <rect x=\"168\" y=\"104\" width=\"126\" height=\"78\" rx=\"16\" fill=\"#FFFFFF\" fill-opacity=\"0.08\" stroke=\"#B8E6FF\" stroke-opacity=\"0.22\"/>\n"
		  "    <text x=\"182\" y=\"130\" fill=\"#9CC6E6\" font-size=\"12\">PLAYS</text>\n"
		  "    <text x=\"182\" y=\"162\" fill=\"#FFFFFF\" font-size=\"22\" font-weight=\"700\">%u</text>\n"
		  "    <rect x=\"304\" y=\"104\" width=\"126\" height=\"78\" rx=\"16\" fill=\"#FFFFFF\" fill-opacity=\"0.08\" stroke=\"#B8E6FF\" stroke-opacity=\"0.22\"/>\n"
		  "    <text x=\"318\" y=\"130\" fill=\"#9CC6E6\" font-size=\"12\">STREAK</text>\n"
		  "    <text x=\"318\" y=\"162\" fill=\"#FFFFFF\" font-size=\"22\" font-weight=\"700\">%ud</text>\n"
		  "    <rect x=\"440\" y=\"104\" width=\"128\" height=\"78\" rx=\"16\" fill=\"#FFFFFF\" fill-opacity=\"0.08\" stroke=\"#B8E6FF\" stroke-opacity=\"0.22\"/>\n"
		  "    <text x=\"454\" y=\"130\" fill=\"#9CC6E6\" font-size=\"12\">PEAK HOUR</text>\n"
		  "    <text x=\"454\" y=\"162\" fill=\"#FFFFFF\" font-size=\"22\" font-weight=\"700\">%s</text>\n",
		  dur, s->total_plays, s->longest_streak_days, peak);

	/* Top Artists card */
	sw_puts(&w,
		"    <rect x=\"32\" y=\"198\" width=\"260\" height=\"226\" rx=\"18\" fill=\"#FFFFFF\" fill-opacity=\"0.08\" stroke=\"#B8E6FF\" stroke-opacity=\"0.22\"/>\n"
		"    <text x=\"48\" y=\"226\" fill=\"#7EE2F5\" font-size=\"13\" font-weight=\"700\">TOP ARTISTS</text>\n");
	if (s->n_artists == 0) {
		sw_puts(&w, "    <text x=\"48\" y=\"266\" fill=\"#9CC6E6\" font-size=\"13\">No artist data</text>\n");
	} else {
		for (int i = 0; i < s->n_artists && i < WRAPPED_TOP_MAX; i++) {
			int y = 256 + i * 33;
			int bw = (int)((uint64_t)s->top_artists[i].plays * 226ULL / max_art_plays);
			if (bw < 14)
				bw = 14;
			sw_printf(&w, "    <text x=\"48\" y=\"%d\" fill=\"#F4FAFF\" font-size=\"13\" font-weight=\"600\">%d. ", y, i + 1);
			sw_xml_trunc_esc(&w, s->top_artists[i].name, 22u);
			sw_printf(&w, "</text>\n    <text x=\"276\" y=\"%d\" text-anchor=\"end\" fill=\"#B6DAF2\" font-size=\"12\">%u</text>\n",
				  y, s->top_artists[i].plays);
			sw_printf(&w, "    <rect x=\"48\" y=\"%d\" width=\"228\" height=\"5\" rx=\"2.5\" fill=\"#FFFFFF\" fill-opacity=\"0.10\"/>\n",
				  y + 6);
			sw_printf(&w, "    <rect x=\"48\" y=\"%d\" width=\"%d\" height=\"5\" rx=\"2.5\" fill=\"url(#accent)\"/>\n",
				  y + 6, bw);
		}
	}

	/* Top Tracks card */
	sw_puts(&w,
		"    <rect x=\"308\" y=\"198\" width=\"260\" height=\"226\" rx=\"18\" fill=\"#FFFFFF\" fill-opacity=\"0.08\" stroke=\"#B8E6FF\" stroke-opacity=\"0.22\"/>\n"
		"    <text x=\"324\" y=\"226\" fill=\"#7EE2F5\" font-size=\"13\" font-weight=\"700\">TOP TRACKS</text>\n");
	if (s->n_tracks == 0) {
		sw_puts(&w, "    <text x=\"324\" y=\"266\" fill=\"#9CC6E6\" font-size=\"13\">No track data</text>\n");
	} else {
		for (int i = 0; i < s->n_tracks && i < WRAPPED_TOP_MAX; i++) {
			int y = 256 + i * 33;
			sw_printf(&w, "    <text x=\"324\" y=\"%d\" fill=\"#F4FAFF\" font-size=\"13\" font-weight=\"600\">%d. ", y, i + 1);
			sw_xml_trunc_esc(&w, s->top_tracks[i].name, 22u);
			sw_printf(&w, "</text>\n    <text x=\"552\" y=\"%d\" text-anchor=\"end\" fill=\"#B6DAF2\" font-size=\"12\">%u</text>\n",
				  y, s->top_tracks[i].plays);
			if (s->top_tracks[i].sub[0]) {
				sw_printf(&w, "    <text x=\"340\" y=\"%d\" fill=\"#9CC6E6\" font-size=\"11\">", y + 14);
				sw_xml_trunc_esc(&w, s->top_tracks[i].sub, 26u);
				sw_puts(&w, "</text>\n");
			}
		}
	}

	/* Top Album & Vibe card */
	sw_puts(&w,
		"    <rect x=\"32\" y=\"440\" width=\"536\" height=\"96\" rx=\"18\" fill=\"#FFFFFF\" fill-opacity=\"0.08\" stroke=\"#B8E6FF\" stroke-opacity=\"0.22\"/>\n"
		"    <text x=\"48\" y=\"466\" fill=\"#7EE2F5\" font-size=\"12\" font-weight=\"700\">TOP ALBUM</text>\n");
	if (s->n_albums > 0) {
		sw_puts(&w, "    <text x=\"48\" y=\"492\" fill=\"#FFFFFF\" font-size=\"18\" font-weight=\"700\">");
		sw_xml_trunc_esc(&w, s->top_albums[0].name, 34u);
		sw_puts(&w, "</text>\n    <text x=\"48\" y=\"516\" fill=\"#B6DAF2\" font-size=\"13\">");
		if (s->top_albums[0].sub[0]) {
			sw_xml_trunc_esc(&w, s->top_albums[0].sub, 26u);
			sw_puts(&w, " · ");
		}
		sw_printf(&w, "%u plays</text>\n", s->top_albums[0].plays);
	} else {
		sw_puts(&w, "    <text x=\"48\" y=\"496\" fill=\"#9CC6E6\" font-size=\"15\">No album data</text>\n");
	}
	sw_puts(&w, "    <text x=\"552\" y=\"516\" text-anchor=\"end\" fill=\"#9CC6E6\" font-size=\"12\">");
	sw_xml_trunc_esc(&w, s->archetype_desc, 36u);
	sw_puts(&w, "</text>\n");

	/* Footer */
	sw_puts(&w,
		"    <text x=\"300\" y=\"572\" text-anchor=\"middle\" fill=\"#9CC6E6\" font-size=\"12\">Offline Listening Recap · FiiO SNOWSKY DISC</text>\n"
		"  </g>\n"
		"</svg>\n");

	sw_finish(&w);
	if (w.overflow || w.pos > (size_t)INT_MAX)
		return -1;
	return (int)w.pos;
}

static void sync_parent_dir(const char *path)
{
	const char *slash = strrchr(path, '/');
	char dir[1024];
	int dfd;

	if (!slash) {
		dfd = open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	} else {
		size_t n = slash == path ? 1u : (size_t)(slash - path);
		if (n >= sizeof(dir))
			return;
		memcpy(dir, path, n);
		dir[n] = '\0';
		dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	}
	if (dfd >= 0) {
		(void)fsync(dfd);
		close(dfd);
	}
}

static int errno_to_sor(int err)
{
	switch (err) {
	case EROFS:
	case EACCES:
	case EPERM:
		return SOR_ERR_READ_ONLY;
	case ENOENT:
	case ENODEV:
		return SOR_ERR_NOT_FOUND;
	case EBUSY:
	case EAGAIN:
		return SOR_ERR_BUSY;
	default:
		return SOR_ERR_IO;
	}
}

int wrapped_write_atomic(const char *path, const char *data, size_t len)
{
	char tmp[1024];
	char *io_buf = NULL;
	FILE *f;
	int n, saved = 0;

	if (!path || !path[0] || (!data && len > 0u)) {
		errno = EINVAL;
		return -SOR_ERR_INVALID_ARG;
	}
	n = snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	if (n < 0 || (size_t)n >= sizeof(tmp)) {
		errno = ENAMETOOLONG;
		return -SOR_ERR_INVALID_ARG;
	}

	(void)unlink(tmp);
	f = fopen(tmp, "wbx");
	if (!f) {
		saved = errno;
		errno = saved;
		return -errno_to_sor(saved);
	}
	io_buf = (char *)malloc(WRAPPED_IO_BUF);
	if (io_buf)
		setvbuf(f, io_buf, _IOFBF, WRAPPED_IO_BUF);

	if (len > 0u && fwrite(data, 1u, len, f) != len)
		saved = errno ? errno : EIO;
	if (!saved && fflush(f) != 0)
		saved = errno;
	if (!saved && fsync(fileno(f)) != 0)
		saved = errno;
	if (fclose(f) != 0 && !saved)
		saved = errno;
	free(io_buf);

	if (!saved && rename(tmp, path) != 0)
		saved = errno;
	if (saved) {
		(void)unlink(tmp);
		errno = saved;
		return -errno_to_sor(saved);
	}
	sync_parent_dir(path);
	return 0;
}

static int ensure_dir_parents(const char *dir)
{
	char buf[1024];
	size_t len;

	if (!dir || !dir[0]) {
		errno = EINVAL;
		return -1;
	}
	len = strlen(dir);
	if (len >= sizeof(buf)) {
		errno = ENAMETOOLONG;
		return -1;
	}
	memcpy(buf, dir, len + 1u);
	while (len > 1u && buf[len - 1u] == '/')
		buf[--len] = '\0';

	for (char *p = buf + 1; *p; p++) {
		if (*p == '/') {
			*p = '\0';
			if (mkdir(buf, 0755) != 0 && errno != EEXIST)
				return -1;
			*p = '/';
		}
	}
	if (mkdir(buf, 0755) != 0 && errno != EEXIST)
		return -1;
	{
		struct stat st;
		if (lstat(buf, &st) != 0 || !S_ISDIR(st.st_mode)) {
			errno = ENOTDIR;
			return -1;
		}
	}
	return 0;
}

static bool has_headroom(const char *path, uint64_t min_free_bytes, int *err_out)
{
	struct statvfs vs;
	uint64_t avail;

	if (min_free_bytes == 0u)
		return true;
	if (statvfs(path, &vs) != 0) {
		*err_out = errno;
		return false;
	}
	if (vs.f_blocks == 0u)
		return true;
	avail = (uint64_t)vs.f_bavail * (uint64_t)vs.f_frsize;
	if (avail < min_free_bytes) {
		*err_out = ENOSPC;
		return false;
	}
	return true;
}

struct wrapped_export_result wrapped_export_to_dir(const struct wrapped_summary *s,
						   const char *dir,
						   uint64_t min_free_bytes)
{
	struct wrapped_export_result res;
	const char *stem;
	int json_len, svg_len, n, rc;
	char *json_buf = NULL, *svg_buf = NULL;
	int err = 0;

	memset(&res, 0, sizeof(res));
	if (!s || !dir || !dir[0]) {
		res.status = SOR_REJECTED;
		res.err_code = SOR_ERR_INVALID_ARG;
		res.err_no = EINVAL;
		return res;
	}
	if (!s->has_data) {
		res.status = SOR_REJECTED;
		res.err_code = SOR_ERR_EMPTY;
		return res;
	}

	if (ensure_dir_parents(dir) != 0) {
		err = errno;
		res.status = SOR_FAILED;
		res.err_code = errno_to_sor(err);
		res.err_no = err;
		return res;
	}
	if (!has_headroom(dir, min_free_bytes, &err)) {
		res.status = SOR_FAILED;
		res.err_code = errno_to_sor(err);
		res.err_no = err;
		return res;
	}

	stem = s->file_stem[0] ? s->file_stem : "wrapped";
	n = snprintf(res.json_path, sizeof(res.json_path), "%s/%s.json", dir, stem);
	if (n < 0 || (size_t)n >= sizeof(res.json_path)) {
		res.status = SOR_FAILED;
		res.err_code = SOR_ERR_INVALID_ARG;
		res.err_no = ENAMETOOLONG;
		return res;
	}
	n = snprintf(res.svg_path, sizeof(res.svg_path), "%s/%s.svg", dir, stem);
	if (n < 0 || (size_t)n >= sizeof(res.svg_path)) {
		res.status = SOR_FAILED;
		res.err_code = SOR_ERR_INVALID_ARG;
		res.err_no = ENAMETOOLONG;
		return res;
	}

	json_len = wrapped_format_json(s, NULL, 0u);
	svg_len = wrapped_format_svg(s, NULL, 0u);
	if (json_len <= 0 || svg_len <= 0) {
		res.status = SOR_FAILED;
		res.err_code = SOR_ERR_INTERNAL;
		return res;
	}

	json_buf = (char *)malloc((size_t)json_len + 1u);
	svg_buf = (char *)malloc((size_t)svg_len + 1u);
	if (!json_buf || !svg_buf) {
		free(json_buf);
		free(svg_buf);
		res.status = SOR_FAILED;
		res.err_code = SOR_ERR_NO_MEMORY;
		res.err_no = ENOMEM;
		return res;
	}

	wrapped_format_json(s, json_buf, (size_t)json_len + 1u);
	wrapped_format_svg(s, svg_buf, (size_t)svg_len + 1u);

	rc = wrapped_write_atomic(res.json_path, json_buf, (size_t)json_len);
	if (rc != 0) {
		err = errno;
		free(json_buf);
		free(svg_buf);
		res.status = SOR_FAILED;
		res.err_code = -rc;
		res.err_no = err;
		return res;
	}
	rc = wrapped_write_atomic(res.svg_path, svg_buf, (size_t)svg_len);
	if (rc != 0) {
		err = errno;
		free(json_buf);
		free(svg_buf);
		res.status = SOR_FAILED;
		res.err_code = -rc;
		res.err_no = err;
		return res;
	}

	free(json_buf);
	free(svg_buf);
	res.status = SOR_DONE;
	res.err_code = SOR_ERR_NONE;
	return res;
}

struct wrapped_export_result wrapped_export_sd(const struct wrapped_summary *s)
{
	struct wrapped_export_result res;
	char dir[1024];
	int n;
	bool remounted;

	memset(&res, 0, sizeof(res));
	if (!s || !s->has_data) {
		res.status = SOR_REJECTED;
		res.err_code = s ? SOR_ERR_EMPTY : SOR_ERR_INVALID_ARG;
		return res;
	}

	n = snprintf(dir, sizeof(dir), "%s/.discfw/wrapped", disc_music_root());
	if (n < 0 || (size_t)n >= sizeof(dir)) {
		res.status = SOR_FAILED;
		res.err_code = SOR_ERR_INVALID_ARG;
		res.err_no = ENAMETOOLONG;
		return res;
	}

	errno = 0;
	remounted = disc_card_writable();
	if (!remounted && errno != 0) {
		int err = errno;
		res.status = SOR_FAILED;
		res.err_code = errno_to_sor(err);
		res.err_no = err;
		return res;
	}

	res = wrapped_export_to_dir(s, dir, WRAPPED_EXPORT_MIN_BYTES);
	disc_card_restore(remounted);
	return res;
}
