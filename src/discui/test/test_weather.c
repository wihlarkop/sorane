/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "check.h"
#include "weather.h"

#include <string.h>

static void check_code(int code, enum weather_mood want)
{
	enum weather_mood got = weather_map_code(code);
	if (got != want)
		fprintf(stderr, "code %d: got %s (%d), want %s (%d)\n",
			code, weather_mood_name(got), got, weather_mood_name(want), want);
	CHECK(got == want);
}

int main(void)
{
	/* All 48 WWO weather codes from wttr.in -> 13 moods */
	check_code(113, WX_CLEAR);
	check_code(116, WX_PARTLY_CLOUDY);
	check_code(119, WX_CLOUDY);
	check_code(122, WX_OVERCAST);

	check_code(143, WX_FOG);
	check_code(248, WX_FOG);
	check_code(260, WX_FOG);

	check_code(176, WX_DRIZZLE);
	check_code(263, WX_DRIZZLE);
	check_code(266, WX_DRIZZLE);
	check_code(293, WX_DRIZZLE);
	check_code(296, WX_DRIZZLE);
	check_code(353, WX_DRIZZLE);

	check_code(299, WX_RAIN);
	check_code(302, WX_RAIN);

	check_code(305, WX_HEAVY_RAIN);
	check_code(308, WX_HEAVY_RAIN);
	check_code(356, WX_HEAVY_RAIN);
	check_code(359, WX_HEAVY_RAIN);

	check_code(200, WX_THUNDER);
	check_code(386, WX_THUNDER);
	check_code(389, WX_THUNDER);
	check_code(392, WX_THUNDER);
	check_code(395, WX_THUNDER);

	check_code(182, WX_SLEET);
	check_code(185, WX_SLEET);
	check_code(281, WX_SLEET);
	check_code(284, WX_SLEET);
	check_code(311, WX_SLEET);
	check_code(314, WX_SLEET);
	check_code(317, WX_SLEET);
	check_code(320, WX_SLEET);
	check_code(362, WX_SLEET);
	check_code(365, WX_SLEET);

	check_code(350, WX_ICE_PELLETS);
	check_code(374, WX_ICE_PELLETS);
	check_code(377, WX_ICE_PELLETS);

	check_code(179, WX_SNOW);
	check_code(323, WX_SNOW);
	check_code(326, WX_SNOW);
	check_code(329, WX_SNOW);
	check_code(332, WX_SNOW);
	check_code(368, WX_SNOW);

	check_code(227, WX_HEAVY_SNOW);
	check_code(230, WX_HEAVY_SNOW);
	check_code(335, WX_HEAVY_SNOW);
	check_code(338, WX_HEAVY_SNOW);
	check_code(371, WX_HEAVY_SNOW);

	/* Unknown codes fall back to WX_NONE */
	check_code(0, WX_NONE);
	check_code(-1, WX_NONE);
	check_code(999, WX_NONE);
	check_code(1000, WX_NONE);

	/* URL builder: manual city only, percent-encoded, no empty city (no auto IP geolocation) */
	char url[256];
	CHECK(!weather_build_url(NULL, "", url, sizeof(url)));
	CHECK(!weather_build_url(NULL, "   \t\n ", url, sizeof(url)));
	CHECK(!weather_build_url(NULL, NULL, url, sizeof(url)));
	CHECK(weather_build_url(NULL, "  Tokyo  ", url, sizeof(url)));
	CHECK(!strcmp(url, "https://wttr.in/Tokyo?format=j1"));
	CHECK(weather_build_url(NULL, "San Francisco, US", url, sizeof(url)));
	CHECK(!strcmp(url, "https://wttr.in/San%20Francisco%2C%20US?format=j1"));
	CHECK(weather_build_url(NULL, "a/b?c=1&d=2", url, sizeof(url)));
	CHECK(!strcmp(url, "https://wttr.in/a%2Fb%3Fc%3D1%26d%3D2?format=j1"));
	CHECK(!weather_build_url(NULL, "bad\ncity", url, sizeof(url)));

	/* JSON parser: wttr.in format=j1 payloads */
	struct weather_data w;
	const char *j_clear =
		"{\"current_condition\":[{\"FeelsLikeC\":\"25\",\"temp_C\":\"26\","
		"\"weatherCode\":\"113\",\"weatherDesc\":[{\"value\":\"Sunny\"}]}],"
		"\"nearest_area\":[{\"areaName\":[{\"value\":\"Tokyo\"}]}]}";
	CHECK(weather_parse_j1(j_clear, strlen(j_clear), &w));
	CHECK(w.valid && w.code == 113 && w.mood == WX_CLEAR && w.temp_c == 26);

	char temp_s[16];
	weather_format_temp(&w, temp_s, sizeof(temp_s));
	CHECK(!strcmp(temp_s, "26\xc2\xb0"));

	/* Negative temperature & numeric JSON values */
	const char *j_snow =
		"{\"request\":[{\"query\":\"Oslo\"}],\"current_condition\":[{\"weatherDesc\":[{\"value\":\"Snow\"}],"
		"\"weatherCode\":332,\"temp_C\":-4}]}";
	CHECK(weather_parse_j1(j_snow, strlen(j_snow), &w));
	CHECK(w.valid && w.code == 332 && w.mood == WX_SNOW && w.temp_c == -4);
	weather_format_temp(&w, temp_s, sizeof(temp_s));
	CHECK(!strcmp(temp_s, "-4\xc2\xb0"));

	/* Unknown weather code must fail parsing -> clock sky fallback */
	const char *j_unk = "{\"current_condition\":[{\"temp_C\":\"20\",\"weatherCode\":\"999\"}]}";
	CHECK(!weather_parse_j1(j_unk, strlen(j_unk), &w));
	CHECK(!w.valid);

	/* Malformed / empty / missing fields fail safely */
	const char *j_empty_arr = "{\"current_condition\":[]}";
	const char *j_missing_temp = "{\"current_condition\":[{\"weatherCode\":\"113\"}]}";
	const char *j_html = "<html><body>502 Bad Gateway</body></html>";
	const char *j_oob = "{\"current_condition\":[{\"weatherCode\":\"113\",\"temp_C\":\"999\"}]}";
	CHECK(!weather_parse_j1(j_empty_arr, strlen(j_empty_arr), &w));
	CHECK(!weather_parse_j1(j_missing_temp, strlen(j_missing_temp), &w));
	CHECK(!weather_parse_j1(j_html, strlen(j_html), &w));
	CHECK(!weather_parse_j1(j_oob, strlen(j_oob), &w));
	CHECK(!weather_parse_j1("", 0, &w));

	/* Rate limit & gating helper */
	CHECK(!weather_should_fetch(false, true, "Tokyo", 0, 0, false));
	CHECK(!weather_should_fetch(true, false, "Tokyo", 0, 0, false));
	CHECK(!weather_should_fetch(true, true, "", 0, 0, false));
	CHECK(!weather_should_fetch(true, true, "   ", 0, 0, false));
	CHECK(weather_should_fetch(true, true, "Tokyo", 1000, 0, false));
	CHECK(!weather_should_fetch(true, true, "Tokyo", 1000 + WEATHER_REFRESH_MS - 1, 1000, true));
	CHECK(weather_should_fetch(true, true, "Tokyo", 1000 + WEATHER_REFRESH_MS, 1000, true));

	/* Auto-city derivation from time.zone */
	char city[WEATHER_CITY_MAX + 1];
	CHECK(weather_city_from_tz("Asia/Jakarta", city, sizeof(city)));
	CHECK(!strcmp(city, "Jakarta"));
	CHECK(weather_city_from_tz("America/Argentina/Buenos_Aires", city, sizeof(city)));
	CHECK(!strcmp(city, "Buenos Aires"));
	CHECK(weather_city_from_tz("Pacific/Port_Moresby", city, sizeof(city)));
	CHECK(!strcmp(city, "Port Moresby"));
	CHECK(weather_city_from_tz("  Asia/Ho_Chi_Minh  ", city, sizeof(city)));
	CHECK(!strcmp(city, "Ho Chi Minh"));

	/* Non-geographic / empty / invalid zones */
	CHECK(!weather_city_from_tz("", city, sizeof(city)));
	CHECK(city[0] == 0);
	CHECK(!weather_city_from_tz(NULL, city, sizeof(city)));
	CHECK(!weather_city_from_tz("UTC", city, sizeof(city)));
	CHECK(!weather_city_from_tz("GMT", city, sizeof(city)));
	CHECK(!weather_city_from_tz("Etc/UTC", city, sizeof(city)));
	CHECK(!weather_city_from_tz("Etc/GMT", city, sizeof(city)));
	CHECK(!weather_city_from_tz("Etc/GMT+5", city, sizeof(city)));
	CHECK(!weather_city_from_tz("Etc/GMT-7", city, sizeof(city)));
	CHECK(!weather_city_from_tz("Asia/", city, sizeof(city)));
	CHECK(!weather_city_from_tz("/Jakarta", city, sizeof(city)));
	CHECK(!weather_city_from_tz("Asia/___", city, sizeof(city)));
	CHECK(!weather_city_from_tz("Asia/Jakarta", city, 4));

	/* Effective city resolution: explicit city wins over time.zone */
	bool is_auto = false;
	CHECK(weather_resolve_city("Kyoto", "Asia/Jakarta", city, sizeof(city), &is_auto));
	CHECK(!is_auto && !strcmp(city, "Kyoto"));
	CHECK(weather_resolve_city("  ", "Asia/Jakarta", city, sizeof(city), &is_auto));
	CHECK(is_auto && !strcmp(city, "Jakarta"));
	CHECK(weather_resolve_city("", "America/Argentina/Buenos_Aires", city, sizeof(city), &is_auto));
	CHECK(is_auto && !strcmp(city, "Buenos Aires"));
	CHECK(!weather_resolve_city("", "UTC", city, sizeof(city), &is_auto));
	CHECK(!is_auto && city[0] == 0);

	/* Human-readable weather mood labels & age formatting */
	CHECK(!strcmp(weather_mood_label(WX_NONE), "Unavailable"));
	CHECK(!strcmp(weather_mood_label(WX_CLEAR), "Clear"));
	CHECK(!strcmp(weather_mood_label(WX_PARTLY_CLOUDY), "Partly cloudy"));
	CHECK(!strcmp(weather_mood_label(WX_THUNDER), "Thunderstorm"));
	CHECK(!strcmp(weather_mood_label(WX_HEAVY_SNOW), "Heavy snow"));

	char age[32];
	weather_format_age(-1, age, sizeof(age));
	CHECK(age[0] == 0);
	weather_format_age(0, age, sizeof(age));
	CHECK(!strcmp(age, "Just now"));
	weather_format_age(59999, age, sizeof(age));
	CHECK(!strcmp(age, "Just now"));
	weather_format_age(60000, age, sizeof(age));
	CHECK(!strcmp(age, "1m ago"));
	weather_format_age(3540000, age, sizeof(age));
	CHECK(!strcmp(age, "59m ago"));
	weather_format_age(3600000, age, sizeof(age));
	CHECK(!strcmp(age, "1h ago"));
	weather_format_age(86400000, age, sizeof(age));
	CHECK(!strcmp(age, "1d ago"));

	CHECK_DONE();
}
