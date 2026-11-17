#include "demo_lyrics.h"

#include <stdbool.h>
#include <string.h>

typedef struct {
    const char *id;
    const sorane_demo_lyric_line_t *lines;
    size_t count;
    bool known_empty;
} fixture_t;

static const sorane_demo_lyric_line_t glass_lines[] = {
    {0u, "Morning gathers on the glass"},
    {6000u, "A quiet line of light"},
    {12000u, "\xE6\x98\x9F\xE3\x81\xAE\xE9\x9F\xB3\xE3\x81\x8C\xE8\x81\x9E\xE3\x81\x93\xE3\x81\x88\xE3\x82\x8B"}
};

static const fixture_t fixtures[] = {
    {"track_map_of_glass", glass_lines, sizeof(glass_lines) / sizeof(glass_lines[0]), false},
    {"track_blue_distance", NULL, 0u, true}
};

static const fixture_t *find_fixture(const char *id)
{
    if(id == NULL) return NULL;
    for(size_t i = 0; i < sizeof(fixtures) / sizeof(fixtures[0]); ++i) {
        if(strcmp(id, fixtures[i].id) == 0) return &fixtures[i];
    }
    return NULL;
}

sorane_demo_lyrics_status_t sorane_demo_lyrics_status(const char *id)
{
    const fixture_t *fixture = find_fixture(id);
    if(fixture == NULL) return SORANE_DEMO_LYRICS_ABSENT;
    return fixture->known_empty ? SORANE_DEMO_LYRICS_EMPTY
                                : SORANE_DEMO_LYRICS_AVAILABLE;
}

size_t sorane_demo_lyrics_count(const char *id)
{
    const fixture_t *fixture = find_fixture(id);
    return fixture == NULL ? 0u : fixture->count;
}

const sorane_demo_lyric_line_t *sorane_demo_lyrics_line(const char *id,
                                                        size_t index)
{
    const fixture_t *fixture = find_fixture(id);
    return fixture == NULL || index >= fixture->count ? NULL
                                                       : &fixture->lines[index];
}
