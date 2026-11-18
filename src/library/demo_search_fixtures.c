#include "demo_search.h"

#include <stdio.h>
#include <string.h>

#include "../demo_library.h"

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "demo search fixture failed on line %d: %s\n", __LINE__, #expr); \
        return 1; \
    } \
} while (0)

int main(void)
{
    sorane_demo_search_catalog_t catalog;
    sorane_library_search_result_t result;

    CHECK(sorane_demo_search_catalog_init(NULL) ==
          SORANE_LIBRARY_SEARCH_INVALID_ARGUMENT);
    CHECK(sorane_demo_search_catalog_init(&catalog) == SORANE_LIBRARY_SEARCH_OK);
    CHECK(catalog.count == sorane_demo_count(SORANE_DEMO_TRACKS) +
          sorane_demo_count(SORANE_DEMO_ALBUMS) + sorane_demo_count(SORANE_DEMO_ARTISTS));

    const char duplicates[] = "bLuE dIsTaNcE";
    const char *expected[] = {"track_afterglow", "track_blue_distance",
                              "track_blue_distance_live", "track_last_train",
                              "album_blue_distance"};
    CHECK(sorane_library_search(catalog.items, catalog.count, duplicates,
                                sizeof(duplicates) - 1u,
                                SORANE_LIBRARY_SEARCH_MAX_RESULTS, &result) ==
          SORANE_LIBRARY_SEARCH_OK);
    CHECK(result.count == sizeof(expected) / sizeof(expected[0]) && !result.truncated);
    for (size_t i = 0; i < result.count; ++i) {
        CHECK(strcmp(result.items[i]->id, expected[i]) == 0);
    }
    CHECK(strcmp(result.items[1]->name, result.items[2]->name) == 0);
    CHECK(strcmp(result.items[1]->artist, result.items[2]->artist) != 0);

    CHECK(sorane_library_search(catalog.items, catalog.count, NULL, 0u,
                                SORANE_LIBRARY_SEARCH_MAX_RESULTS, &result) ==
          SORANE_LIBRARY_SEARCH_OK);
    CHECK(result.count == catalog.count && !result.truncated);
    CHECK(strcmp(result.items[0]->id, "track_1999_satellite") == 0);
    CHECK(result.items[0]->artist_length == 0u && result.items[0]->album_length == 0u);
    CHECK(result.items[result.count - 1u]->kind == SORANE_LIBRARY_SEARCH_ARTIST);

    CHECK(sorane_library_search(catalog.items, catalog.count, "", 0u, 2u, &result) ==
          SORANE_LIBRARY_SEARCH_OK);
    CHECK(result.count == 2u && result.truncated && result.items[2] == NULL);

    const char cjk[] = "\xE6\x98\x9F\xE3\x82\x92";
    CHECK(sorane_library_search(catalog.items, catalog.count, cjk, sizeof(cjk) - 1u,
                                4u, &result) == SORANE_LIBRARY_SEARCH_OK);
    CHECK(result.count == 1u && strcmp(result.items[0]->id, "track_waiting_for_stars") == 0);

    char boundary[SORANE_LIBRARY_SEARCH_MAX_QUERY_BYTES + 1u];
    memset(boundary, 'Q', sizeof(boundary));
    CHECK(sorane_library_search(catalog.items, catalog.count, boundary,
                                sizeof(boundary) - 1u, 4u, &result) ==
          SORANE_LIBRARY_SEARCH_OK);
    CHECK(result.count == 0u && !result.truncated && result.items[0] == NULL);
    CHECK(sorane_library_search(catalog.items, catalog.count, boundary,
                                sizeof(boundary), 4u, &result) ==
          SORANE_LIBRARY_SEARCH_LIMIT_EXCEEDED);
    CHECK(result.count == 0u && result.items[0] == NULL);

    puts("PASS: demo search projection and query fixtures");
    return 0;
}
