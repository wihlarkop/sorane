# Shared route and state mockups

The Global Menu overlays each origin route in editable SVG form:

- `global-menu--home-origin.svg`
- `global-menu--now-playing-origin.svg`
- `global-menu--library-origin.svg`
- `global-menu--queue-origin.svg`
- `global-menu--collections-origin.svg`
- `global-menu--close-return.svg` (the restored Now Playing state)

The five route rows are 112×48 px tap targets. Gesture-first navigation removes the visible Close/Back controls: a leftward swipe from the right display edge dismisses the overlay and restores the exact origin. No Menu icon is shown; a rightward swipe from the left display edge opens it.

Shared states include `library--loading.svg`, `library--no-matches.svg`, and `queue--unavailable.svg`. They show static reduced-motion loading, an actionable Clear Filter state, and Retry while retaining current-track context. `collections/collection-detail--unavailable.svg` covers an unavailable collection read.

`gesture-first-components.svg` is the current editable specimen sheet for selected navigation, a 48 px route row, Play/Pause, and seek. `gesture-first-icons.svg` limits reusable glyphs to Play, Pause, Album, and Favorite. The frozen v1 sheets remain in `../../v1/assets/`; this follow-up does not display their Back, Menu, or skip glyphs as current controls.

The gallery offers live edge-swipe behavior for Menu and return. Structural checks and rendered menu/error samples passed as design previews; no owner or device acceptance is claimed.
