#include "demo_collections.h"

size_t sorane_demo_collection_count(sorane_demo_collection_kind_t kind)
{
    switch(kind) {
    case SORANE_DEMO_COLLECTION_FAVORITES:
    case SORANE_DEMO_COLLECTION_PLAYLISTS:
    case SORANE_DEMO_COLLECTION_ALBUM_ARTISTS:
        return 0;
    default:
        return 0;
    }
}

const sorane_demo_collection_row_t *sorane_demo_collection_row(
    sorane_demo_collection_kind_t kind, size_t index)
{
    (void)kind;
    (void)index;
    return NULL;
}

size_t sorane_demo_favorite_count(void)
{
    return 0;
}

const char *sorane_demo_favorite_track_id(size_t index)
{
    (void)index;
    return NULL;
}

size_t sorane_demo_playlist_track_count(const char *playlist_id)
{
    (void)playlist_id;
    return 0;
}

const char *sorane_demo_playlist_track_id(const char *playlist_id,
                                          size_t index)
{
    (void)playlist_id;
    (void)index;
    return NULL;
}

size_t sorane_demo_album_artist_track_count(const char *album_artist_id)
{
    (void)album_artist_id;
    return 0;
}

const char *sorane_demo_album_artist_track_id(const char *album_artist_id,
                                              size_t index)
{
    (void)album_artist_id;
    (void)index;
    return NULL;
}
