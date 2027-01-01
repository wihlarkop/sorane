/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WEATHER_REFRESH_MS (45LL * 60 * 1000)
#define WEATHER_CITY_MAX 64

enum weather_mood {
	WX_NONE = 0,
	WX_CLEAR,
	WX_PARTLY_CLOUDY,
	WX_CLOUDY,
	WX_OVERCAST,
	WX_FOG,
	WX_DRIZZLE,
	WX_RAIN,
	WX_HEAVY_RAIN,
	WX_THUNDER,
	WX_SLEET,
	WX_ICE_PELLETS,
	WX_SNOW,
	WX_HEAVY_SNOW,
	WX_MOOD_COUNT
};

struct weather_data {
	bool valid;
	int code;
	enum weather_mood mood;
	int temp_c;
};

struct weather_meta {
	bool enabled;
	bool wifi_connected;
	bool valid;
	bool fetching;
	bool is_auto;
	bool is_injected;
	int code;
	enum weather_mood mood;
	int temp_c;
	int64_t updated_mono_ms;
	int64_t updated_epoch_s;
	char city[WEATHER_CITY_MAX + 1];
	char condition[32];
};

/* Pure parsing, mapping, URL, and rate-limit helpers. */
enum weather_mood weather_map_code(int code);
const char *weather_mood_name(enum weather_mood mood);
const char *weather_mood_label(enum weather_mood mood);
bool weather_city_from_tz(const char *tz, char *out, size_t cap);
bool weather_resolve_city(const char *city, const char *tz, char *out, size_t cap, bool *is_auto);
bool weather_build_url(const char *base_fmt, const char *city, char *out, size_t cap);
bool weather_parse_j1(const char *json, size_t len, struct weather_data *out);
bool weather_should_fetch(bool enabled, bool wifi_connected, const char *city,
			  int64_t now_ms, int64_t last_fetch_ms, bool has_attempted);
void weather_format_temp(const struct weather_data *w, char *out, size_t cap);
void weather_format_age(int64_t age_ms, char *out, size_t cap);

/* Runtime weather service. */
void weather_init(void);
void weather_poll(void);
void weather_wifi_changed(bool connected);
void weather_settings_changed(void);
void weather_refresh(void);
bool weather_refresh_now(void);
bool weather_current(struct weather_data *out);
bool weather_meta_current(struct weather_meta *out);

/* Host-only synthetic injection for UI tests and screenshots. */
void weather_inject(int code, int temp_c);
void weather_clear_injected(void);
