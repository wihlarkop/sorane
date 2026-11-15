#include "demo_lyrics.h"

sorane_demo_lyrics_status_t sorane_demo_lyrics_status(const char *track_id)
{
    (void)track_id;
    return SORANE_DEMO_LYRICS_ABSENT;
}

size_t sorane_demo_lyrics_count(const char *track_id)
{
    (void)track_id;
    return 0u;
}

const sorane_demo_lyric_line_t *sorane_demo_lyrics_line(const char *track_id,
                                                        size_t index)
{
    (void)track_id;
    (void)index;
    return NULL;
}
