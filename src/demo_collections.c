#include "demo_collections.h"

#include <string.h>

#include "demo_library.h"

#define ARRAY_COUNT(items) (sizeof(items) / sizeof((items)[0]))

static const sorane_demo_collection_row_t favorites[] = {
    {"favorites_demo", "Favorites", "3 demo tracks", 0xD101u}
};
static const sorane_demo_collection_row_t playlists[] = {
    {"playlist_evening_notes", "Evening Notes", "3 demo tracks", 0xD201u},
    {"playlist_evening_notes_live", "Evening Notes", "2 demo tracks - live set", 0xD202u},
    {"playlist_japanese_dawn", "\xE6\x9C\x9D\xE3\x81\xae\xE9\x9f\xb3", "2 demo tracks", 0xD203u}
};
static const sorane_demo_collection_row_t album_artists[] = {
    {"artist_aster_vale", "Aster Vale", "5 demo tracks", 0xA101u},
    {"artist_juniper_relay", "Juniper Relay", "5 demo tracks", 0xA104u},
    {"artist_mira_sol", "Mira Sol", "3 demo tracks", 0xA102u},
    {"artist_hoshi_no_oto", "\xE6\x98\x9f\xe3\x81\xae\xe9\x9f\xb3", "2 demo tracks", 0xA103u}
};
static const char *const favorite_track_ids[] = {
    "track_map_of_glass", "track_waiting_for_stars", "track_blue_distance_live"
};
static const char *const evening_track_ids[] = {
    "track_aerial_echo", "track_last_train", "track_second_sunrise"
};
static const char *const evening_live_track_ids[] = {
    "track_blue_distance_live", "track_moonlit_circuit"
};
static const char *const japanese_track_ids[] = {
    "track_waiting_for_stars", "track_moonlit_circuit"
};
typedef struct {
    const char *id;
    const char *const *track_ids;
    size_t track_count;
} playlist_membership_t;
static const playlist_membership_t playlist_memberships[] = {
    {"playlist_evening_notes", evening_track_ids, ARRAY_COUNT(evening_track_ids)},
    {"playlist_evening_notes_live", evening_live_track_ids, ARRAY_COUNT(evening_live_track_ids)},
    {"playlist_japanese_dawn", japanese_track_ids, ARRAY_COUNT(japanese_track_ids)}
};

static const sorane_demo_collection_row_t *rows_for_kind(sorane_demo_collection_kind_t kind, size_t *count)
{
    switch(kind) {
    case SORANE_DEMO_COLLECTION_FAVORITES: *count = ARRAY_COUNT(favorites); return favorites;
    case SORANE_DEMO_COLLECTION_PLAYLISTS: *count = ARRAY_COUNT(playlists); return playlists;
    case SORANE_DEMO_COLLECTION_ALBUM_ARTISTS: *count = ARRAY_COUNT(album_artists); return album_artists;
    default: *count = 0; return NULL;
    }
}
size_t sorane_demo_collection_count(sorane_demo_collection_kind_t kind)
{
    size_t count = 0;
    (void)rows_for_kind(kind, &count);
    return count;
}
const sorane_demo_collection_row_t *sorane_demo_collection_row(sorane_demo_collection_kind_t kind, size_t index)
{
    size_t count = 0;
    const sorane_demo_collection_row_t *rows = rows_for_kind(kind, &count);
    return rows != NULL && index < count ? &rows[index] : NULL;
}
size_t sorane_demo_favorite_count(void) { return ARRAY_COUNT(favorite_track_ids); }
const char *sorane_demo_favorite_track_id(size_t index)
{
    return index < ARRAY_COUNT(favorite_track_ids) ? favorite_track_ids[index] : NULL;
}
size_t sorane_demo_playlist_track_count(const char *playlist_id)
{
    if(playlist_id == NULL) return 0;
    for(size_t i = 0; i < ARRAY_COUNT(playlist_memberships); ++i) {
        if(strcmp(playlist_memberships[i].id, playlist_id) == 0) return playlist_memberships[i].track_count;
    }
    return 0;
}
const char *sorane_demo_playlist_track_id(const char *playlist_id, size_t index)
{
    if(playlist_id == NULL) return NULL;
    for(size_t i = 0; i < ARRAY_COUNT(playlist_memberships); ++i) {
        const playlist_membership_t *playlist = &playlist_memberships[i];
        if(strcmp(playlist->id, playlist_id) == 0) return index < playlist->track_count ? playlist->track_ids[index] : NULL;
    }
    return NULL;
}
size_t sorane_demo_album_artist_track_count(const char *album_artist_id)
{
    return sorane_demo_artist_track_count(album_artist_id);
}
const char *sorane_demo_album_artist_track_id(const char *album_artist_id, size_t index)
{
    const sorane_demo_track_t *track = sorane_demo_artist_track(album_artist_id, index);
    return track != NULL ? track->id : NULL;
}
