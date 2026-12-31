/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

/* Tag vocabulary and sample format constants used by the shared UI. */
enum mpd_tag_type {
	MPD_TAG_UNKNOWN = -1,
	MPD_TAG_ARTIST,
	MPD_TAG_ARTIST_SORT,
	MPD_TAG_ALBUM_ARTIST,
	MPD_TAG_ALBUM_ARTIST_SORT,
	MPD_TAG_COMPOSER,
	MPD_TAG_COMPOSER_SORT,
	MPD_TAG_GENRE,
};

enum {
	MPD_SAMPLE_FORMAT_FLOAT = 0xf0,
};

struct mpd_connection;
struct mpd_song;
const char *mpd_tag_name(enum mpd_tag_type tag);
