#ifndef SORANE_UI_SHARED_H
#define SORANE_UI_SHARED_H

#include "player.h"

typedef enum {
    SORANE_DEST_NOW_PLAYING = 0,
    SORANE_DEST_LIBRARY,
    SORANE_DEST_QUEUE,
    SORANE_DEST_MENU
} sorane_destination_t;

typedef struct {
    sorane_player_t *player;
    void (*navigate)(void *user_data, sorane_destination_t destination);
    void *user_data;
} sorane_ui_context_t;

#endif
