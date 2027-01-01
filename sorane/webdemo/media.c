/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui.h"
#include "weather.h"
#include "webdemo.h"

#include <disc/lyrics.h>
#include <disc/settings.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { ART_SIZE = 144, DISC_SIZE = 256, THUMB_SLOTS = 5 };
static uint32_t cover_pixels[3][ART_SIZE * ART_SIZE];
static uint32_t disc_pixels[DISC_SIZE * DISC_SIZE];
static lv_image_dsc_t covers[3], record;
static const lv_image_dsc_t *current, *thumbs[THUMB_SLOTS];
static struct lyr_found lyric;
static struct weather_data weather;

static lv_image_dsc_t image(uint32_t *data, unsigned side)
{
	return (lv_image_dsc_t){
		.header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,
			    .w = side, .h = side, .stride = side * sizeof(*data) },
		.data_size = side * side * sizeof(*data), .data = (const uint8_t *)data,
	};
}

static uint32_t blend(uint32_t a, uint32_t b, float t)
{
	uint32_t rgb = 0xff000000;
	for (unsigned shift = 0; shift < 24; shift += 8) {
		int lo = (a >> shift) & 255, hi = (b >> shift) & 255;
		rgb |= (unsigned)(lo + t * (hi - lo)) << shift;
	}
	return rgb;
}

void cover_init(void)
{
	static const uint32_t palettes[][4] = {
		{ 0x18333f, 0x609d9d, 0xf7ce89, 0x244b55 },
		{ 0x1e1740, 0x99607d, 0xffb798, 0x4a315e },
		{ 0x343737, 0xc99c82, 0xffdcb2, 0x7b5757 },
	};

	for (int i = 0; i < 3; i++) {
		for (int y = 0; y < ART_SIZE; y++)
			for (int x = 0; x < ART_SIZE; x++) {
				float u = (float)x / ART_SIZE, v = (float)y / ART_SIZE;
				float wave = 0.62f + 0.08f * sinf(u * 10 + i) + 0.03f * cosf(u * 17 - i);
				uint32_t c = blend(palettes[i][0], palettes[i][1], v);
				if (hypotf(u - (0.36f + i * 0.13f), v - 0.34f) < 0.16f)
					c = palettes[i][2] | 0xff000000;
				if (v > wave)
					c = blend(palettes[i][3], palettes[i][0], (v - wave) / (1 - wave));
				if ((x * 113 + y * 71 + i * 5) % 193 == 0 && v < 0.54f)
					c = blend(c, 0xfff0da, 0.46f);
				cover_pixels[i][y * ART_SIZE + x] = c;
			}
		covers[i] = image(cover_pixels[i], ART_SIZE);
	}
	for (int y = 0; y < DISC_SIZE; y++)
		for (int x = 0; x < DISC_SIZE; x++) {
			float dx = x + 0.5f - DISC_SIZE / 2, dy = y + 0.5f - DISC_SIZE / 2;
			float r = hypotf(dx, dy);
			if (r < DISC_SIZE / 2 && r > 3) {
				float reflect = 0.24f * (1 + sinf(atan2f(dy, dx) * 2));
				float grooves = 0.11f * (1 + cosf(r * 1.7f));
				disc_pixels[y * DISC_SIZE + x] = r < 33 ? 0xffc68769
					: blend(0x201e2a, 0x836562, reflect + grooves);
			}
		}
	record = image(disc_pixels, DISC_SIZE);
}

static const lv_image_dsc_t *art_for(const char *uri)
{
	int track = webdemo_track_index(uri);
	return track < 0 ? NULL : &covers[track / 2];
}

void cover_request(const char *uri)
{
	const lv_image_dsc_t *art = art_for(uri);
	if (current != art) {
		current = art;
		app_notify(EV_COVER);
	}
}

void cover_thumbs_clear(void)
{
	for (int i = 0; i < THUMB_SLOTS; i++)
		thumbs[i] = NULL;
}

void cover_thumb_clear(int slot)
{
	if (slot >= 0 && slot < THUMB_SLOTS)
		thumbs[slot] = NULL;
}

bool cover_thumb_request(int slot, const char *uri)
{
	if (slot < 0 || slot >= THUMB_SLOTS)
		return false;
	thumbs[slot] = art_for(uri);
	return thumbs[slot] != NULL;
}

const lv_image_dsc_t *cover_thumb(int slot) { return slot >= 0 && slot < THUMB_SLOTS ? thumbs[slot] : NULL; }
const lv_image_dsc_t *cover_current(void) { return current; }
const lv_image_dsc_t *cover_placeholder(void) { return &covers[0]; }
const lv_image_dsc_t *vinyl_disc(void) { return &record; }
const lv_image_dsc_t *vinyl_label(void) { return current ? current : cover_placeholder(); }

void lyrics_init(void) {}
void lyrics_wifi_changed(bool connected) { (void)connected; }
bool lyrics_pending(void) { return false; }
int lyrics_lookup_ms(void) { return 0; }
const struct lyr_found *lyrics_current(void) { return lyric.l.n ? &lyric : NULL; }

void lyrics_request(const struct song *song)
{
	static const char *const verses[][8] = {
		{ "Rain draws a room on the glass", "We keep the streetlight there",
		  "Fold every cloud into a little boat", "Let the dark carry it home",
		  "Blueprints dry along the sill", "Waterline traces the stair",
		  "Every lantern dims to amber gold", "Night settles soft on the air" },
		{ "A paper moon hangs by a thread", "Our shadows drift out of view",
		  "The orchard hums in an empty band", "I tune the silence to you",
		  "Borrowed orbits spin in silver dust", "Signals cross behind the hill",
		  "Static softens into steady pulse", "And all the branches fall still" },
		{ "Mark the ford with a silver stone", "The river remembers the way",
		  "I ink the bends with a reed from the bank", "And leave the last mile blank",
		  "Inland breezes turn the parchment edge", "Valleys wake beneath the mist",
		  "Silt and gravel keep the older names", "On charts the current has kissed" },
	};
	int track = webdemo_track_index(song->uri);

	lrc_free(&lyric.l);
	if (track >= 0) {
		struct lyr_frag lines[8];
		for (unsigned i = 0; i < 8; i++)
			lines[i] = (struct lyr_frag){ 800 + i * 5000, verses[track / 2][(i + (track % 2) * 2) % 8] };
		lrc_from_frags(lines, 8, &lyric.l);
		lyric.l.synced = true;
		snprintf(lyric.src, sizeof(lyric.src), "LRC");
		snprintf(lyric.cs, sizeof(lyric.cs), "UTF-8");
	}
	app_notify(EV_LYRICS);
}

void lyrics_invalidate(void) { lyrics_request(&app.mpd.cur); }

void weather_inject(int code, int temp)
{
	weather = (struct weather_data){ true, code, weather_map_code(code), temp };
	app_notify(EV_WEATHER);
}

void weather_clear_injected(void)
{
	weather.valid = false;
	app_notify(EV_WEATHER);
}

bool weather_current(struct weather_data *out)
{
	*out = weather;
	return weather.valid && set_get_bool("weather.enabled");
}

void weather_init(void) {}
void weather_wifi_changed(bool connected) { (void)connected; }
void weather_settings_changed(void) { app_notify(EV_WEATHER); }
void weather_refresh(void) { weather_settings_changed(); }
bool weather_refresh_now(void) { weather_settings_changed(); return weather.valid; }

bool weather_meta_current(struct weather_meta *out)
{
	if (!out)
		return false;
	memset(out, 0, sizeof(*out));
	out->enabled = set_get_bool("weather.enabled");
	out->wifi_connected = false;
	out->valid = weather.valid;
	out->code = weather.code;
	out->mood = weather.mood;
	out->temp_c = weather.temp_c;
	out->is_injected = weather.valid;
	snprintf(out->city, sizeof(out->city), "Demo");
	snprintf(out->condition, sizeof(out->condition), "%s", weather_mood_label(weather.mood));
	return out->valid && out->enabled;
}
