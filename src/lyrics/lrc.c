#include "lrc.h"

#include <stdlib.h>
#include <string.h>

typedef struct lrc_entry {
    uint64_t time_ms;
    size_t text_offset;
    size_t text_length;
    size_t order;
} lrc_entry;

struct sorane_lrc_document {
    sorane_lrc_status status;
    size_t count;
    size_t text_offset;
    lrc_entry entries[];
};

static int valid_utf8(const unsigned char *s, size_t n)
{
    size_t i = 0;
    while (i < n) {
        unsigned char c = s[i++];
        uint32_t cp;
        size_t extra;
        if (c < 0x80u) continue;
        if (c >= 0xc2u && c <= 0xdfu) { cp = c & 0x1fu; extra = 1; }
        else if (c >= 0xe0u && c <= 0xefu) { cp = c & 0x0fu; extra = 2; }
        else if (c >= 0xf0u && c <= 0xf4u) { cp = c & 0x07u; extra = 3; }
        else return 0;
        if (extra > n - i) return 0;
        while (extra-- != 0) {
            unsigned char d = s[i++];
            if ((d & 0xc0u) != 0x80u) return 0;
            cp = (cp << 6) | (d & 0x3fu);
        }
        if (cp < 0x80u || (cp < 0x800u && c >= 0xe0u) ||
            (cp < 0x10000u && c >= 0xf0u) || cp > 0x10ffffu ||
            (cp >= 0xd800u && cp <= 0xdfffu)) return 0;
    }
    return 1;
}

static int digits(const unsigned char *s, size_t end, size_t *p,
                  uint64_t *value, size_t min_count, size_t max_count)
{
    size_t start = *p, count = 0;
    uint64_t v = 0;
    while (*p < end && s[*p] >= '0' && s[*p] <= '9') {
        unsigned d = (unsigned)(s[*p] - '0');
        if (v > (UINT64_MAX - d) / 10u) return 0;
        v = v * 10u + d;
        ++*p;
        ++count;
    }
    if (*p == start || count < min_count || count > max_count) return 0;
    *value = v;
    return 1;
}

static int parse_timestamp(const unsigned char *s, size_t start, size_t end,
                           uint64_t *time_ms)
{
    size_t p = start;
    uint64_t minutes, seconds, fraction;
    size_t fraction_digits;
    if (!digits(s, end, &p, &minutes, 2, 18) || p >= end || s[p++] != ':' ||
        !digits(s, end, &p, &seconds, 2, 2) || seconds > 59u ||
        p >= end || s[p++] != '.') return 0;
    if (!digits(s, end, &p, &fraction, 2, 3) || p != end) return 0;
    /* Fraction width is two or three; recover it from the final token. */
    {
        size_t dot = start;
        while (dot < end && s[dot] != '.') ++dot;
        fraction_digits = end - dot - 1u;
    }
    if (fraction_digits == 2u) fraction *= 10u;
    if (minutes > (UINT64_MAX - seconds * 1000u - fraction) / 60000u) return 0;
    *time_ms = minutes * 60000u + seconds * 1000u + fraction;
    return 1;
}

static int parse_offset(const unsigned char *s, size_t start, size_t end,
                        int64_t *offset)
{
    static const char key[] = "[offset:";
    size_t p, digits_start;
    int negative;
    uint64_t value = 0;
    if (end - start < sizeof(key) || memcmp(s + start, key, sizeof(key) - 1u) != 0 ||
        s[end - 1u] != ']') return 0;
    p = start + sizeof(key) - 1u;
    if (p >= end - 1u || (s[p] != '+' && s[p] != '-')) return -1;
    negative = s[p++] == '-';
    digits_start = p;
    while (p < end - 1u && s[p] >= '0' && s[p] <= '9') {
        unsigned d = (unsigned)(s[p++] - '0');
        if (value > (uint64_t)(INT64_MAX - d) / 10u) return -1;
        value = value * 10u + d;
    }
    if (p == digits_start || p != end - 1u) return -1;
    *offset = negative ? -(int64_t)value : (int64_t)value;
    return 1;
}

static int standard_metadata(const unsigned char *s, size_t start, size_t end)
{
    if (end - start < 5u || s[start] != '[' || s[end - 1u] != ']') return 0;
    return (s[start + 1u] == 't' && s[start + 2u] == 'i' && s[start + 3u] == ':') ||
           (s[start + 1u] == 'a' && s[start + 2u] == 'r' && s[start + 3u] == ':') ||
           (s[start + 1u] == 'a' && s[start + 2u] == 'l' && s[start + 3u] == ':') ||
           (s[start + 1u] == 'b' && s[start + 2u] == 'y' && s[start + 3u] == ':');
}

static int compare_entry(const void *a, const void *b)
{
    const lrc_entry *left = (const lrc_entry *)a;
    const lrc_entry *right = (const lrc_entry *)b;
    if (left->time_ms < right->time_ms) return -1;
    if (left->time_ms > right->time_ms) return 1;
    return left->order < right->order ? -1 : left->order > right->order;
}

static int scan_line(const unsigned char *s, size_t start, size_t end,
                     int64_t *offset, lrc_entry *entries, size_t *count,
                     size_t text_base, size_t order_base, int *malformed)
{
    size_t p = start, text_start = start, local_count = 0;
    int metadata = 0;
    if (end > start && s[end - 1u] == '\r') --end;
    while (p < end && s[p] == '[') {
        size_t close = p + 1u;
        while (close < end && s[close] != ']') ++close;
        if (close == end) { *malformed = 1; break; }
        {
            int result = parse_offset(s, p, close + 1u, offset);
            if (result != 0) {
                if (result < 0) *malformed = 1;
                metadata = 1;
                p = close + 1u;
                text_start = p;
                continue;
            }
        }
        if (standard_metadata(s, p, close + 1u)) {
            metadata = 1;
            p = close + 1u;
            text_start = p;
            continue;
        }
        {
            uint64_t time;
            if (parse_timestamp(s, p + 1u, close, &time)) {
                if (*count + local_count >= SORANE_LRC_MAX_ENTRIES) return -1;
                ++local_count;
            } else {
                *malformed = 1;
            }
        }
        p = close + 1u;
        text_start = p;
    }
    if (metadata && local_count == 0u) return 0;
    if (*count + local_count > SORANE_LRC_MAX_ENTRIES) return -1;
    if (entries != NULL) {
        size_t write_index = 0u;
        p = start;
        while (p < text_start && s[p] == '[') {
            size_t close = p + 1u;
            uint64_t time;
            int64_t ignored_offset = 0;
            while (close < end && s[close] != ']') ++close;
            if (close >= end) break;
            if (parse_offset(s, p, close + 1u, &ignored_offset) == 0 &&
                !standard_metadata(s, p, close + 1u) &&
                parse_timestamp(s, p + 1u, close, &time)) {
                lrc_entry *entry = &entries[*count + write_index];
                entry->time_ms = time;
                entry->text_offset = text_base + text_start;
                entry->text_length = end - text_start;
                entry->order = order_base + write_index;
                ++write_index;
            }
            p = close + 1u;
        }
    }
    *count += local_count;
    return 0;
}

sorane_lrc_status sorane_lrc_parse(const void *utf8, size_t length,
                                   sorane_lrc_document **out_document)
{
    const unsigned char *input = (const unsigned char *)utf8;
    size_t start = 0, pos, count = 0, order = 0, allocation, line_count;
    int64_t offset = 0, global_offset;
    int malformed = 0;
    sorane_lrc_document *doc;
    unsigned char *text;
    if (out_document != NULL) *out_document = NULL;
    if (utf8 == NULL || out_document == NULL) return SORANE_LRC_UNAVAILABLE;
    if (length > SORANE_LRC_MAX_INPUT_BYTES) return SORANE_LRC_INVALID;
    if (length >= 3u && input[0] == 0xefu && input[1] == 0xbbu && input[2] == 0xbfu)
        start = 3u;
    if (!valid_utf8(input + start, length - start)) return SORANE_LRC_INVALID;
    if (start == length) return SORANE_LRC_EMPTY;

    pos = start;
    line_count = 0u;
    while (pos < length) {
        size_t line_start = pos;
        if (line_count == SORANE_LRC_MAX_LINES) return SORANE_LRC_INVALID;
        ++line_count;
        while (pos < length && input[pos] != '\n') ++pos;
        if (scan_line(input, line_start, pos, &offset, NULL, &count, 0u,
                      order, &malformed) != 0) return SORANE_LRC_INVALID;
        order = count;
        if (pos < length) ++pos;
    }
    if (count == 0u || malformed) return SORANE_LRC_INVALID;
    /* The first scan resolves and validates the document-wide directive. */
    global_offset = offset;
    if (count > (SIZE_MAX - sizeof(*doc) - length - 1u) / sizeof(lrc_entry))
        return SORANE_LRC_INVALID;
    allocation = sizeof(*doc) + count * sizeof(lrc_entry) + length + 1u;
    doc = (sorane_lrc_document *)malloc(allocation);
    if (doc == NULL) return SORANE_LRC_INVALID;
    doc->status = SORANE_LRC_VALID;
    doc->count = 0u;
    doc->text_offset = sizeof(*doc) + count * sizeof(lrc_entry);
    text = (unsigned char *)doc + doc->text_offset;
    memcpy(text, input, length);
    text[length] = 0u;
    pos = start;
    count = 0u;
    order = 0u;
    malformed = 0;
    offset = 0;
    while (pos < length) {
        size_t line_start = pos;
        while (pos < length && input[pos] != '\n') ++pos;
        (void)scan_line(input, line_start, pos, &offset, doc->entries, &count,
                        doc->text_offset, order, &malformed);
        order = count;
        if (pos < length) ++pos;
    }
    for (pos = 0; pos < count; ++pos) {
        uint64_t value = doc->entries[pos].time_ms;
        if (global_offset < 0) {
            uint64_t magnitude = (uint64_t)(-(global_offset + 1)) + 1u;
            if (value < magnitude) { free(doc); return SORANE_LRC_INVALID; }
            value -= magnitude;
        } else {
            if (value > UINT64_MAX - (uint64_t)global_offset) { free(doc); return SORANE_LRC_INVALID; }
            value += (uint64_t)global_offset;
        }
        doc->entries[pos].time_ms = value;
    }
    qsort(doc->entries, count, sizeof(doc->entries[0]), compare_entry);
    doc->count = count;
    *out_document = doc;
    return SORANE_LRC_VALID;
}

void sorane_lrc_free(sorane_lrc_document *document) { free(document); }

sorane_lrc_status sorane_lrc_document_status(const sorane_lrc_document *document)
{
    return document == NULL ? SORANE_LRC_UNAVAILABLE : document->status;
}

size_t sorane_lrc_entry_count(const sorane_lrc_document *document)
{
    return document == NULL ? 0u : document->count;
}

static sorane_lrc_line line_at(const sorane_lrc_document *document, size_t index)
{
    const lrc_entry *entry = &document->entries[index];
    const char *text = (const char *)document;
    sorane_lrc_line line = {
        text + entry->text_offset, entry->text_length, entry->time_ms
    };
    return line;
}

sorane_lrc_window sorane_lrc_window_at(const sorane_lrc_document *document,
                                      uint64_t elapsed_ms)
{
    sorane_lrc_window window = {0};
    size_t low = 0u, high;
    if (document == NULL) return window;
    high = document->count;
    while (low < high) {
        size_t mid = low + (high - low) / 2u;
        if (document->entries[mid].time_ms <= elapsed_ms) low = mid + 1u;
        else high = mid;
    }
    if (low > 1u) window.previous = line_at(document, low - 2u);
    if (low > 0u) window.active = line_at(document, low - 1u);
    if (low < document->count) window.next = line_at(document, low);
    return window;
}

const char *sorane_lrc_active_line(const sorane_lrc_document *document,
                                  uint64_t elapsed_ms, size_t *line_length,
                                  uint64_t *timestamp_ms)
{
    sorane_lrc_line line = sorane_lrc_window_at(document, elapsed_ms).active;
    if (line_length != NULL) *line_length = line.length;
    if (timestamp_ms != NULL) *timestamp_ms = line.timestamp_ms;
    return line.text;
}
