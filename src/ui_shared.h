#ifndef SORANE_UI_SHARED_H
#define SORANE_UI_SHARED_H

#include "player.h"

typedef enum {
    SORANE_DEST_NOW_PLAYING = 0,
    SORANE_DEST_LIBRARY,
    SORANE_DEST_QUEUE,
    /* Retained numeric value for compatibility; no active Global Menu route. */
    SORANE_DEST_MENU,
    /* New routes append after legacy values to preserve stored destination ids. */
    SORANE_DEST_HOME,
    SORANE_DEST_ARTWORK_FOCUS,
    SORANE_DEST_COLLECTIONS,
    /* Lyrics is an Artwork Focus state, not an independently allocated page. */
    SORANE_DEST_LYRICS
} sorane_destination_t;

typedef struct {
    sorane_player_t *player;
    /* Synchronous route request. The shell owns history and screen lifetime. */
    void (*navigate)(void *user_data, sorane_destination_t destination);
    /* Owned by the shell and valid for the full UI lifetime. */
    void *user_data;
} sorane_ui_context_t;

#endif
