/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "weather.h"

#define JSMN_STATIC
#include "jsmn.h"
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MAX_TOKENS 32768
#define DEFAULT_URL_FMT "https://wttr.in/%s?format=j1"

enum weather_mood weather_map_code(int code)
{
	switch (code) {
	case 113:
		return WX_CLEAR;
	case 116:
		return WX_PARTLY_CLOUDY;
	case 119:
		return WX_CLOUDY;
	case 122:
		return WX_OVERCAST;
	case 143:
	case 248:
	case 260:
		return WX_FOG;
	case 176:
	case 263:
	case 266:
	case 293:
	case 296:
	case 353:
		return WX_DRIZZLE;
	case 299:
	case 302:
		return WX_RAIN;
	case 305:
	case 308:
	case 356:
	case 359:
		return WX_HEAVY_RAIN;
	case 200:
	case 386:
	case 389:
	case 392:
	case 395:
		return WX_THUNDER;
	case 182:
	case 185:
	case 281:
	case 284:
	case 311:
	case 314:
	case 317:
	case 320:
	case 362:
	case 365:
		return WX_SLEET;
	case 350:
	case 374:
	case 377:
		return WX_ICE_PELLETS;
	case 179:
	case 323:
	case 326:
	case 329:
	case 332:
	case 368:
		return WX_SNOW;
	case 227:
	case 230:
	case 335:
	case 338:
	case 371:
		return WX_HEAVY_SNOW;
	default:
		return WX_NONE;
	}
}

const char *weather_mood_name(enum weather_mood mood)
{
	switch (mood) {
	case WX_CLEAR:         return "clear";
	case WX_PARTLY_CLOUDY: return "partly_cloudy";
	case WX_CLOUDY:        return "cloudy";
	case WX_OVERCAST:      return "overcast";
	case WX_FOG:           return "fog";
	case WX_DRIZZLE:       return "drizzle";
	case WX_RAIN:          return "rain";
	case WX_HEAVY_RAIN:    return "heavy_rain";
	case WX_THUNDER:       return "thunderstorm";
	case WX_SLEET:         return "sleet";
	case WX_ICE_PELLETS:   return "ice_pellets";
	case WX_SNOW:          return "snow";
	case WX_HEAVY_SNOW:    return "heavy_snow";
	default:               return "none";
	}
}

const char *weather_mood_label(enum weather_mood mood)
{
	switch (mood) {
	case WX_CLEAR:         return "Clear";
	case WX_PARTLY_CLOUDY: return "Partly cloudy";
	case WX_CLOUDY:        return "Cloudy";
	case WX_OVERCAST:      return "Overcast";
	case WX_FOG:           return "Fog";
	case WX_DRIZZLE:       return "Drizzle";
	case WX_RAIN:          return "Rain";
	case WX_HEAVY_RAIN:    return "Heavy rain";
	case WX_THUNDER:       return "Thunderstorm";
	case WX_SLEET:         return "Sleet";
	case WX_ICE_PELLETS:   return "Ice pellets";
	case WX_SNOW:          return "Snow";
	case WX_HEAVY_SNOW:    return "Heavy snow";
	default:               return "Unavailable";
	}
}

static size_t trim_city(const char *city, const char **start_out)
{
	const char *s = city, *e;

	if (!city) {
		*start_out = NULL;
		return 0;
	}
	while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')
		s++;
	e = s + strlen(s);
	while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n'))
		e--;
	*start_out = s;
	return (size_t)(e - s);
}

bool weather_city_from_tz(const char *tz, char *out, size_t cap)
{
	const char *s, *first_slash = NULL, *last_slash = NULL;
	char buf[WEATHER_CITY_MAX + 1];
	size_t len, seg_len, start = 0, end;

	if (!out || !cap)
		return false;
	out[0] = 0;
	len = trim_city(tz, &s);
	if (!len)
		return false;
	for (size_t i = 0; i < len; i++) {
		unsigned char c = (unsigned char)s[i];
		if (c < 0x20 || c == 0x7f)
			return false;
		if (c == '/') {
			if (!first_slash)
				first_slash = s + i;
			last_slash = s + i;
		}
	}
	/* Require an Area/Location IANA zone and reject non-geographic prefixes like Etc/UTC. */
	if (!first_slash || !last_slash || first_slash == s)
		return false;
	if ((size_t)(first_slash - s) == 3 && !strncasecmp(s, "Etc", 3))
		return false;
	seg_len = (size_t)((s + len) - (last_slash + 1));
	if (!seg_len || seg_len > WEATHER_CITY_MAX)
		return false;
	for (size_t i = 0; i < seg_len; i++) {
		char ch = last_slash[1 + i];
		buf[i] = ch == '_' ? ' ' : ch;
	}
	buf[seg_len] = 0;
	while (start < seg_len && buf[start] == ' ')
		start++;
	end = seg_len;
	while (end > start && buf[end - 1] == ' ')
		end--;
	if (end <= start)
		return false;
	seg_len = end - start;
	if (seg_len + 1 > cap)
		return false;
	memcpy(out, buf + start, seg_len);
	out[seg_len] = 0;
	return true;
}

bool weather_resolve_city(const char *city, const char *tz, char *out, size_t cap, bool *is_auto)
{
	const char *s;
	size_t len;

	if (is_auto)
		*is_auto = false;
	if (!out || !cap)
		return false;
	out[0] = 0;
	len = trim_city(city, &s);
	if (len > 0) {
		if (len > WEATHER_CITY_MAX || len + 1 > cap)
			return false;
		for (size_t i = 0; i < len; i++) {
			unsigned char c = (unsigned char)s[i];
			if (c < 0x20 || c == 0x7f)
				return false;
		}
		memcpy(out, s, len);
		out[len] = 0;
		return true;
	}
	if (weather_city_from_tz(tz, out, cap)) {
		if (is_auto)
			*is_auto = true;
		return true;
	}
	return false;
}

static bool url_unreserved(unsigned char c)
{
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
	       c == '-' || c == '_' || c == '.' || c == '~';
}

bool weather_build_url(const char *base_fmt, const char *city, char *out, size_t cap)
{
	static const char hex[] = "0123456789ABCDEF";
	const char *fmt = (base_fmt && base_fmt[0]) ? base_fmt : DEFAULT_URL_FMT;
	const char *s, *ph;
	char enc[WEATHER_CITY_MAX * 3 + 1];
	size_t raw_len, ei = 0, pre, suf, enc_len;

	if (!out || !cap)
		return false;
	out[0] = 0;
	raw_len = trim_city(city, &s);
	if (!raw_len || raw_len > WEATHER_CITY_MAX)
		return false;
	for (size_t i = 0; i < raw_len; i++) {
		unsigned char c = (unsigned char)s[i];
		if (c < 0x20 || c == 0x7f)
			return false;
		if (url_unreserved(c)) {
			if (ei + 1 >= sizeof(enc))
				return false;
			enc[ei++] = (char)c;
		} else {
			if (ei + 3 >= sizeof(enc))
				return false;
			enc[ei++] = '%';
			enc[ei++] = hex[c >> 4];
			enc[ei++] = hex[c & 15];
		}
	}
	enc[ei] = 0;
	ph = strstr(fmt, "%s");
	if (!ph || strstr(ph + 2, "%s"))
		return false;
	pre = (size_t)(ph - fmt);
	suf = strlen(ph + 2);
	enc_len = ei;
	if (pre + enc_len + suf + 1 > cap)
		return false;
	memcpy(out, fmt, pre);
	memcpy(out + pre, enc, enc_len);
	memcpy(out + pre + enc_len, ph + 2, suf);
	out[pre + enc_len + suf] = 0;
	return true;
}

static bool tok_eq(const char *json, const jsmntok_t *t, const char *key)
{
	size_t klen = strlen(key);
	return t->type == JSMN_STRING && (size_t)(t->end - t->start) == klen &&
	       !strncmp(json + t->start, key, klen);
}

static int tok_skip(const jsmntok_t *tok, int n, int idx)
{
	int end = tok[idx].end;
	idx++;
	while (idx < n && tok[idx].start < end)
		idx++;
	return idx;
}

static bool parse_int_tok(const char *json, const jsmntok_t *t, int min_v, int max_v, int *out)
{
	char buf[32], *end;
	size_t len;
	long v;

	if (t->type != JSMN_STRING && t->type != JSMN_PRIMITIVE)
		return false;
	if (t->end <= t->start)
		return false;
	len = (size_t)(t->end - t->start);
	if (len >= sizeof(buf))
		return false;
	memcpy(buf, json + t->start, len);
	buf[len] = 0;
	if (buf[0] != '-' && buf[0] != '+' && !(buf[0] >= '0' && buf[0] <= '9'))
		return false;
	errno = 0;
	v = strtol(buf, &end, 10);
	if (errno || end == buf || *end || v < min_v || v > max_v)
		return false;
	*out = (int)v;
	return true;
}

bool weather_parse_j1(const char *json, size_t len, struct weather_data *out)
{
	jsmn_parser p;
	jsmntok_t *tok;
	int n, ntok, cc_idx = -1, obj_idx;
	int code = 0, temp_c = 0;
	bool has_code = false, has_temp = false, ok = false;

	if (!out)
		return false;
	memset(out, 0, sizeof(*out));
	if (!json || !len)
		return false;

	jsmn_init(&p);
	ntok = jsmn_parse(&p, json, len, NULL, 0);
	if (ntok < 1 || ntok > MAX_TOKENS)
		return false;
	tok = malloc((size_t)ntok * sizeof(*tok));
	if (!tok)
		return false;

	jsmn_init(&p);
	n = jsmn_parse(&p, json, len, tok, (unsigned int)ntok);
	if (n < 1 || tok[0].type != JSMN_OBJECT)
		goto done;

	for (int i = 1; i + 1 < n && tok[i].start < tok[0].end;) {
		if (tok[i].type != JSMN_STRING)
			goto done;
		if (tok_eq(json, &tok[i], "current_condition")) {
			cc_idx = i + 1;
			break;
		}
		i = tok_skip(tok, n, i + 1);
	}
	if (cc_idx < 0 || tok[cc_idx].type != JSMN_ARRAY || tok[cc_idx].size < 1)
		goto done;

	obj_idx = cc_idx + 1;
	if (obj_idx >= n || tok[obj_idx].type != JSMN_OBJECT)
		goto done;

	for (int j = obj_idx + 1; j + 1 < n && tok[j].start < tok[obj_idx].end;) {
		if (tok[j].type != JSMN_STRING)
			goto done;
		if (tok_eq(json, &tok[j], "weatherCode")) {
			has_code = parse_int_tok(json, &tok[j + 1], 0, 9999, &code);
		} else if (tok_eq(json, &tok[j], "temp_C")) {
			has_temp = parse_int_tok(json, &tok[j + 1], -95, 70, &temp_c);
		}
		j = tok_skip(tok, n, j + 1);
	}

	if (has_code && has_temp) {
		enum weather_mood mood = weather_map_code(code);
		if (mood != WX_NONE) {
			out->valid = true;
			out->code = code;
			out->mood = mood;
			out->temp_c = temp_c;
			ok = true;
		}
	}

done:
	free(tok);
	return ok;
}

bool weather_should_fetch(bool enabled, bool wifi_connected, const char *city,
			  int64_t now_ms, int64_t last_fetch_ms, bool has_attempted)
{
	const char *s;

	if (!enabled || !wifi_connected)
		return false;
	if (!trim_city(city, &s))
		return false;
	if (!has_attempted)
		return true;
	return now_ms >= last_fetch_ms && (now_ms - last_fetch_ms) >= WEATHER_REFRESH_MS;
}

void weather_format_temp(const struct weather_data *w, char *out, size_t cap)
{
	if (!out || !cap)
		return;
	if (!w || !w->valid) {
		out[0] = 0;
		return;
	}
	snprintf(out, cap, "%d\xc2\xb0", w->temp_c);
}

void weather_format_age(int64_t age_ms, char *out, size_t cap)
{
	int64_t mins, hrs;

	if (!out || !cap)
		return;
	if (age_ms < 0) {
		out[0] = 0;
		return;
	}
	if (age_ms < 60000) {
		snprintf(out, cap, "Just now");
		return;
	}
	mins = age_ms / 60000;
	if (mins < 60) {
		snprintf(out, cap, "%lldm ago", (long long)mins);
		return;
	}
	hrs = mins / 60;
	if (hrs < 24) {
		snprintf(out, cap, "%lldh ago", (long long)hrs);
		return;
	}
	snprintf(out, cap, "%lldd ago", (long long)(hrs / 24));
}
