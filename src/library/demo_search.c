#include "demo_search.h"

#include <string.h>

#include "../demo_library.h"

static void append(sorane_demo_search_catalog_t *catalog,
                   sorane_library_search_kind_t kind, const char *id,
                   const char *name, const char *artist, const char *album)
{
    catalog->items[catalog->count++] = (sorane_library_search_item_t){
        kind, id, strlen(id), name, strlen(name),
        artist, artist == NULL ? 0u : strlen(artist),
        album, album == NULL ? 0u : strlen(album)
    };
}

sorane_library_search_status_t sorane_demo_search_catalog_init(
    sorane_demo_search_catalog_t *catalog)
{
    if (catalog == NULL) return SORANE_LIBRARY_SEARCH_INVALID_ARGUMENT;

    catalog->count = 0u;
    size_t tracks = sorane_demo_count(SORANE_DEMO_TRACKS);
    size_t albums = sorane_demo_count(SORANE_DEMO_ALBUMS);
    size_t artists = sorane_demo_count(SORANE_DEMO_ARTISTS);
    if (tracks > SORANE_DEMO_SEARCH_CAPACITY ||
        albums > SORANE_DEMO_SEARCH_CAPACITY - tracks ||
        artists > SORANE_DEMO_SEARCH_CAPACITY - tracks - albums) {
        return SORANE_LIBRARY_SEARCH_LIMIT_EXCEEDED;
    }

    for (size_t i = 0; i < tracks; ++i) {
        const sorane_demo_track_t *track = sorane_demo_track_at(i);
        if (track == NULL) goto invalid_catalog;
        append(catalog, SORANE_LIBRARY_SEARCH_TRACK, track->id, track->title,
               track->artist, track->album);
    }
    for (size_t i = 0; i < albums; ++i) {
        const sorane_demo_row_t *row = sorane_demo_row(SORANE_DEMO_ALBUMS, i);
        const sorane_demo_album_t *album =
            row == NULL ? NULL : sorane_demo_album(row->id);
        if (album == NULL) goto invalid_catalog;
        append(catalog, SORANE_LIBRARY_SEARCH_ALBUM, album->id, album->title,
               album->artist, NULL);
    }
    for (size_t i = 0; i < artists; ++i) {
        const sorane_demo_row_t *row = sorane_demo_row(SORANE_DEMO_ARTISTS, i);
        if (row == NULL) goto invalid_catalog;
        append(catalog, SORANE_LIBRARY_SEARCH_ARTIST, row->id, row->title,
               NULL, NULL);
    }
    return SORANE_LIBRARY_SEARCH_OK;

invalid_catalog:
    catalog->count = 0u;
    return SORANE_LIBRARY_SEARCH_INVALID_CATALOG;
}
