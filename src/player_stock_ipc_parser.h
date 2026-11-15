#ifndef SORANE_PLAYER_STOCK_IPC_PARSER_H
#define SORANE_PLAYER_STOCK_IPC_PARSER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The pinned community source documents an 8192-byte mq_msgsize. Treat this as
 * a strict parser ceiling, not proof of the target device's queue attributes. */
#define SORANE_STOCK_IPC_HEADER_SIZE 8u
#define SORANE_STOCK_IPC_MAX_FRAME 8192u
#define SORANE_STOCK_IPC_MAX_PAYLOAD \
    (SORANE_STOCK_IPC_MAX_FRAME - SORANE_STOCK_IPC_HEADER_SIZE)

typedef enum {
    SORANE_STOCK_IPC_OK = 0,
    SORANE_STOCK_IPC_NEED_MORE,
    SORANE_STOCK_IPC_INVALID_ARGUMENT,
    SORANE_STOCK_IPC_INVALID_HEADER,
    SORANE_STOCK_IPC_INVALID_LENGTH,
    SORANE_STOCK_IPC_FRAME_TOO_LARGE,
    SORANE_STOCK_IPC_OUTPUT_TOO_SMALL,
    SORANE_STOCK_IPC_INVALID_UTF8
} sorane_stock_ipc_result_t;

typedef struct {
    char tag[5];
    const uint8_t *payload;
    size_t payload_size;
    size_t frame_size;
} sorane_stock_ipc_frame_t;

/* Incremental framing state. Reset it at every transport/queue epoch boundary. */
typedef struct {
    uint8_t bytes[SORANE_STOCK_IPC_MAX_FRAME];
    size_t used;
    size_t expected;
    bool failed;
} sorane_stock_ipc_parser_t;

void sorane_stock_ipc_parser_init(sorane_stock_ipc_parser_t *parser);
void sorane_stock_ipc_parser_reset(sorane_stock_ipc_parser_t *parser);

/* Feed a partial or complete byte sequence. On OK, out points into parser and
 * remains valid until the next feed/reset. Consumes at most one frame; caller
 * may feed the remaining input again. Unknown tags are returned unchanged. */
sorane_stock_ipc_result_t sorane_stock_ipc_parser_feed(
    sorane_stock_ipc_parser_t *parser, const uint8_t *input, size_t input_size,
    size_t *consumed, sorane_stock_ipc_frame_t *out);

/* Synthetic-fixture-only serializer. Restricts tags to documented player to UI
 * report prefixes; it cannot encode /player commands. Never opens a queue. */
sorane_stock_ipc_result_t sorane_stock_ipc_serialize_fixture_report(
    const char tag[4], const uint8_t *payload, size_t payload_size,
    uint8_t *output, size_t output_capacity, size_t *output_size);

/* No stock transport or player adapter is admitted by this source-only issue. */
bool sorane_stock_ipc_adapter_available(void);

/* Copy a bounded UTF-8 field into NUL-terminated storage. Rejects malformed
 * UTF-8 and embedded NUL; truncation occurs only between code points. */
sorane_stock_ipc_result_t sorane_stock_ipc_copy_utf8(
    const uint8_t *input, size_t input_size, char *output,
    size_t output_capacity, size_t *output_size);

#endif
