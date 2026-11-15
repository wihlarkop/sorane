#ifndef SORANE_DEMO_LIBRARY_H
#define SORANE_DEMO_LIBRARY_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    SORANE_DEMO_ALBUMS = 0,
    SORANE_DEMO_ARTISTS,
    SORANE_DEMO_TRACKS
} sorane_demo_kind_t;

/* S1-only read-only sample fixture. Buckets: A-Z, '#', or '\0' for Other. */
typedef struct {
    const char *id;
    const char *title;
    const char *subtitle;
    uint32_t artwork_seed;
    char bucket;
} sorane_demo_row_t;

typedef struct {
    const char *id;
    const char *title;
    const char *artist;
    const char *artist_id;
    uint32_t artwork_seed;
} sorane_demo_album_t;

typedef struct {
    const char *id;
    const char *name;
} sorane_demo_artist_t;

typedef struct {
    const char *id;
    const char *title;
    const char *artist;
    const char *album;
    const char *album_id;
    const char *artist_id;
    uint32_t artwork_seed;
    uint32_t duration_ms;
} sorane_demo_track_t;

size_t sorane_demo_count(sorane_demo_kind_t kind);
const sorane_demo_row_t *sorane_demo_row(sorane_demo_kind_t kind, size_t index);
const sorane_demo_album_t *sorane_demo_album(const char *id);
const sorane_demo_artist_t *sorane_demo_artist(const char *id);
const sorane_demo_track_t *sorane_demo_track(const char *id);
size_t sorane_demo_album_track_count(const char *album_id);
const sorane_demo_track_t *sorane_demo_album_track(const char *album_id, size_t index);
size_t sorane_demo_artist_album_count(const char *artist_id);
const sorane_demo_album_t *sorane_demo_artist_album(const char *artist_id, size_t index);
size_t sorane_demo_artist_track_count(const char *artist_id);
const sorane_demo_track_t *sorane_demo_artist_track(const char *artist_id, size_t index);
const sorane_demo_track_t *sorane_demo_track_at(size_t index);

#endif
