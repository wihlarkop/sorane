#include "demo_lrc.h"

#include "../demo_library.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Keep Release fixtures active with NDEBUG. */
static void check(int condition, const char *description)
{
    if (!condition) {
        fprintf(stderr, "demo LRC: %s\n", description);
        exit(EXIT_FAILURE);
    }
}

static void check_line(sorane_lrc_line line, const char *text, uint64_t time)
{
    const size_t length = strlen(text);
    check(line.text != NULL, "expected a line");
    check(line.length == length && length < SORANE_DEMO_LRC_LINE_CAP,
          "line length must fit the screen copy");
    check(memcmp(line.text, text, length) == 0, "unexpected line text");
    check(line.timestamp_ms == time, "unexpected line timestamp");
}

int main(void)
{
    sorane_lrc_document *document = NULL;
    check(sorane_demo_track("track_last_train") != NULL, "fixture ID missing");
    check(sorane_demo_lrc_open("track_last_train", &document) == SORANE_LRC_VALID,
          "Last Train fixture must parse");
    check(sorane_lrc_entry_count(document) == 3u, "fixture entry count");

    sorane_lrc_window window = sorane_lrc_window_at(document, 1999u);
    check(window.previous.text == NULL && window.active.text == NULL,
          "pre-roll must not highlight a line");
    check_line(window.next, "The platform hums", 2000u);

    window = sorane_lrc_window_at(document, 2000u);
    check(window.previous.text == NULL, "first line must have no previous line");
    check_line(window.active, "The platform hums", 2000u);
    check_line(window.next, "Lamps drift past", 6000u);

    window = sorane_lrc_window_at(document, 6000u);
    check_line(window.previous, "The platform hums", 2000u);
    check_line(window.active, "Lamps drift past", 6000u);
    check_line(window.next, "Night folds into dawn", 12500u);

    window = sorane_lrc_window_at(document, 12500u);
    check_line(window.previous, "Lamps drift past", 6000u);
    check_line(window.active, "Night folds into dawn", 12500u);
    check(window.next.text == NULL, "last line must have no next line");

    window = sorane_lrc_window_at(document, 5999u);
    check_line(window.active, "The platform hums", 2000u);
    sorane_lrc_free(document);
    document = NULL;

    check(sorane_demo_track("track_blue_distance") != NULL, "empty fixture ID missing");
    check(sorane_demo_lrc_open("track_blue_distance", &document) == SORANE_LRC_EMPTY
          && document == NULL, "empty fixture must return empty and no document");
    check(sorane_demo_track("track_paper_satellites") != NULL, "invalid fixture ID missing");
    check(sorane_demo_lrc_open("track_paper_satellites", &document) == SORANE_LRC_INVALID
          && document == NULL, "invalid fixture must return invalid and no document");
    check(sorane_demo_lrc_open("track_map_of_glass", &document) == SORANE_LRC_UNAVAILABLE
          && document == NULL, "Map of Glass must remain available to the old fallback");
    check(sorane_demo_lrc_open(NULL, &document) == SORANE_LRC_UNAVAILABLE
          && document == NULL, "missing track must return unavailable");
    puts("demo LRC fixtures passed");
    return EXIT_SUCCESS;
}
