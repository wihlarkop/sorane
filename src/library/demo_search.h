#ifndef SORANE_DEMO_SEARCH_H
#define SORANE_DEMO_SEARCH_H

#include "search.h"

/* The host fixture currently has 26 entries. Fail if a larger fixture no
 * longer fits this intentionally small, caller-owned projection. */
#define SORANE_DEMO_SEARCH_CAPACITY 64u

typedef struct {
    sorane_library_search_item_t items[SORANE_DEMO_SEARCH_CAPACITY];
    size_t count;
} sorane_demo_search_catalog_t;

/* Build once per catalog lifetime. The projection borrows immutable demo
 * strings. On failure count is zero and the caller should surface the error. */
sorane_library_search_status_t sorane_demo_search_catalog_init(
    sorane_demo_search_catalog_t *catalog);

/* Use sorane_library_search(catalog.items, catalog.count, ...) to query.
 * Result entries remain valid while the projection stays at the same address
 * and is neither changed nor reinitialized. */

#endif
