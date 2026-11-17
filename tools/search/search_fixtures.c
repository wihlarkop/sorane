#include "../../src/library/search.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BYTES(value) (value), (sizeof(value) - 1u)

static int failures;

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            (void)fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition); \
            ++failures; \
        } \
    } while (0)

static char long_label[SORANE_LIBRARY_SEARCH_MAX_TEXT_BYTES];

static const sorane_library_search_item_t catalog[] = {
    {SORANE_LIBRARY_SEARCH_TRACK, BYTES("track_blue_b"), BYTES("Blue Distance"),
     BYTES("Juniper Relay"), BYTES("Other Album")},
    {SORANE_LIBRARY_SEARCH_TRACK, BYTES("track_blue_a"), BYTES("Blue Distance"),
     BYTES("Aster Vale"), BYTES("Blue Album")},
    {SORANE_LIBRARY_SEARCH_TRACK, BYTES("track_long"),
     long_label, SORANE_LIBRARY_SEARCH_MAX_TEXT_BYTES, NULL, 0u, NULL, 0u},
    {SORANE_LIBRARY_SEARCH_TRACK, BYTES("track_utf8"),
     BYTES("\xE6\x98\x9F\xE3\x81\xae\xE9\x9f\xb3"),
     BYTES("Hoshi"), BYTES("Summer")},
    {SORANE_LIBRARY_SEARCH_ALBUM, BYTES("album_blue_a"), BYTES("Blue Album"),
     BYTES("Aster Vale"), NULL, 0u},
    {SORANE_LIBRARY_SEARCH_ARTIST, BYTES("artist_aster"), BYTES("Aster Vale"),
     NULL, 0u, NULL, 0u},
    {SORANE_LIBRARY_SEARCH_ARTIST, BYTES("artist_aster_alt"), BYTES("Aster Vale"),
     NULL, 0u, NULL, 0u},
    {SORANE_LIBRARY_SEARCH_ARTIST, BYTES("artist_juniper"), BYTES("Juniper Relay"),
     NULL, 0u, NULL, 0u}
};

static sorane_library_search_result_t run(const char *query, size_t query_length,
                                          size_t maximum_results)
{
    sorane_library_search_result_t result;
    sorane_library_search_status_t status;

    status = sorane_library_search(catalog, sizeof(catalog) / sizeof(catalog[0]),
                                   query, query_length, maximum_results, &result);
    CHECK(status == SORANE_LIBRARY_SEARCH_OK);
    return result;
}

static void test_duplicate_titles_keep_distinct_ids(void)
{
    const char query[] = "blue distance";
    sorane_library_search_result_t result = run(query, sizeof(query) - 1u,
                                                SORANE_LIBRARY_SEARCH_MAX_RESULTS);

    CHECK(result.count == 2u);
    CHECK(strcmp(result.items[0]->id, "track_blue_a") == 0);
    CHECK(strcmp(result.items[1]->id, "track_blue_b") == 0);
    CHECK(result.items[0] != result.items[1]);
}

static void test_duplicate_artist_names_keep_distinct_ids(void)
{
    sorane_library_search_result_t result = run("aster vale", 10u,
                                                SORANE_LIBRARY_SEARCH_MAX_RESULTS);

    CHECK(result.count == 4u);
    CHECK(strcmp(result.items[0]->id, "track_blue_a") == 0);
    CHECK(strcmp(result.items[1]->id, "album_blue_a") == 0);
    CHECK(strcmp(result.items[2]->id, "artist_aster") == 0);
    CHECK(strcmp(result.items[3]->id, "artist_aster_alt") == 0);
}

static void test_ascii_case_insensitivity_and_empty_query(void)
{
    const char mixed_query[] = "BLUE DISTANCE";
    sorane_library_search_result_t mixed = run(mixed_query, sizeof(mixed_query) - 1u,
                                               SORANE_LIBRARY_SEARCH_MAX_RESULTS);
    sorane_library_search_result_t empty = run(NULL, 0u,
                                               SORANE_LIBRARY_SEARCH_MAX_RESULTS);
    sorane_library_search_result_t first_only = run(NULL, 0u, 1u);

    CHECK(mixed.count == 2u);
    CHECK(empty.count == sizeof(catalog) / sizeof(catalog[0]));
    CHECK(strcmp(empty.items[0]->id, "track_blue_a") == 0);
    CHECK(strcmp(empty.items[4]->id, "album_blue_a") == 0);
    CHECK(strcmp(empty.items[empty.count - 1u]->id, "artist_juniper") == 0);
    CHECK(first_only.count == 1u);
    CHECK(first_only.truncated == 1);
}

static void test_no_results_and_utf8_bytes_are_preserved(void)
{
    const char missing_query[] = "not in catalog";
    sorane_library_search_result_t missing = run(missing_query, sizeof(missing_query) - 1u,
                                                 SORANE_LIBRARY_SEARCH_MAX_RESULTS);
    const char japanese[] = "\xE6\x98\x9F\xE3\x81\xae\xE9\x9f\xb3";
    sorane_library_search_result_t utf8 = run(japanese, sizeof(japanese) - 1u,
                                              SORANE_LIBRARY_SEARCH_MAX_RESULTS);

    CHECK(missing.count == 0u);
    CHECK(utf8.count == 1u);
    CHECK(utf8.items[0]->name_length == sizeof(japanese) - 1u);
    CHECK(memcmp(utf8.items[0]->name, japanese, sizeof(japanese) - 1u) == 0);
}

static void test_result_limit_and_long_label(void)
{
    const char query[] = "LLLLLLLLLLLLLLLL";
    sorane_library_search_result_t all = run(query, sizeof(query) - 1u,
                                             SORANE_LIBRARY_SEARCH_MAX_RESULTS);
    sorane_library_search_result_t limited = run(query, sizeof(query) - 1u, 1u);

    CHECK(all.count == 1u);
    CHECK(limited.count == 1u);
    CHECK(strcmp(limited.items[0]->id, "track_long") == 0);
    CHECK(limited.items[0]->name_length == SORANE_LIBRARY_SEARCH_MAX_TEXT_BYTES);
}

static void test_invalid_bounds_are_rejected(void)
{
    sorane_library_search_result_t result;
    char too_long_query[SORANE_LIBRARY_SEARCH_MAX_QUERY_BYTES + 1u];
    sorane_library_search_item_t too_many[SORANE_LIBRARY_SEARCH_MAX_ITEMS + 1u];
    sorane_library_search_item_t duplicate_id[2] = {
        {SORANE_LIBRARY_SEARCH_TRACK, BYTES("same"), BYTES("One"), NULL, 0u, NULL, 0u},
        {SORANE_LIBRARY_SEARCH_TRACK, BYTES("same"), BYTES("Two"), NULL, 0u, NULL, 0u}
    };
    sorane_library_search_item_t overlong_label = {
        SORANE_LIBRARY_SEARCH_TRACK, BYTES("long"), long_label,
        SORANE_LIBRARY_SEARCH_MAX_TEXT_BYTES + 1u, NULL, 0u, NULL, 0u
    };

    memset(too_long_query, 'q', sizeof(too_long_query));
    CHECK(sorane_library_search(catalog, sizeof(catalog) / sizeof(catalog[0]),
                                too_long_query, sizeof(too_long_query), 1u, &result)
          == SORANE_LIBRARY_SEARCH_LIMIT_EXCEEDED);
    CHECK(sorane_library_search(catalog, sizeof(catalog) / sizeof(catalog[0]),
                                "", 0u, SORANE_LIBRARY_SEARCH_MAX_RESULTS + 1u, &result)
          == SORANE_LIBRARY_SEARCH_LIMIT_EXCEEDED);
    CHECK(sorane_library_search(too_many, SORANE_LIBRARY_SEARCH_MAX_ITEMS + 1u,
                                "", 0u, 1u, &result)
          == SORANE_LIBRARY_SEARCH_LIMIT_EXCEEDED);
    CHECK(sorane_library_search(duplicate_id, 2u, "", 0u, 2u, &result)
          == SORANE_LIBRARY_SEARCH_INVALID_CATALOG);
    CHECK(sorane_library_search(&overlong_label, 1u, "", 0u, 1u, &result)
          == SORANE_LIBRARY_SEARCH_INVALID_CATALOG);
}

int main(void)
{
    memset(long_label, 'L', sizeof(long_label));
    test_duplicate_titles_keep_distinct_ids();
    test_duplicate_artist_names_keep_distinct_ids();
    test_ascii_case_insensitivity_and_empty_query();
    test_no_results_and_utf8_bytes_are_preserved();
    test_result_limit_and_long_label();
    test_invalid_bounds_are_rejected();

    if (failures != 0) {
        (void)fprintf(stderr, "%d search fixture check(s) failed\n", failures);
        return EXIT_FAILURE;
    }
    (void)puts("Sorane catalog search fixtures: PASS");
    return EXIT_SUCCESS;
}
