#ifndef SORANE_DEMO_COLLECTIONS_H
#define SORANE_DEMO_COLLECTIONS_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    SORANE_DEMO_COLLECTION_FAVORITES = 0,
    SORANE_DEMO_COLLECTION_PLAYLISTS,
    SORANE_DEMO_COLLECTION_ALBUM_ARTISTS
} sorane_demo_collection_kind_t;

typedef struct {
    const char *id; /* Stable identity; never use title as a key. */
    const char *title;
    const char *subtitle; /* Optional; NULL is valid. */
    uint32_t artwork_seed;
} sorane_demo_collection_row_t;

/* All APIs return static, read-only demo data. Counts may be zero. */
size_t sorane_demo_collection_count(sorane_demo_collection_kind_t kind);
const sorane_demo_collection_row_t *sorane_demo_collection_row(
    sorane_demo_collection_kind_t kind, size_t index);

/* Track membership is represented by stable demo-library IDs. */
size_t sorane_demo_favorite_count(void);
const char *sorane_demo_favorite_track_id(size_t index);

size_t sorane_demo_playlist_track_count(const char *playlist_id);
const char *sorane_demo_playlist_track_id(const char *playlist_id,
                                          size_t index);

size_t sorane_demo_album_artist_track_count(const char *album_artist_id);
const char *sorane_demo_album_artist_track_id(const char *album_artist_id,
                                              size_t index);

#endif
