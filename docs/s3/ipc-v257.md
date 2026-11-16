# `stock-ipc-v257` evidence and capability matrix

Status: source-only research and synthetic parser fixtures. **V2.57 live IPC is
UNKNOWN / NOT RUN.** Nothing here establishes a device connection, V2.57 ABI,
queue permission, player behavior, or safe command semantics.

The parser in `src/player_stock_ipc_parser.*` is Sorane-original and framing-only.
It neither opens POSIX queues nor dispatches payloads into `src/player.h`. Its
8192-byte ceiling follows a pinned V2.09 reverse-engineering catalogue statement
about that source's `/player` `mq_msgsize`; the limit is a defensive parser bound,
not a V2.57 queue-size claim. Unknown tags remain opaque. JSON decoding, queue
recreation policy, snapshots, position, queue contents, and stock player ops are
not enabled pending exact variant evidence.

## Evidence matrix

| Capability / frame | Evidence and exact source | Variant | Confidence | Sorane status |
| --- | --- | --- | --- | --- |
| Framing: four ASCII tag bytes, four hex total-length bytes; length includes the header | `b0hemia/diskOS@53a9cc512d7aec766fd7c5e304e78cac6ca9b7d3`, [`docs/COMMAND_MAP.md` lines 1–8](https://github.com/b0hemia/diskOS/blob/53a9cc512d7aec766fd7c5e304e78cac6ca9b7d3/docs/COMMAND_MAP.md); [`docs/RE_CATALOGUE.md` lines 18–39](https://github.com/b0hemia/diskOS/blob/53a9cc512d7aec766fd7c5e304e78cac6ca9b7d3/docs/RE_CATALOGUE.md) | V2.09 description | Documented community source | Implemented as generic bounded framing; no player connection |
| Queue direction `/player` UI→player and `/ui` player→UI; cited max message size 8192 | `b0hemia/diskOS@53a9cc512d7aec766fd7c5e304e78cac6ca9b7d3`, [`docs/RE_CATALOGUE.md` lines 18–39](https://github.com/b0hemia/diskOS/blob/53a9cc512d7aec766fd7c5e304e78cac6ca9b7d3/docs/RE_CATALOGUE.md) | V2.09 description | Documented community source | Queue names are recorded as research only; queue APIs absent |
| `a644` now-playing JSON | `b0hemia/diskOS@53a9cc512d7aec766fd7c5e304e78cac6ca9b7d3`, [`docs/RE_CATALOGUE.md` lines 182–228](https://github.com/b0hemia/diskOS/blob/53a9cc512d7aec766fd7c5e304e78cac6ca9b7d3/docs/RE_CATALOGUE.md) | V2.09 description | Documented community source | Payload opaque; synthetic framing fixture only |
| Compact `a1` position and `a2` state reports | Same pinned [`docs/RE_CATALOGUE.md` lines 182–228](https://github.com/b0hemia/diskOS/blob/53a9cc512d7aec766fd7c5e304e78cac6ca9b7d3/docs/RE_CATALOGUE.md) says diskOS consumes these compact reports; full tag/payload layouts are not specified there | V2.09 description; exact wire unclear | Documented mention, field semantics incomplete | No payload decoding or snapshot mapping |
| `a714` volume report; stock UI table also lists `a715` volume/UAC update | Same pinned [`docs/RE_CATALOGUE.md` lines 182–228](https://github.com/b0hemia/diskOS/blob/53a9cc512d7aec766fd7c5e304e78cac6ca9b7d3/docs/RE_CATALOGUE.md); second independent source [`zmd22/diskos-disco@8707260f35fd77a90f0461ef6026b2bb6c461b5b/docs/COMMAND_MAP.md`](https://github.com/zmd22/diskos-disco/blob/8707260f35fd77a90f0461ef6026b2bb6c461b5b/docs/COMMAND_MAP.md) calls out `a714` | V2.09 community descriptions; variant disagreement remains | Documented reports, exact variant behavior unresolved | No payload decoding; both tags are accepted by generic parser |
| Read-only queue snapshot / entries | Neither pinned catalogue gives a bounded stable read-only queue report contract suitable for Sorane's snapshot API | V2.09 / V2.40 / V2.57 | Unknown | Unimplemented |
| Connection, timeout, player restart, queue recreation | Pinned [`b0hemia/diskOS/ui/ipc.c` at line 1](https://github.com/b0hemia/diskOS/blob/53a9cc512d7aec766fd7c5e304e78cac6ca9b7d3/ui/ipc.c) and [`zmd22/diskos-disco/ui/ipc.c` at line 1](https://github.com/zmd22/diskos-disco/blob/8707260f35fd77a90f0461ef6026b2bb6c461b5b/ui/ipc.c) discuss queue descriptor identity/reopen recovery; these are community implementations, not stock protocol observations. Each source has `SPDX-License-Identifier: GPL-3.0-or-later` on line 1. | Community implementations; not V2.57 live evidence | Documented implementation approach only | No recovery/transport code reused or implemented |
| Any V2.57 live message, queue permissions, or command | No V2.57 Lab observation was performed for this issue | V2.57 | **UNKNOWN / NOT RUN** | Adapter unavailable; all stock ops disabled |

The serializer is named and constrained to **synthetic fixture reports** (`a644`,
`a714`) and cannot encode command tags. `sorane_stock_ipc_adapter_available()`
returns false. No transport writer exists. This is an intentional capability gate,
not a claim that these fixture tags have been live-validated on V2.57.

## Licensing and provenance

The referenced upstream `ui/ipc.c` files at the exact commits above each have a
GPL-3.0-or-later SPDX header. This work uses them only as cited research evidence;
no source or assets were copied or adapted. The parser and fixtures are newly
written for Sorane from the issue's wire-format description. Repository-level
licenses do not override the licensing header on those individual source files.

## Synthetic checks

`src/player_stock_ipc_parser_test.c` covers total-length semantics, hex parsing,
partial header/body input, unknown tags, undersized/oversized declarations,
reset across a partial old frame, report-only fixture serialization, and bounded
UTF-8/NUL handling. Its always-active `CHECK` evaluates each expression in both
Debug and Release builds, including builds that define `NDEBUG`.

Run the standalone fixture project from the repository root. With Visual Studio
and CMake available on Windows, configure/build/run both configurations:

```powershell
cmake -S tools/stock-ipc-fixture -B build/stock-ipc-fixture-msvc
cmake --build build/stock-ipc-fixture --config Debug
ctest --test-dir build/stock-ipc-fixture -C Debug --output-on-failure
cmake --build build/stock-ipc-fixture --config Release
ctest --test-dir build/stock-ipc-fixture -C Release --output-on-failure
```

On Linux with a native C compiler:

```sh
cmake -S tools/stock-ipc-fixture -B build/stock-ipc-fixture-linux-debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/stock-ipc-fixture-linux-debug
ctest --test-dir build/stock-ipc-fixture-linux-debug --output-on-failure
cmake -S tools/stock-ipc-fixture -B build/stock-ipc-fixture-linux-release -DCMAKE_BUILD_TYPE=Release
cmake --build build/stock-ipc-fixture-linux-release
ctest --test-dir build/stock-ipc-fixture-linux-release --output-on-failure
```

These commands build only the parser and synthetic fixture. They do not open
queues or exercise a live player, firmware, QEMU, or device; V2.57 remains
**UNKNOWN / NOT RUN**.
