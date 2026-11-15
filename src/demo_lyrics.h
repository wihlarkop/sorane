#ifndef SORANE_DEMO_LYRICS_H
#define SORANE_DEMO_LYRICS_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    SORANE_DEMO_LYRICS_ABSENT = 0,
    SORANE_DEMO_LYRICS_EMPTY,
    SORANE_DEMO_LYRICS_AVAILABLE
} sorane_demo_lyrics_status_t;

typedef struct {
    uint32_t start_ms;
    const char *text; /* Static UTF-8, NUL-terminated demo fixture text. */
} sorane_demo_lyric_line_t;

/* Unknown track ID -> ABSENT; known zero-line fixture -> EMPTY. */
sorane_demo_lyrics_status_t sorane_demo_lyrics_status(const char *track_id);
size_t sorane_demo_lyrics_count(const char *track_id);
const sorane_demo_lyric_line_t *sorane_demo_lyrics_line(const char *track_id,
                                                        size_t index);

#endif
