#include "search.h"

static unsigned char fold_ascii(unsigned char value)
{
    if (value >= (unsigned char)'A' && value <= (unsigned char)'Z') {
        return (unsigned char)(value + ((unsigned char)'a' - (unsigned char)'A'));
    }
    return value;
}

static int bytes_equal(const char *left, size_t left_length,
                       const char *right, size_t right_length)
{
    size_t index;

    if (left_length != right_length) {
        return 0;
    }
    for (index = 0u; index < left_length; ++index) {
        if ((unsigned char)left[index] != (unsigned char)right[index]) {
            return 0;
        }
    }
    return 1;
}

static int bytes_compare(const char *left, size_t left_length,
                         const char *right, size_t right_length)
{
    size_t common_length = left_length < right_length ? left_length : right_length;
    size_t index;

    for (index = 0u; index < common_length; ++index) {
        unsigned char a = (unsigned char)left[index];
        unsigned char b = (unsigned char)right[index];
        if (a < b) {
            return -1;
        }
        if (a > b) {
            return 1;
        }
    }
    if (left_length < right_length) {
        return -1;
    }
    return left_length > right_length ? 1 : 0;
}

static int contains_bytes(const char *text, size_t text_length,
                          const char *query, size_t query_length)
{
    size_t start;

    if (query_length == 0u) {
        return 1;
    }
    if (query_length > text_length) {
        return 0;
    }
    for (start = 0u; start <= text_length - query_length; ++start) {
        size_t offset;
        for (offset = 0u; offset < query_length; ++offset) {
            if (fold_ascii((unsigned char)text[start + offset]) !=
                fold_ascii((unsigned char)query[offset])) {
                break;
            }
        }
        if (offset == query_length) {
            return 1;
        }
    }
    return 0;
}

static int valid_slice(const char *bytes, size_t length, size_t maximum,
                       int required)
{
    if (length > maximum || (required && length == 0u)) {
        return 0;
    }
    return length == 0u || bytes != NULL;
}

static int valid_item(const sorane_library_search_item_t *item)
{
    if ((unsigned)item->kind > (unsigned)SORANE_LIBRARY_SEARCH_ARTIST) {
        return 0;
    }
    return valid_slice(item->id, item->id_length,
                       SORANE_LIBRARY_SEARCH_MAX_ID_BYTES, 1) &&
           valid_slice(item->name, item->name_length,
                       SORANE_LIBRARY_SEARCH_MAX_TEXT_BYTES, 1) &&
           valid_slice(item->artist, item->artist_length,
                       SORANE_LIBRARY_SEARCH_MAX_TEXT_BYTES, 0) &&
           valid_slice(item->album, item->album_length,
                       SORANE_LIBRARY_SEARCH_MAX_TEXT_BYTES, 0);
}

static int catalog_is_valid(const sorane_library_search_item_t *items,
                            size_t item_count)
{
    size_t index;

    for (index = 0u; index < item_count; ++index) {
        size_t prior;
        if (!valid_item(&items[index])) {
            return 0;
        }
        for (prior = 0u; prior < index; ++prior) {
            if (items[prior].kind == items[index].kind &&
                bytes_equal(items[prior].id, items[prior].id_length,
                            items[index].id, items[index].id_length)) {
                return 0;
            }
        }
    }
    return 1;
}

static int item_matches(const sorane_library_search_item_t *item,
                        const char *query, size_t query_length)
{
    return contains_bytes(item->name, item->name_length, query, query_length) ||
           contains_bytes(item->artist, item->artist_length, query, query_length) ||
           contains_bytes(item->album, item->album_length, query, query_length);
}

static int sort_key_before(const sorane_library_search_item_t *left,
                           const sorane_library_search_item_t *right)
{
    if (left->kind != right->kind) {
        return left->kind < right->kind;
    }
    return bytes_compare(left->id, left->id_length,
                         right->id, right->id_length) < 0;
}

static int follows_key(const sorane_library_search_item_t *item,
                       const sorane_library_search_item_t *previous)
{
    return previous == NULL || sort_key_before(previous, item);
}

sorane_library_search_status_t sorane_library_search(
    const sorane_library_search_item_t *items,
    size_t item_count,
    const char *query,
    size_t query_length,
    size_t result_limit,
    sorane_library_search_result_t *result)
{
    size_t index;

    if (result == NULL) {
        return SORANE_LIBRARY_SEARCH_INVALID_ARGUMENT;
    }
    result->count = 0u;
    result->truncated = 0;
    for (index = 0u; index < SORANE_LIBRARY_SEARCH_MAX_RESULTS; ++index) {
        result->items[index] = NULL;
    }
    if ((item_count != 0u && items == NULL) ||
        (query_length != 0u && query == NULL)) {
        return SORANE_LIBRARY_SEARCH_INVALID_ARGUMENT;
    }
    if (item_count > SORANE_LIBRARY_SEARCH_MAX_ITEMS ||
        query_length > SORANE_LIBRARY_SEARCH_MAX_QUERY_BYTES ||
        result_limit > SORANE_LIBRARY_SEARCH_MAX_RESULTS) {
        return SORANE_LIBRARY_SEARCH_LIMIT_EXCEEDED;
    }
    if (!catalog_is_valid(items, item_count)) {
        return SORANE_LIBRARY_SEARCH_INVALID_CATALOG;
    }

    for (;;) {
        const sorane_library_search_item_t *previous =
            result->count == 0u ? NULL : result->items[result->count - 1u];
        const sorane_library_search_item_t *next = NULL;

        for (index = 0u; index < item_count; ++index) {
            const sorane_library_search_item_t *candidate = &items[index];
            if (item_matches(candidate, query, query_length) &&
                follows_key(candidate, previous) &&
                (next == NULL || sort_key_before(candidate, next))) {
                next = candidate;
            }
        }
        if (next == NULL) {
            break;
        }
        if (result->count == result_limit) {
            result->truncated = 1;
            break;
        }
        result->items[result->count] = next;
        ++result->count;
    }
    return SORANE_LIBRARY_SEARCH_OK;
}
