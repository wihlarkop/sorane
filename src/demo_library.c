#include "demo_library.h"

#include <string.h>

#define ARRAY_COUNT(items) (sizeof(items) / sizeof((items)[0]))

static const sorane_demo_artist_t artists[] = {
    {"artist_aster_vale", "Aster Vale"},
    {"artist_juniper_relay", "Juniper Relay"},
    {"artist_mira_sol", "Mira Sol"},
    {"artist_hoshi_no_oto", "\xE6\x98\x9F\xE3\x81\xAE\xE9\x9F\xB3"}
};

static const sorane_demo_album_t albums[] = {
    {"album_aerial_lines", "Aerial Lines", "Aster Vale", "artist_aster_vale", 0xB101u},
    {"album_blue_distance", "Blue Distance", "Mira Sol", "artist_mira_sol", 0xB102u},
    {"album_paper_satellites", "Paper Satellites", "Aster Vale", "artist_aster_vale", 0xB103u},
    {"album_static_bloom", "Static Bloom", "Juniper Relay", "artist_juniper_relay", 0xB104u},
    {"album_1999_rewound", "1999, Rewound", "Aster Vale", "artist_aster_vale", 0xB105u},
    {"album_summer_circuit",
     "\xE5\xA4\x8F\xE3\x81\xAE\xE5\x9B\x9E\xE8\xB7\xAF",
     "\xE6\x98\x9F\xE3\x81\xAE\xE9\x9F\xB3", "artist_hoshi_no_oto", 0xB106u},
    {"album_night_bus", "Night Bus 04", "Juniper Relay", "artist_juniper_relay", 0xB107u}
};

/* Stable playback order; Library rows below use A-Z, '#', then Other buckets. */
static const sorane_demo_track_t tracks[] = {
    {"track_map_of_glass", "A Map of Glass", "Aster Vale", "Aerial Lines",
     "album_aerial_lines", "artist_aster_vale", 0xC101u, 224000u},
    {"track_blue_distance", "Blue Distance", "Mira Sol", "Blue Distance",
     "album_blue_distance", "artist_mira_sol", 0xC102u, 198000u},
    {"track_last_train", "Last Train, Slowly", "Mira Sol", "Blue Distance",
     "album_blue_distance", "artist_mira_sol", 0xC103u, 241000u},
    {"track_paper_satellites", "Paper Satellites", "Aster Vale", "Paper Satellites",
     "album_paper_satellites", "artist_aster_vale", 0xC104u, 213000u},
    {"track_long_ocean_secret",
     "The Ocean Keeps a Secret Through the Longest Night and Into the Blue",
     "Aster Vale", "Paper Satellites", "album_paper_satellites",
     "artist_aster_vale", 0xC105u, 287000u},
    {"track_afterglow", "& Afterglow", "Mira Sol", "Blue Distance",
     "album_blue_distance", "artist_mira_sol", 0xC106u, 205000u},
    /* Optional display metadata is absent; relational IDs still enable browsing. */
    {"track_1999_satellite", "1999 Satellite", NULL, NULL,
     "album_1999_rewound", "artist_aster_vale", 0xC107u, 232000u},
    {"track_waiting_for_stars",
     "\xE6\x98\x9F\xE3\x82\x92\xE5\xBE\x85\xE3\x81\xA4",
     "\xE6\x98\x9F\xE3\x81\xAE\xE9\x9F\xB3",
     "\xE5\xA4\x8F\xE3\x81\xAE\xE5\x9B\x9E\xE8\xB7\xAF",
     "album_summer_circuit", "artist_hoshi_no_oto", 0xC108u, 256000u},
    {"track_aerial_echo", "Aerial Echo", "Aster Vale", "Aerial Lines",
     "album_aerial_lines", "artist_aster_vale", 0xC109u, 219000u},
    {"track_static_bloom", "Static Bloom", "Juniper Relay", "Static Bloom",
     "album_static_bloom", "artist_juniper_relay", 0xC10Au, 203000u},
    {"track_second_sunrise", "Second Sunrise", "Juniper Relay", "Static Bloom",
     "album_static_bloom", "artist_juniper_relay", 0xC10Bu, 246000u},
    {"track_blue_distance_live", "Blue Distance", "Juniper Relay", "Static Bloom",
     "album_static_bloom", "artist_juniper_relay", 0xC10Cu, 271000u},
    {"track_four_am_platform", "4 AM Platform", "Juniper Relay", "Night Bus 04",
     "album_night_bus", "artist_juniper_relay", 0xC10Du, 188000u},
    {"track_window_rain", "Window Rain", "Juniper Relay", "Night Bus 04",
     "album_night_bus", "artist_juniper_relay", 0xC10Eu, 227000u},
    {"track_moonlit_circuit",
     "\xE6\x9C\x88\xE5\xBD\xB1\xE3\x81\xAE\xE5\x9B\x9E\xE8\xB7\xAF",
     "\xE6\x98\x9F\xE3\x81\xAE\xE9\x9F\xB3",
     "\xE5\xA4\x8F\xE3\x81\xAE\xE5\x9B\x9E\xE8\xB7\xAF",
     "album_summer_circuit", "artist_hoshi_no_oto", 0xC10Fu, 244000u}
};

static const sorane_demo_row_t album_rows[] = {
    {"album_aerial_lines", "Aerial Lines", "Aster Vale - 2 tracks", 0xB101u, 'A'},
    {"album_blue_distance", "Blue Distance", "Mira Sol - 3 tracks", 0xB102u, 'B'},
    {"album_night_bus", "Night Bus 04", "Juniper Relay - 2 tracks", 0xB107u, 'N'},
    {"album_paper_satellites", "Paper Satellites", "Aster Vale - 2 tracks", 0xB103u, 'P'},
    {"album_static_bloom", "Static Bloom", "Juniper Relay - 3 tracks", 0xB104u, 'S'},
    {"album_1999_rewound", "1999, Rewound", "Aster Vale - 1 track", 0xB105u, '#'},
    {"album_summer_circuit",
     "\xE5\xA4\x8F\xE3\x81\xAE\xE5\x9B\x9E\xE8\xB7\xAF",
     "\xE6\x98\x9F\xE3\x81\xAE\xE9\x9F\xB3 - 2 tracks", 0xB106u, '\0'}
};

static const sorane_demo_row_t artist_rows[] = {
    {"artist_aster_vale", "Aster Vale", "3 albums - 5 tracks", 0xA101u, 'A'},
    {"artist_juniper_relay", "Juniper Relay", "2 albums - 5 tracks", 0xA104u, 'J'},
    {"artist_mira_sol", "Mira Sol", "1 album - 3 tracks", 0xA102u, 'M'},
    {"artist_hoshi_no_oto",
     "\xE6\x98\x9F\xE3\x81\xAE\xE9\x9F\xB3",
     "1 album - 2 tracks", 0xA103u, '\0'}
};

static const sorane_demo_row_t track_rows[] = {
    {"track_aerial_echo", "Aerial Echo", "Aster Vale - Aerial Lines", 0xC109u, 'A'},
    {"track_map_of_glass", "A Map of Glass", "Aster Vale - Aerial Lines", 0xC101u, 'A'},
    {"track_blue_distance", "Blue Distance", "Mira Sol - Blue Distance", 0xC102u, 'B'},
    {"track_blue_distance_live", "Blue Distance", "Juniper Relay - Static Bloom", 0xC10Cu, 'B'},
    {"track_four_am_platform", "4 AM Platform", "Juniper Relay - Night Bus 04", 0xC10Du, '#'},
    {"track_1999_satellite", "1999 Satellite", NULL, 0xC107u, '#'},
    {"track_afterglow", "& Afterglow", "Mira Sol - Blue Distance", 0xC106u, '#'},
    {"track_last_train", "Last Train, Slowly", "Mira Sol - Blue Distance", 0xC103u, 'L'},
    {"track_long_ocean_secret",
     "The Ocean Keeps a Secret Through the Longest Night and Into the Blue",
     "Aster Vale - Paper Satellites", 0xC105u, 'T'},
    {"track_paper_satellites", "Paper Satellites", "Aster Vale - Paper Satellites", 0xC104u, 'P'},
    {"track_second_sunrise", "Second Sunrise", "Juniper Relay - Static Bloom", 0xC10Bu, 'S'},
    {"track_static_bloom", "Static Bloom", "Juniper Relay - Static Bloom", 0xC10Au, 'S'},
    {"track_window_rain", "Window Rain", "Juniper Relay - Night Bus 04", 0xC10Eu, 'W'},
    {"track_waiting_for_stars",
     "\xE6\x98\x9F\xE3\x82\x92\xE5\xBE\x85\xE3\x81\xA4",
     "Hoshi no Oto - Summer Circuit",
     0xC108u, '\0'},
    {"track_moonlit_circuit",
     "\xE6\x9C\x88\xE5\xBD\xB1\xE3\x81\xAE\xE5\x9B\x9E\xE8\xB7\xAF",
     "Hoshi no Oto - Summer Circuit",
     0xC10Fu, '\0'}
};
static const sorane_demo_artist_t *find_artist(const char *id)
{
    size_t index;

    if (id == NULL) {
        return NULL;
    }
    for (index = 0; index < ARRAY_COUNT(artists); ++index) {
        if (strcmp(artists[index].id, id) == 0) {
            return &artists[index];
        }
    }
    return NULL;
}

static const sorane_demo_album_t *find_album(const char *id)
{
    size_t index;

    if (id == NULL) {
        return NULL;
    }
    for (index = 0; index < ARRAY_COUNT(albums); ++index) {
        if (strcmp(albums[index].id, id) == 0) {
            return &albums[index];
        }
    }
    return NULL;
}

static const sorane_demo_track_t *find_track(const char *id)
{
    size_t index;

    if (id == NULL) {
        return NULL;
    }
    for (index = 0; index < ARRAY_COUNT(tracks); ++index) {
        if (strcmp(tracks[index].id, id) == 0) {
            return &tracks[index];
        }
    }
    return NULL;
}

static const sorane_demo_row_t *rows_for_kind(sorane_demo_kind_t kind,
                                               size_t *count)
{
    switch (kind) {
    case SORANE_DEMO_ALBUMS:
        *count = ARRAY_COUNT(album_rows);
        return album_rows;
    case SORANE_DEMO_ARTISTS:
        *count = ARRAY_COUNT(artist_rows);
        return artist_rows;
    case SORANE_DEMO_TRACKS:
        *count = ARRAY_COUNT(track_rows);
        return track_rows;
    default:
        *count = 0u;
        return NULL;
    }
}

size_t sorane_demo_count(sorane_demo_kind_t kind)
{
    size_t count;

    (void)rows_for_kind(kind, &count);
    return count;
}

const sorane_demo_row_t *sorane_demo_row(sorane_demo_kind_t kind, size_t index)
{
    size_t count;
    const sorane_demo_row_t *rows = rows_for_kind(kind, &count);

    if (rows == NULL || index >= count) {
        return NULL;
    }
    return &rows[index];
}

const sorane_demo_album_t *sorane_demo_album(const char *id)
{
    return find_album(id);
}

const sorane_demo_artist_t *sorane_demo_artist(const char *id)
{
    return find_artist(id);
}

const sorane_demo_track_t *sorane_demo_track(const char *id)
{
    return find_track(id);
}

size_t sorane_demo_album_track_count(const char *album_id)
{
    size_t index;
    size_t count = 0u;

    if (find_album(album_id) == NULL) {
        return 0u;
    }
    for (index = 0; index < ARRAY_COUNT(tracks); ++index) {
        if (strcmp(tracks[index].album_id, album_id) == 0) {
            ++count;
        }
    }
    return count;
}

const sorane_demo_track_t *sorane_demo_album_track(const char *album_id,
                                                    size_t index)
{
    size_t track_index;
    size_t found = 0u;

    if (find_album(album_id) == NULL) {
        return NULL;
    }
    for (track_index = 0; track_index < ARRAY_COUNT(tracks); ++track_index) {
        if (strcmp(tracks[track_index].album_id, album_id) == 0) {
            if (found == index) {
                return &tracks[track_index];
            }
            ++found;
        }
    }
    return NULL;
}

size_t sorane_demo_artist_album_count(const char *artist_id)
{
    size_t index;
    size_t count = 0u;

    if (find_artist(artist_id) == NULL) {
        return 0u;
    }
    for (index = 0; index < ARRAY_COUNT(albums); ++index) {
        if (strcmp(albums[index].artist_id, artist_id) == 0) {
            ++count;
        }
    }
    return count;
}

const sorane_demo_album_t *sorane_demo_artist_album(const char *artist_id,
                                                     size_t index)
{
    size_t album_index;
    size_t found = 0u;

    if (find_artist(artist_id) == NULL) {
        return NULL;
    }
    for (album_index = 0; album_index < ARRAY_COUNT(albums); ++album_index) {
        if (strcmp(albums[album_index].artist_id, artist_id) == 0) {
            if (found == index) {
                return &albums[album_index];
            }
            ++found;
        }
    }
    return NULL;
}

size_t sorane_demo_artist_track_count(const char *artist_id)
{
    size_t index;
    size_t count = 0u;

    if (find_artist(artist_id) == NULL) {
        return 0u;
    }
    for (index = 0; index < ARRAY_COUNT(tracks); ++index) {
        if (strcmp(tracks[index].artist_id, artist_id) == 0) {
            ++count;
        }
    }
    return count;
}

const sorane_demo_track_t *sorane_demo_artist_track(const char *artist_id,
                                                     size_t index)
{
    size_t track_index;
    size_t found = 0u;

    if (find_artist(artist_id) == NULL) {
        return NULL;
    }
    for (track_index = 0; track_index < ARRAY_COUNT(tracks); ++track_index) {
        if (strcmp(tracks[track_index].artist_id, artist_id) == 0) {
            if (found == index) {
                return &tracks[track_index];
            }
            ++found;
        }
    }
    return NULL;
}

const sorane_demo_track_t *sorane_demo_track_at(size_t index)
{
    return index < ARRAY_COUNT(tracks) ? &tracks[index] : NULL;
}
