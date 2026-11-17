# Bounded catalog search

`src/library/search.h` and `search.c` implement a standalone C11 search engine
for immutable caller-owned catalog byte slices. The engine does not depend on
the demo catalog, UI, build system, filesystem, storage, or player.

## Contract

- Records carry a kind and stable ID; equal display names do not collapse
  distinct records. IDs must be unique within each kind.
- Search checks each record's name, artist, and album byte slices. ASCII `A-Z`
  compare case-insensitively. Every other byte compares exactly, including
  UTF-8 bytes; this is not Unicode case folding or normalization.
- Empty queries return all catalog records. No matches return `count == 0`.
- Ordering is kind (`track`, `album`, `artist`), then ID bytes ascending,
  independent of catalog input order. A caller limit can shorten the result;
  `truncated` indicates that matching records remain.
- Input is never copied or allocated. Limits are 256 records, 128 ID bytes,
  256 bytes per text field, 128 query bytes, and 32 returned records. Slice
  lengths are explicit, so labels need not be NUL-terminated.
- Oversized inputs return `SORANE_LIBRARY_SEARCH_LIMIT_EXCEEDED`; malformed
  slices, unsupported kinds, or repeated same-kind IDs return
  `SORANE_LIBRARY_SEARCH_INVALID_CATALOG`.

## Standalone fixtures

From the repository root, run:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/search/run_fixtures.ps1
```

The runner selects `clang`, `gcc`, `cc`, or `cl` from `PATH`; set `CC` to pick
one explicitly. Pass `-Sanitize` for AddressSanitizer (MSVC or GNU-compatible
compilers) and UndefinedBehaviorSanitizer (GNU-compatible compilers) when those
runtimes are available. Fixtures cover duplicate titles and artist names, maximum-length
labels, empty and unmatched queries, ASCII case matching, exact UTF-8 byte
preservation, ordering, truncation, oversized input, and duplicate IDs.
