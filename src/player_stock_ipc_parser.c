#include "player_stock_ipc_parser.h"

#include <string.h>

static int hex_value(uint8_t c) {
    if (c >= (uint8_t)'0' && c <= (uint8_t)'9') return (int)(c - (uint8_t)'0');
    if (c >= (uint8_t)'a' && c <= (uint8_t)'f') return (int)(c - (uint8_t)'a') + 10;
    if (c >= (uint8_t)'A' && c <= (uint8_t)'F') return (int)(c - (uint8_t)'A') + 10;
    return -1;
}

static bool tag_is_report(const char tag[4]) {
    /* Pinned RE catalogue identifies these as player-to-UI reports. This
     * allowlist is only for synthetic fixture serialization, never transport. */
    return (memcmp(tag, "a644", 4) == 0) || (memcmp(tag, "a714", 4) == 0);
}

static bool tag_char_valid(uint8_t c) {
    return (c >= (uint8_t)'0' && c <= (uint8_t)'9') ||
           (c >= (uint8_t)'A' && c <= (uint8_t)'Z') ||
           (c >= (uint8_t)'a' && c <= (uint8_t)'z');
}

static bool decode_header(sorane_stock_ipc_parser_t *parser,
                          sorane_stock_ipc_result_t *result) {
    size_t total = 0;
    for (size_t i = 0; i < 4; ++i) {
        if (!tag_char_valid(parser->bytes[i])) {
            *result = SORANE_STOCK_IPC_INVALID_HEADER;
            return false;
        }
        const int digit = hex_value(parser->bytes[4 + i]);
        if (digit < 0) {
            *result = SORANE_STOCK_IPC_INVALID_HEADER;
            return false;
        }
        total = (total * 16u) + (size_t)digit;
    }
    if (total < SORANE_STOCK_IPC_HEADER_SIZE) {
        *result = SORANE_STOCK_IPC_INVALID_LENGTH;
        return false;
    }
    if (total > SORANE_STOCK_IPC_MAX_FRAME) {
        *result = SORANE_STOCK_IPC_FRAME_TOO_LARGE;
        return false;
    }
    parser->expected = total;
    *result = SORANE_STOCK_IPC_OK;
    return true;
}

void sorane_stock_ipc_parser_init(sorane_stock_ipc_parser_t *parser) {
    if (parser != NULL) memset(parser, 0, sizeof(*parser));
}

void sorane_stock_ipc_parser_reset(sorane_stock_ipc_parser_t *parser) {
    sorane_stock_ipc_parser_init(parser);
}

sorane_stock_ipc_result_t sorane_stock_ipc_parser_feed(
    sorane_stock_ipc_parser_t *parser, const uint8_t *input, size_t input_size,
    size_t *consumed, sorane_stock_ipc_frame_t *out) {
    if (consumed != NULL) *consumed = 0;
    if (parser == NULL || consumed == NULL || out == NULL ||
        (input == NULL && input_size != 0)) {
        return SORANE_STOCK_IPC_INVALID_ARGUMENT;
    }
    if (parser->failed) return SORANE_STOCK_IPC_INVALID_HEADER;

    while (*consumed < input_size && parser->used < SORANE_STOCK_IPC_HEADER_SIZE) {
        parser->bytes[parser->used++] = input[(*consumed)++];
    }
    if (parser->used < SORANE_STOCK_IPC_HEADER_SIZE) {
        return SORANE_STOCK_IPC_NEED_MORE;
    }
    if (parser->expected == 0) {
        sorane_stock_ipc_result_t header_result;
        if (!decode_header(parser, &header_result)) {
            parser->failed = true;
            return header_result;
        }
    }
    while (*consumed < input_size && parser->used < parser->expected) {
        parser->bytes[parser->used++] = input[(*consumed)++];
    }
    if (parser->used < parser->expected) return SORANE_STOCK_IPC_NEED_MORE;

    memcpy(out->tag, parser->bytes, 4);
    out->tag[4] = '\0';
    out->payload = parser->bytes + SORANE_STOCK_IPC_HEADER_SIZE;
    out->payload_size = parser->expected - SORANE_STOCK_IPC_HEADER_SIZE;
    out->frame_size = parser->expected;

    /* Keep parser reusable for a subsequent frame. out->payload is documented
     * to remain valid only until the next feed/reset. */
    parser->used = 0;
    parser->expected = 0;
    return SORANE_STOCK_IPC_OK;
}

sorane_stock_ipc_result_t sorane_stock_ipc_serialize_fixture_report(
    const char tag[4], const uint8_t *payload, size_t payload_size,
    uint8_t *output, size_t output_capacity, size_t *output_size) {
    static const char hex[] = "0123456789ABCDEF";
    if (output_size != NULL) *output_size = 0;
    if (tag == NULL || output == NULL || output_size == NULL ||
        (payload == NULL && payload_size != 0)) {
        return SORANE_STOCK_IPC_INVALID_ARGUMENT;
    }
    if (!tag_is_report(tag)) return SORANE_STOCK_IPC_INVALID_HEADER;
    if (payload_size > SORANE_STOCK_IPC_MAX_PAYLOAD) {
        return SORANE_STOCK_IPC_FRAME_TOO_LARGE;
    }
    const size_t total = SORANE_STOCK_IPC_HEADER_SIZE + payload_size;
    if (output_capacity < total) return SORANE_STOCK_IPC_OUTPUT_TOO_SMALL;
    memcpy(output, tag, 4);
    output[4] = (uint8_t)hex[(total >> 12) & 0x0f];
    output[5] = (uint8_t)hex[(total >> 8) & 0x0f];
    output[6] = (uint8_t)hex[(total >> 4) & 0x0f];
    output[7] = (uint8_t)hex[total & 0x0f];
    if (payload_size != 0) memcpy(output + SORANE_STOCK_IPC_HEADER_SIZE, payload, payload_size);
    *output_size = total;
    return SORANE_STOCK_IPC_OK;
}

bool sorane_stock_ipc_adapter_available(void) {
    return false;
}

static bool utf8_sequence_size(const uint8_t *input, size_t remaining, size_t *size) {
    const uint8_t a = input[0];
    if (a < 0x80u) {
        *size = 1;
        return a != 0;
    }
    if (a >= 0xc2u && a <= 0xdfu) {
        if (remaining < 2 || (input[1] & 0xc0u) != 0x80u) return false;
        *size = 2;
        return true;
    }
    if (a >= 0xe0u && a <= 0xefu) {
        if (remaining < 3 || (input[1] & 0xc0u) != 0x80u ||
            (input[2] & 0xc0u) != 0x80u ||
            (a == 0xe0u && input[1] < 0xa0u) ||
            (a == 0xedu && input[1] >= 0xa0u)) return false;
        *size = 3;
        return true;
    }
    if (a >= 0xf0u && a <= 0xf4u) {
        if (remaining < 4 || (input[1] & 0xc0u) != 0x80u ||
            (input[2] & 0xc0u) != 0x80u || (input[3] & 0xc0u) != 0x80u ||
            (a == 0xf0u && input[1] < 0x90u) ||
            (a == 0xf4u && input[1] >= 0x90u)) return false;
        *size = 4;
        return true;
    }
    return false;
}

sorane_stock_ipc_result_t sorane_stock_ipc_copy_utf8(
    const uint8_t *input, size_t input_size, char *output,
    size_t output_capacity, size_t *output_size) {
    if (output_size != NULL) *output_size = 0;
    if (output == NULL || output_size == NULL || output_capacity == 0 ||
        (input == NULL && input_size != 0)) {
        return SORANE_STOCK_IPC_INVALID_ARGUMENT;
    }
    size_t read_at = 0;
    size_t written = 0;
    while (read_at < input_size) {
        size_t sequence_size = 0;
        if (!utf8_sequence_size(input + read_at, input_size - read_at, &sequence_size)) {
            output[written] = '\0';
            *output_size = written;
            return SORANE_STOCK_IPC_INVALID_UTF8;
        }
        if (sequence_size > output_capacity - written - 1) {
            output[written] = '\0';
            *output_size = written;
            return SORANE_STOCK_IPC_OUTPUT_TOO_SMALL;
        }
        memcpy(output + written, input + read_at, sequence_size);
        read_at += sequence_size;
        written += sequence_size;
    }
    output[written] = '\0';
    *output_size = written;
    return SORANE_STOCK_IPC_OK;
}
