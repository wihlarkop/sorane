#include "player_stock_ipc_parser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check_failed(const char *expression, const char *file, int line) {
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", file, line, expression);
    exit(EXIT_FAILURE);
}

/* Unlike assert(), CHECK always evaluates its expression when NDEBUG is set. */
#define CHECK(...) \
    do { \
        if (!(__VA_ARGS__)) check_failed(#__VA_ARGS__, __FILE__, __LINE__); \
    } while (0)

static sorane_stock_ipc_result_t feed(sorane_stock_ipc_parser_t *parser,
                                      const uint8_t *bytes, size_t size,
                                      size_t *consumed,
                                      sorane_stock_ipc_frame_t *frame) {
    return sorane_stock_ipc_parser_feed(parser, bytes, size, consumed, frame);
}

int main(void) {
    sorane_stock_ipc_parser_t parser;
    sorane_stock_ipc_frame_t frame;
    size_t consumed = 0;
    uint8_t encoded[SORANE_STOCK_IPC_MAX_FRAME];
    size_t encoded_size = 0;
    static const uint8_t json[] = "{\"song_name\":\"synthetic\"}";
    static const uint8_t one_byte[] = {0};

    sorane_stock_ipc_parser_init(&parser);
    CHECK(!sorane_stock_ipc_adapter_available());

    /* Total length includes all eight header bytes. */
    CHECK(sorane_stock_ipc_serialize_fixture_report(
               "a644", json, sizeof(json) - 1, encoded, sizeof(encoded),
               &encoded_size) == SORANE_STOCK_IPC_OK);
    CHECK(encoded_size == SORANE_STOCK_IPC_HEADER_SIZE + sizeof(json) - 1);
    CHECK(memcmp(encoded, "a6440021", 8) == 0);
    CHECK(feed(&parser, encoded, 3, &consumed, &frame) == SORANE_STOCK_IPC_NEED_MORE);
    CHECK(consumed == 3);
    CHECK(feed(&parser, encoded + 3, 5, &consumed, &frame) == SORANE_STOCK_IPC_NEED_MORE);
    CHECK(consumed == 5);
    CHECK(feed(&parser, encoded + 8, encoded_size - 8, &consumed, &frame) ==
           SORANE_STOCK_IPC_OK);
    CHECK(consumed == encoded_size - 8);
    CHECK(strcmp(frame.tag, "a644") == 0);
    CHECK(frame.payload_size == sizeof(json) - 1);
    CHECK(memcmp(frame.payload, json, frame.payload_size) == 0);

    /* Unknown tags are retained as data, not interpreted or rejected. */
    {
        static const uint8_t unknown[] = "z9Qx0008";
        CHECK(feed(&parser, unknown, sizeof(unknown) - 1, &consumed, &frame) ==
               SORANE_STOCK_IPC_OK);
        CHECK(strcmp(frame.tag, "z9Qx") == 0);
        CHECK(frame.payload_size == 0);
    }

    /* Serializer is restricted to synthetic player-to-UI fixture reports. */
    CHECK(sorane_stock_ipc_serialize_fixture_report(
               "0201", NULL, 0, encoded, sizeof(encoded), &encoded_size) ==
           SORANE_STOCK_IPC_INVALID_HEADER);
    CHECK(sorane_stock_ipc_serialize_fixture_report(
               "a714", NULL, 0, encoded, 7, &encoded_size) ==
           SORANE_STOCK_IPC_OUTPUT_TOO_SMALL);
    CHECK(sorane_stock_ipc_serialize_fixture_report(
               "a714", one_byte, SORANE_STOCK_IPC_MAX_PAYLOAD + 1, encoded,
               sizeof(encoded), &encoded_size) == SORANE_STOCK_IPC_FRAME_TOO_LARGE);

    /* Malformed lengths, non-hex fields, and oversized declarations fail closed. */
    {
        static const uint8_t short_length[] = "a6440007";
        static const uint8_t non_hex[] = "a64400G8";
        static const uint8_t too_large[] = "a6442001";
        CHECK(feed(&parser, short_length, 8, &consumed, &frame) ==
               SORANE_STOCK_IPC_INVALID_LENGTH);
        sorane_stock_ipc_parser_reset(&parser);
        CHECK(feed(&parser, non_hex, 8, &consumed, &frame) ==
               SORANE_STOCK_IPC_INVALID_HEADER);
        sorane_stock_ipc_parser_reset(&parser);
        CHECK(feed(&parser, too_large, 8, &consumed, &frame) ==
               SORANE_STOCK_IPC_FRAME_TOO_LARGE);
    }

    /* Restart/queue epoch discards a partial stale frame before a new one. */
    {
        static const uint8_t partial[] = "a6440018old";
        static const uint8_t fresh[] = "a7140008";
        sorane_stock_ipc_parser_reset(&parser);
        CHECK(feed(&parser, partial, sizeof(partial) - 1, &consumed, &frame) ==
               SORANE_STOCK_IPC_NEED_MORE);
        sorane_stock_ipc_parser_reset(&parser);
        CHECK(feed(&parser, fresh, sizeof(fresh) - 1, &consumed, &frame) ==
               SORANE_STOCK_IPC_OK);
        CHECK(strcmp(frame.tag, "a714") == 0 && frame.payload_size == 0);
    }

    /* UTF-8 metadata copy is length bounded, rejects invalid bytes/NUL, and
     * truncates only before a whole code point. */
    {
        static const uint8_t valid[] = {'A', 0xe2, 0x9c, 0x93, 'B'};
        static const uint8_t invalid[] = {'A', 0xc0, 0x80};
        static const uint8_t embedded_nul[] = {'A', 0, 'B'};
        char text[8];
        size_t text_size = 0;
        CHECK(sorane_stock_ipc_copy_utf8(valid, sizeof(valid), text, sizeof(text),
                                         &text_size) == SORANE_STOCK_IPC_OK);
        CHECK(text_size == sizeof(valid) && memcmp(text, valid, text_size) == 0);
        CHECK(sorane_stock_ipc_copy_utf8(valid, sizeof(valid), text, 4,
                                         &text_size) == SORANE_STOCK_IPC_OUTPUT_TOO_SMALL);
        CHECK(text_size == 1 && strcmp(text, "A") == 0);
        CHECK(sorane_stock_ipc_copy_utf8(invalid, sizeof(invalid), text, sizeof(text),
                                         &text_size) == SORANE_STOCK_IPC_INVALID_UTF8);
        CHECK(sorane_stock_ipc_copy_utf8(embedded_nul, sizeof(embedded_nul), text,
                                         sizeof(text), &text_size) ==
               SORANE_STOCK_IPC_INVALID_UTF8);
    }
    return 0;
}
