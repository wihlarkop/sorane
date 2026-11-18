#ifndef SORANE_LYRICS_LRC_H
#define SORANE_LYRICS_LRC_H

#include <stddef.h>
#include <stdint.h>

/* The parser owns at most one 64 KiB input copy and 4096 timestamp entries. */
#define SORANE_LRC_MAX_INPUT_BYTES 65536u
#define SORANE_LRC_MAX_ENTRIES 4096u
#define SORANE_LRC_MAX_LINES 4096u

typedef enum sorane_lrc_status {
    SORANE_LRC_UNAVAILABLE = 0,
    SORANE_LRC_EMPTY,
    SORANE_LRC_VALID,
    SORANE_LRC_INVALID
} sorane_lrc_status;

typedef struct sorane_lrc_document sorane_lrc_document;

/* NULL/zero length is unavailable; a non-NULL zero-length buffer is empty. */
sorane_lrc_status sorane_lrc_parse(const void *utf8, size_t length,
                                   sorane_lrc_document **out_document);
void sorane_lrc_free(sorane_lrc_document *document);
sorane_lrc_status sorane_lrc_document_status(const sorane_lrc_document *document);
size_t sorane_lrc_entry_count(const sorane_lrc_document *document);

typedef struct sorane_lrc_line {
    const char *text;
    size_t length;
    uint64_t timestamp_ms;
} sorane_lrc_line;

/* Slices borrow the document and are not NUL-terminated. Missing neighbors
 * are zeroed. Before the first timestamp, only next is present. */
typedef struct sorane_lrc_window {
    sorane_lrc_line previous;
    sorane_lrc_line active;
    sorane_lrc_line next;
} sorane_lrc_window;

sorane_lrc_window sorane_lrc_window_at(const sorane_lrc_document *document,
                                      uint64_t elapsed_ms);

/* Returns the line active at elapsed_ms, or NULL before the first entry.
 * Entries are half-open intervals: the latest timestamp <= elapsed_ms wins.
 */
const char *sorane_lrc_active_line(const sorane_lrc_document *document,
                                  uint64_t elapsed_ms, size_t *line_length,
                                  uint64_t *timestamp_ms);

#endif
