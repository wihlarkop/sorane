#ifndef SORANE_LIBRARY_SEARCH_H
#define SORANE_LIBRARY_SEARCH_H

#include <stddef.h>

#define SORANE_LIBRARY_SEARCH_MAX_ITEMS 256u
#define SORANE_LIBRARY_SEARCH_MAX_ID_BYTES 128u
#define SORANE_LIBRARY_SEARCH_MAX_TEXT_BYTES 256u
#define SORANE_LIBRARY_SEARCH_MAX_QUERY_BYTES 128u
#define SORANE_LIBRARY_SEARCH_MAX_RESULTS 32u

typedef enum {
    SORANE_LIBRARY_SEARCH_TRACK = 0,
    SORANE_LIBRARY_SEARCH_ALBUM,
    SORANE_LIBRARY_SEARCH_ARTIST
} sorane_library_search_kind_t;

/* Byte slices refer to caller-owned immutable catalog memory. */
typedef struct {
    sorane_library_search_kind_t kind;
    const char *id;
    size_t id_length;
    const char *name;
    size_t name_length;
    const char *artist;
    size_t artist_length;
    const char *album;
    size_t album_length;
} sorane_library_search_item_t;

typedef enum {
    SORANE_LIBRARY_SEARCH_OK = 0,
    SORANE_LIBRARY_SEARCH_INVALID_ARGUMENT,
    SORANE_LIBRARY_SEARCH_LIMIT_EXCEEDED,
    SORANE_LIBRARY_SEARCH_INVALID_CATALOG
} sorane_library_search_status_t;

typedef struct {
    const sorane_library_search_item_t *items[SORANE_LIBRARY_SEARCH_MAX_RESULTS];
    size_t count;
    int truncated;
} sorane_library_search_result_t;

/*
 * Searches name, artist and album byte slices. ASCII letters compare without
 * case; all other bytes compare exactly. An empty query matches every item.
 * Results are ordered by kind (track, album, artist), then ID bytes ascending.
 * IDs must be unique within a kind. No input is copied or allocated.
 */
sorane_library_search_status_t sorane_library_search(
    const sorane_library_search_item_t *items,
    size_t item_count,
    const char *query,
    size_t query_length,
    size_t result_limit,
    sorane_library_search_result_t *result);

#endif
