# Standalone local LRC parser

`src/lyrics/lrc.h` and `src/lyrics/lrc.c` implement an original C11 parser over a caller-provided, bounded UTF-8 buffer. The module does not open files, scan media, access a device, or use external libraries. It is not connected to the UI or player.

## Bounds and results

- Input is limited to 65,536 bytes, 4,096 physical lines, and 4,096 timestamp entries.
- A successful parse allocates one block containing the document, sorted entries, and an owned copy of the input. `sorane_lrc_free` releases it.
- `NULL` input or output document pointer returns `SORANE_LRC_UNAVAILABLE`; a non-NULL zero-byte buffer (or BOM alone) returns `SORANE_LRC_EMPTY`; accepted timed lyrics return `SORANE_LRC_VALID`; oversized, invalid UTF-8, malformed timestamp, overflow, negative adjusted timestamp, or allocation failure returns `SORANE_LRC_INVALID`.
- Supported timestamps are `[mm:ss.xx]` and `[mm:ss.xxx]`. Consecutive timestamps share the text after the timestamp/metadata prefix. Standard `[ti:]`, `[ar:]`, `[al:]`, and `[by:]` tags are recognized and ignored; their values are not exposed by this parser. Unknown bracket tags are rejected, as are malformed timestamp tags. `[offset:+N]` and `[offset:-N]` adjust all timestamps by signed milliseconds, regardless of where the offset line appears; if repeated, the last valid directive applies globally. Unsigned `[offset:N]` is unsupported and rejected.
- LF, CRLF, and an optional initial UTF-8 BOM are supported. Lyric bytes are copied without transcoding. Invalid UTF-8 is rejected.
- Entries are sorted by adjusted time, preserving source order for equal times. Lookup is binary search; the latest entry at or before the requested time is active. Before the first timestamp, lookup returns `NULL`.

Malformed timestamp syntax is rejected as invalid rather than silently yielding a partial document. Untimed text lines are ignored. Blank input is distinguished from unavailable input.

## Reproducible fixtures

From the repository root, on Linux/macOS with clang or GCC:

```sh
sh tools/lyrics/run-fixtures.sh
```

This compiles C11 with `-Wall -Wextra -Wpedantic -Wconversion -Werror` and AddressSanitizer/UndefinedBehaviorSanitizer, then runs the standalone fixture executable. Set `CC` to choose a compiler.

On Windows PowerShell with clang/GCC in `PATH` (sanitizers run when their runtime DLLs are available; otherwise the warning build runs), or an MSVC developer prompt (warnings as errors):

```powershell
.\tools\lyrics\run-fixtures.ps1
```

Fixtures cover BOM, LF/CRLF, two- and three-digit fractions, multiple timestamps, standard metadata before timed lyrics, mixed metadata and signed offsets, rejected unknown metadata and unsigned offsets, malformed timestamp rejection, multibyte UTF-8, equal-time stable ordering, before/at/after lookup boundaries, unavailable/empty/invalid states, overflowing timestamps, invalid UTF-8, input-size boundaries, entry limits, offset underflow, and cleanup on successful parses.

The parser is source-only; integration, UI presentation, device storage, and real playback are outside this issue.
