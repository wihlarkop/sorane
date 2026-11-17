# Shared route and state mockups

The Global Menu overlays each origin route in editable SVG form:

- `global-menu--home-origin.svg`
- `global-menu--now-playing-origin.svg`
- `global-menu--library-origin.svg`
- `global-menu--queue-origin.svg`
- `global-menu--collections-origin.svg`
- `global-menu--close-return.svg` (the restored Now Playing state)

The five route rows are 112×48 px tap targets. Gesture-first navigation removes the visible Close/Back controls: a leftward swipe from the right display edge dismisses the overlay and restores the exact origin. No Menu icon is shown; a rightward swipe from the left display edge opens it.

Shared states include `library--loading.svg`, `library--no-matches.svg`, and `queue--unavailable.svg`. They show reduced-motion loading, a Clear Filter state, and Retry while retaining current-track context. Their list surfaces follow the shared flat-row spacing and typography. Former card-style sources are archived under `docs/design/archive/flat-list-before/mockups/shared/`.

`gesture-first-components.svg` is the current editable specimen sheet for the 48 px Previous/Next targets, 56 px Play/Pause target, and seek. `gesture-first-icons.svg` includes the Previous/Next triangle-plus-bar media glyphs beside Play, Pause, Album, and Favorite. The frozen v1 sheets remain in `../../v1/assets/`; Back and Menu glyphs are still excluded from current navigation.

`flat-list-text-stress.svg` demonstrates single-line Latin/CJK truncation while reserving the duration column. Its strings are explicitly labeled design stress data and are not additions to the canonical six-track catalog.

The gallery overlays accessible HTML hitboxes on the three Now Playing transport targets. Play/Pause toggles between the playing/Pause icon and paused/Play icon. Previous/Next taps are captured and announced, but actual track-content changes are **NOT VERIFIED** because the gallery has no player data model.

The gallery offers live edge-swipe behavior for Menu and return. Structural checks and rendered menu/error samples passed as design previews; no owner or device acceptance is claimed.
