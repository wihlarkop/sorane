# DE Hybrid flat-list contract

**Status:** Owner-approved for D1 propagation across list-oriented screens. This extends DE Hybrid v1 without changing its visual identity or frozen v1 foundation files.

## Shared row

- Build one continuous vertical list. Rows do not get individual card outlines or detached shadows.
- Minimum full-row interaction height is 48 px. Any added hitbox, focus stroke, or pressed overlay stays inside the same screen safe area.
- Use a 1 px warm divider inset from row bounds. Keep artwork thumbnails small and limited to album context.
- Use the approved Georgia-led editorial title voice and the existing sans-serif metadata voice, with the CJK fallback stack specified in `../v1/system.md`.
- Primary row titles are normally 14–16 px; secondary metadata is at least 12 px. Essential copy never falls below 12 px.
- Align duration or count columns at a stable trailing edge. Reserve their width before measuring the title.
- Keep the full 360×360 circle clipped around (180,180), r=180. Every essential glyph, complete hitbox and focus outline must fit inside r=156, including rectangular corners.

## State grammar

| State | Visual treatment |
| --- | --- |
| Default | Walnut title, quieter secondary metadata, transparent row surface, inset divider |
| Playing | Small amber signal and explicit `Playing` cue; do not rely on color alone |
| Selected | Raised-paper wash with readable title and selection cue |
| Pressed | Temporary deeper-paper surface while contact is held; restore on release/cancel |
| Focus | High-contrast double focus ring contained by the row hitbox and safe circle |
| Disabled | Muted but readable text and no active-state marker; retain 48 px height |

Do not combine state fills with per-row borders to recreate cards. State meaning stays legible in monochrome and uses text or shape alongside color.

## Content and layout

- Keep the same approved fictional fixture. Preserve ordering, row identity and route-specific metadata.
- Long Latin and CJK titles may wrap to two lines only where the row has room; otherwise use a visible ellipsis. Never compress glyphs, add arbitrary CJK letter spacing, or let title text collide with metadata, duration, thumbnails, the scrub rail, or circular safe wedges.
- Keep metadata secondary in size and contrast, not faint. Add a compact album thumbnail only where it helps recognize an album or its detail.
- On detail pages, retain the album/artist identity block above the flat track rows.
- Queue distinguishes the current track from upcoming rows with the same Playing grammar; do not add reorder/remove actions. Keep the same row rail and duration column throughout a scroll slice. Show fewer complete rows and identify vertical scrolling rather than narrowing rows toward the circle edge.
- Loading, no-match, empty and unavailable states share the same warm surface and typography. Their recovery action remains in its existing route contract.

## Scrolling and gesture ownership

- Vertical scrolling belongs to the list interior. Keep it outside the 24 px left Menu and right-edge return bands.
- Library horizontal mode changes belong to the center list region. The existing A–Z rail owns its separate hold-and-slide gesture region; the vertical list cannot capture that pointer while it is on the rail.
- A–Z activation remains 450 ms hold with the existing movement threshold, commit-on-release and restore-on-cancel semantics.
- Scroll settles in 120 ms ease-out after release. Restore each list's selected mode and scroll offset when returning from a nested detail.
- Reduced-motion mode removes spatial travel and keeps the state cue immediate.

The SVGs and local gallery are design previews. Scroll physics, offset persistence, gesture arbitration, input hardware, and LVGL rendering remain **NOT VERIFIED** as runtime behavior.
