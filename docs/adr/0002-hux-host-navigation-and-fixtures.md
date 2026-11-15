# ADR 0002: HUX host navigation and demo fixture contracts

- **Status:** Accepted for HUX-00 contract freeze
- **Date:** 2026-11-16
- **Scope:** Firmware-free host UI extensions in HUX-01 through HUX-04

## Context

HUX adds a Home carousel, an artwork-first view with timed demo lyrics, and
read-only demo collections. Their screen work is intentionally separated from
the final shell integration. The existing S2 player API remains the only source
of current track, playback position, capabilities, and transport actions.

## Decisions

### Routes and ownership

`src/ui_shared.h` is the shared route/context contract. Existing numeric values
for Now Playing, Library, Queue, and Menu stay unchanged; HUX destinations are
appended. A screen requests navigation through `context->navigate` and never
changes shell state directly. The shell owns route history, Menu/Escape routing,
keyboard focus groups, and refresh scheduling. A screen owns gestures that begin
inside its content: Home owns horizontal carousel drag; Artwork Focus owns
vertical lyric reveal/hide; Library retains its existing hold-and-slide scrub.
Escape and explicit Back controls request the owning screen's documented
destination. Lyrics is a route identifier for integration, while its HUX-02
presentation is an overlay/state within Artwork Focus rather than a new screen
module.

The callback is synchronous and `user_data` belongs to the shell for the full
UI lifetime. Screen code may copy the callback/context, but must not retain
stack-backed data or bypass `navigate` to reach shell internals.

### Playback state

`context->player` remains the source of truth. Screens may read a fresh
`sorane_player_snapshot_t` when created or refreshed. The shell integration
compares snapshot revisions and refreshes the active screen on player changes;
screen-local timers must not invent playback state. Transport and track
selection use the existing `sorane_player_*` functions. No new player methods,
device capability claims, or IPC behavior are introduced here.

### Demo lyrics fixture

`src/demo_lyrics.h` exposes deterministic, read-only rows keyed by stable track
ID. Each track distinguishes `ABSENT` (no fixture), `EMPTY` (known fixture with
no lines), and `AVAILABLE` (one or more timed lines). Timestamps are
milliseconds from track start, nondecreasing, and bounded by the S2 track
duration when one is known. Text is static UTF-8, NUL-terminated fixture data;
no filesystem, network, persistence, or copyrighted lyrics are involved.

### Demo collections fixture

`src/demo_collections.h` exposes deterministic, read-only Favorites, playlist,
and Album Artist rows plus stable track IDs. It does not model persistence or
mutations: the UI must label these as demo data. Titles are display values, not
identity; selection uses IDs. Empty collections and duplicate/non-Latin display
strings are valid fixture cases.

### Screen contracts and stubs

`src/screens.h` declares paired create/refresh entry points for Home, Artwork
Focus, and Library Extras, matching the existing screens. HUX-00 adds inert
compiled stubs for these screens and fixture APIs. They are not registered as
enabled routes or presented as implemented UI before HUX-04. `CMakeLists.txt`
includes each stub so later feature branches can replace their reserved files
without changing shared build configuration.

## Consequences

- HUX-01 owns only `src/screens/home.c`.
- HUX-02 owns only `src/screens/artwork_focus.c` and `src/demo_lyrics.c`.
- HUX-03 owns only `src/screens/library_extras.c` and `src/demo_collections.c`.
- HUX-04 owns legacy-screen changes, shell wiring, menu entry, and any necessary
  contract revision after all three feature PRs are merged.
- This ADR and the shared headers/CMake remain the HUX-00 single-writer surface.
- A successful host build or SDL smoke check says nothing about MIPS, stock
  `mq_player`, firmware, QEMU, or physical-device support.

