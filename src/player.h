#ifndef SORANE_PLAYER_H
#define SORANE_PLAYER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SORANE_PLAYER_TRACK_ID_CAP 48
#define SORANE_PLAYER_TITLE_CAP 160
#define SORANE_PLAYER_ARTIST_CAP 96
#define SORANE_PLAYER_ALBUM_CAP 128

/* Metadata strings are UTF-8, NUL-terminated, and truncated when needed. */
typedef struct {
    char id[SORANE_PLAYER_TRACK_ID_CAP];
    char title[SORANE_PLAYER_TITLE_CAP];
    char artist[SORANE_PLAYER_ARTIST_CAP];
    char album[SORANE_PLAYER_ALBUM_CAP];
    uint32_t duration_ms;
    uint32_t artwork_seed;
} sorane_player_track_info_t;

enum {
    SORANE_PLAYER_CAP_PROGRESS = 1u << 0,
    SORANE_PLAYER_CAP_SEEK = 1u << 1,
    SORANE_PLAYER_CAP_VOLUME = 1u << 2,
    SORANE_PLAYER_CAP_READ_ONLY_QUEUE = 1u << 3
};

/* Current metadata strings follow the same UTF-8 and termination rule. */
typedef struct {
    char current_track_id[SORANE_PLAYER_TRACK_ID_CAP];
    char current_title[SORANE_PLAYER_TITLE_CAP];
    char current_artist[SORANE_PLAYER_ARTIST_CAP];
    char current_album[SORANE_PLAYER_ALBUM_CAP];
    uint32_t current_artwork_seed;
    uint32_t position_ms;
    uint32_t duration_ms;
    uint32_t capabilities;
    /* Advance whenever any caller-visible snapshot value changes. */
    uint32_t revision;
    size_t current_index;
    size_t queue_count;
    uint8_t volume_percent;
    bool playing;
} sorane_player_snapshot_t;

/*
 * Stable UI/backend seam. Queue operations are deliberately read-only.
 * advance_mock_time is optional and exists only for a deterministic host demo;
 * a future stock-player adapter can leave it NULL. No IPC implementation lives
 * in this interface.
 */
typedef struct sorane_player_ops {
    bool (*snapshot)(void *context, sorane_player_snapshot_t *out);
    bool (*play)(void *context);
    bool (*pause)(void *context);
    bool (*previous)(void *context);
    bool (*next)(void *context);
    bool (*seek)(void *context, uint32_t position_ms);
    bool (*set_volume)(void *context, uint8_t volume_percent);
    bool (*select_track)(void *context, const char *track_id);
    bool (*queue_track)(void *context, size_t index,
                        sorane_player_track_info_t *out);
    void (*advance_mock_time)(void *context, uint32_t elapsed_ms);
    void (*destroy)(void *context);
} sorane_player_ops_t;

typedef struct {
    const sorane_player_ops_t *ops;
    void *context;
} sorane_player_t;

bool sorane_player_snapshot(const sorane_player_t *player,
                            sorane_player_snapshot_t *out);
bool sorane_player_play(sorane_player_t *player);
bool sorane_player_pause(sorane_player_t *player);
bool sorane_player_toggle(sorane_player_t *player);
bool sorane_player_previous(sorane_player_t *player);
bool sorane_player_next(sorane_player_t *player);
bool sorane_player_seek(sorane_player_t *player, uint32_t position_ms);
bool sorane_player_set_volume(sorane_player_t *player, uint8_t volume_percent);
bool sorane_player_select_track(sorane_player_t *player, const char *track_id);
bool sorane_player_queue_track(const sorane_player_t *player, size_t index,
                               sorane_player_track_info_t *out);
void sorane_player_advance_mock_time(sorane_player_t *player, uint32_t elapsed_ms);
void sorane_player_deinit(sorane_player_t *player);

#endif
