#include "../../src/lyrics/lrc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); ++failures; \
} } while (0)

static void check_line(const sorane_lrc_document *doc, uint64_t at,
                       const char *expected, uint64_t expected_time)
{
    size_t length = 999u;
    uint64_t timestamp = UINT64_MAX;
    const char *line = sorane_lrc_active_line(doc, at, &length, &timestamp);
    CHECK(line != NULL);
    if (line != NULL) {
        CHECK(length == strlen(expected));
        CHECK(memcmp(line, expected, length) == 0);
        CHECK(timestamp == expected_time);
    }
}

static void test_formats_and_offsets(void)
{
    static const unsigned char bytes[] =
        "\xef\xbb\xbf[00:02.00][00:01.000]你好\r\n[offset:+250]\n"
        "[00:03.50]café\n[00:04.000]tail";
    sorane_lrc_document *doc = NULL;
    CHECK(sorane_lrc_parse(bytes, sizeof(bytes) - 1u, &doc) == SORANE_LRC_VALID);
    CHECK(doc != NULL);
    CHECK(sorane_lrc_entry_count(doc) == 4u);
    CHECK(sorane_lrc_active_line(doc, 1249u, NULL, NULL) == NULL);
    check_line(doc, 1250u, "你好", 1250u);
    check_line(doc, 2250u, "你好", 2250u);
    check_line(doc, 3750u, "café", 3750u);
    check_line(doc, 4250u, "tail", 4250u);
    sorane_lrc_free(doc);

    {
        static const char before[] = "[offset:+100]\n[00:01.00]line";
        static const char after[] = "[00:01.00]line\n[offset:+250]";
        static const char negative_after[] = "[00:01.00]line\n[offset:-250]";
        static const char underflow_after[] = "[00:00.00]line\n[offset:-1]";
        doc = NULL;
        CHECK(sorane_lrc_parse(before, sizeof(before) - 1u, &doc) == SORANE_LRC_VALID);
        check_line(doc, 1100u, "line", 1100u);
        sorane_lrc_free(doc);
        doc = NULL;
        CHECK(sorane_lrc_parse(after, sizeof(after) - 1u, &doc) == SORANE_LRC_VALID);
        check_line(doc, 1250u, "line", 1250u);
        sorane_lrc_free(doc);
        doc = NULL;
        CHECK(sorane_lrc_parse(negative_after, sizeof(negative_after) - 1u, &doc) ==
              SORANE_LRC_VALID);
        check_line(doc, 750u, "line", 750u);
        sorane_lrc_free(doc);
        doc = NULL;
        CHECK(sorane_lrc_parse(underflow_after, sizeof(underflow_after) - 1u, &doc) ==
              SORANE_LRC_INVALID);
        CHECK(doc == NULL);
    }
}

static void test_standard_metadata(void)
{
    static const char headers[] =
        "[ti:Girl is Ghost]\n[ar:Scandal]\n[al:ECHO]\n[by:Sorane]\n"
        "[00:01.00]first lyric";
    static const char mixed[] =
        "[ti:Title]\n[00:01.00]before offset\n"
        "[ar:Artist][offset:+250]\n[al:Album][00:02.00]after offset";
    static const char malformed_time[] =
        "[ti:Title]\n[00:01.00]valid line\n[00:60.00]invalid line";
    static const char unknown_metadata[] =
        "[xx:Unsupported]\n[00:01.00]line";
    static const char unsigned_offset[] = "[offset:500]\n[00:01.00]line";
    sorane_lrc_document *doc = NULL;

    CHECK(sorane_lrc_parse(headers, sizeof(headers) - 1u, &doc) == SORANE_LRC_VALID);
    CHECK(sorane_lrc_entry_count(doc) == 1u);
    check_line(doc, 1000u, "first lyric", 1000u);
    sorane_lrc_free(doc);

    doc = NULL;
    CHECK(sorane_lrc_parse(mixed, sizeof(mixed) - 1u, &doc) == SORANE_LRC_VALID);
    CHECK(sorane_lrc_entry_count(doc) == 2u);
    check_line(doc, 1250u, "before offset", 1250u);
    check_line(doc, 2250u, "after offset", 2250u);
    sorane_lrc_free(doc);

    doc = NULL;
    CHECK(sorane_lrc_parse(malformed_time, sizeof(malformed_time) - 1u, &doc) ==
          SORANE_LRC_INVALID);
    CHECK(doc == NULL);
    CHECK(sorane_lrc_parse(unknown_metadata, sizeof(unknown_metadata) - 1u, &doc) ==
          SORANE_LRC_INVALID);
    CHECK(doc == NULL);
    CHECK(sorane_lrc_parse(unsigned_offset, sizeof(unsigned_offset) - 1u, &doc) ==
          SORANE_LRC_INVALID);
    CHECK(doc == NULL);
}

static void test_states_and_malformed(void)
{
    sorane_lrc_document *doc = NULL;
    static const char malformed[] = "[00:60.00]bad";
    static const char overflow[] = "[999999999999999999:00.00]bad";
    static const char invalid_utf8[] = { '[', '0', '0', ':', '0', '1', '.', '0', '0', ']', (char)0xc0 };
    CHECK(sorane_lrc_parse(NULL, 1u, &doc) == SORANE_LRC_UNAVAILABLE);
    CHECK(doc == NULL);
    CHECK(sorane_lrc_parse("", 0u, &doc) == SORANE_LRC_EMPTY);
    CHECK(doc == NULL);
    CHECK(sorane_lrc_parse("\xef\xbb\xbf", 3u, &doc) == SORANE_LRC_EMPTY);
    CHECK(sorane_lrc_parse(malformed, sizeof(malformed) - 1u, &doc) == SORANE_LRC_INVALID);
    CHECK(sorane_lrc_parse(overflow, sizeof(overflow) - 1u, &doc) == SORANE_LRC_INVALID);
    CHECK(sorane_lrc_parse(invalid_utf8, sizeof(invalid_utf8), &doc) == SORANE_LRC_INVALID);
    CHECK(doc == NULL);
    CHECK(sorane_lrc_document_status(NULL) == SORANE_LRC_UNAVAILABLE);
    CHECK(sorane_lrc_entry_count(NULL) == 0u);
}

static void test_order_lookup_and_limits(void)
{
    static const char source[] = "[00:02.00]late\n[00:01.00]first\n[00:01.00]tie\n";
    sorane_lrc_document *doc = NULL;
    size_t len = 0u;
    const char *line;
    char *large;
    size_t i, used = 0u;
    CHECK(sorane_lrc_parse(source, sizeof(source) - 1u, &doc) == SORANE_LRC_VALID);
    CHECK(sorane_lrc_entry_count(doc) == 3u);
    check_line(doc, 1000u, "tie", 1000u);
    check_line(doc, 2000u, "late", 2000u);
    line = sorane_lrc_active_line(doc, 2000u, &len, NULL);
    CHECK(line != NULL && len == 4u);
    sorane_lrc_free(doc);
    doc = NULL;
    {
        static const char underflow[] = "[00:00.00][offset:-1]underflow";
        static const char offset_overflow[] =
            "[160000000000000:00.00][offset:+9223372036854775807]overflow";
        CHECK(sorane_lrc_parse(underflow, sizeof(underflow) - 1u, &doc) ==
              SORANE_LRC_INVALID);
        CHECK(sorane_lrc_parse(offset_overflow, sizeof(offset_overflow) - 1u, &doc) ==
              SORANE_LRC_INVALID);
    }
    CHECK(doc == NULL);

    large = (char *)malloc(SORANE_LRC_MAX_INPUT_BYTES + 1u);
    CHECK(large != NULL);
    if (large == NULL) return;
    memset(large, ' ', SORANE_LRC_MAX_INPUT_BYTES + 1u);
    memcpy(large, "[00:00.00]", 10u);
    large[SORANE_LRC_MAX_INPUT_BYTES] = '\0';
    CHECK(sorane_lrc_parse(large, SORANE_LRC_MAX_INPUT_BYTES, &doc) == SORANE_LRC_VALID);
    sorane_lrc_free(doc);
    doc = NULL;
    CHECK(sorane_lrc_parse(large, SORANE_LRC_MAX_INPUT_BYTES + 1u, &doc) == SORANE_LRC_INVALID);

    memcpy(large, "[00:00.00]\n", 11u);
    used = 11u;
    for (i = 0u; i < SORANE_LRC_MAX_LINES - 1u; ++i) {
        memcpy(large + used, "x\n", 2u);
        used += 2u;
    }
    CHECK(sorane_lrc_parse(large, used, &doc) == SORANE_LRC_VALID);
    sorane_lrc_free(doc);
    doc = NULL;
    memcpy(large + used, "x\n", 2u);
    used += 2u;
    CHECK(sorane_lrc_parse(large, used, &doc) == SORANE_LRC_INVALID);
    CHECK(doc == NULL);

    used = 0u;
    for (i = 0u; i <= SORANE_LRC_MAX_ENTRIES; ++i) {
        memcpy(large + used, "[00:00.00]", 10u);
        used += 10u;
    }
    large[used] = 'x';
    ++used;
    CHECK(sorane_lrc_parse(large, used, &doc) == SORANE_LRC_INVALID);
    CHECK(doc == NULL);
    free(large);
}

int main(void)
{
    test_formats_and_offsets();
    test_standard_metadata();
    test_states_and_malformed();
    test_order_lookup_and_limits();
    if (failures != 0) return 1;
    puts("PASS: local LRC parser fixtures");
    return 0;
}
