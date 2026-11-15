#ifndef SORANE_UI_SHARED_H
#define SORANE_UI_SHARED_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    size_t current_track_index;
    bool playing;
} sorane_ui_state_t;

typedef enum {
    SORANE_DEST_NOW_PLAYING = 0,
    SORANE_DEST_LIBRARY,
    SORANE_DEST_MENU
} sorane_destination_t;

typedef struct {
    sorane_ui_state_t *state;
    void (*navigate)(void *user_data, sorane_destination_t destination);
    void *user_data;
} sorane_ui_context_t;

#endif