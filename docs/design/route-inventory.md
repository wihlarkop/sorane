# Sorane route and state inventory

Inventory checked against `src/ui_shared.h`, `src/ui.c`, `src/screens.h`, the merged screen modules, demo fixtures, and the current HUX-04 Draft PR #44 diff. The distinction below keeps page routes separate from state variants and overlays.

## Merged `main` at the design base

`src/ui.c` dispatches Now Playing, Library, and Queue as pages. The route enum in `src/ui_shared.h` also reserves Menu, Home, Artwork Focus, Collections, and Lyrics. `src/screens.h` declares Home, Artwork Focus, and collection-extra modules, but describes the HUX screens as inert until integration. `src/screens/home.c`, `src/screens/artwork_focus.c`, and `src/screens/library_extras.c` contain their design-relevant behaviors and fixtures.

HUX-04 PR #44 is open and Draft. Its menu/page integration is not merged and is not edited by this design PR. The complete design set therefore documents the approved future route map while marking the exact merged-vs-Draft boundary for the implementation handoff.

## Independent pages, nested views, overlays, and variants

| Route or surface | Kind | Designed coverage | Source anchor |
| --- | --- | --- | --- |
| Home | Page | Four destinations; each of four selected states; centered route card; horizontal browse and tap/Enter open | `src/screens/home.c`; Home is wired by Draft #44 |
| Now Playing | Page | Playing, paused, active seek, long-title/metadata stress, artwork-to-focus tap, horizontal art-swipe track change | `src/screens/now_playing.c` |
| Artwork Focus | Page | Default artwork, right-edge left-swipe return, upward reveal, lyric-visible focus and downward hide | `src/screens/artwork_focus.c`; wired by Draft #44 |
| Lyrics | Presentation state in Artwork Focus | Synchronized original design fixture, known-empty, and absent/unavailable | `SORANE_DEST_LYRICS` comment in `src/ui_shared.h`; `src/demo_lyrics.c` |
| Library | Page with swipe modes | Albums, Artists, Tracks; horizontal mode swipe; alphabet hold-and-slide scrub active/cancelled/released | `src/screens/library.c` |
| Album detail | Nested Library view | Album metadata, track list, selected/playing row, right-edge left-swipe return | `LIBRARY_ALBUM_DETAIL` in `src/screens/library.c` |
| Artist detail | Nested Library view | Artist metadata, albums/tracks, selected row, right-edge left-swipe return | `LIBRARY_ARTIST_DETAIL` in `src/screens/library.c` |
| Queue | Page | Current track, populated next list, scrolled list, empty queue, unavailable state | `src/screens/queue.c` |
| Collections | Page/root view with categories | Favorites, Playlists, Album Artists; focus and selected category | `src/screens/library_extras.c`, `src/demo_collections.c`; wired by Draft #44 |
| Collection detail | Nested collection view | Populated tracks, selected/playing row, empty collection, right-edge left-swipe return | `COLLECTIONS_TRACKS` in `src/screens/library_extras.c` |
| Global Menu | Overlay, not a page | Rightward left-edge open; named destinations; leftward right-edge dismiss to exact origin | `SORANE_DEST_MENU` in `src/ui_shared.h`; overlay implementation in Draft #44 |
| Loading / no-data / error | Shared component states | Library loading, no matches, unavailable collection/queue, Retry or edge-swipe return | Design-only component variants; no new route |

## Count

The set has **9 independently navigable pages** (Home, Now Playing, Artwork Focus, Library, Album detail, Artist detail, Queue, Collections, Collection detail). Lyrics is a state within Artwork Focus. Global Menu is an overlay. Library modes, scrubbing, playback, populated/empty/error/loading states are variants, not additional routes. This expanded set uses gestures instead of visible Back/navigation-arrow controls.

## Content authority

Use the approved v1 content set and the explicit design-only fixture addendum in [content-fixture.md](content-fixture.md) consistently across mockups. The merged Sorane demo catalog at this base is a separate source dataset; it is recorded in the source audit, not silently mixed into the approved v1 visual fixtures.
