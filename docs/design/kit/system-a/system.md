# A — Quiet Signal

## Design intent
A calm, dark-first listening surface for an attentive audiophile. It uses restrained type, matte charcoal, one cool mint signal color, and quiet tonal separators. Space is treated as part of the interface; album art is the main color event. The navigation is a circular “listening dial” rather than a row of app tabs.

## Tokens

| Role | Token | Value | Use |
|---|---|---:|---|
| Canvas | `ink-950` | `#101615` | Display background |
| Surface | `ink-900` | `#19211F` | Selected item field |
| Surface raised | `ink-800` | `#242E2B` | Pressed / focus bed |
| Primary text | `chalk-100` | `#F1F1E8` | Track, section title |
| Secondary text | `chalk-500` | `#A8B0AA` | Artist, supporting label |
| Quiet text | `chalk-700` | `#727E77` | Time / unselected labels |
| Signal | `mint-300` | `#A8D8C7` | Progress, active nav, focus |
| Signal pressed | `mint-200` | `#C5E8D9` | Pressed highlight |
| Hairline | `moss-700` | `#35423D` | Dividers and track rail |
| Art sun | `coral-300` | `#E79474` | Soft Tides cover |
| Art tide | `ivory-200` | `#F2E6CE` | Soft Tides cover |
| Art sea | `sea-700` | `#356C68` | Soft Tides cover |

Text is warm ivory rather than pure white. Do not use mint for large filled areas; reserve it for active state and playback progress. Approximate contrast on canvas: primary 14:1, secondary 7:1, mint 10:1. Quiet text is decorative/time metadata only, never the sole carrier of a control label.

## Typography
Use bundled **Inter** if present; fallback to LVGL Montserrat for Latin, then system sans-serif in the SVG/gallery. Keep the same visible sizes when mapping: display 23 px / 600, screen title 16 px / 600, item title 13 px / 600, body 11 px / 450, label 9 px / 600 with +0.08em tracking. CJK fallback: Noto Sans CJK when available, then a platform sans-serif; retain 11 px body and allow two-line titles before truncating. Avoid all-caps for song titles.

## Geometry and spacing
- Native canvas and SVG viewport: 360×360. Physical display is a circle centered at `(180,180)`, radius 180.
- Keep every essential label, target and active indicator inside the safe circle centered `(180,180)`, radius 156. Artwork and nonessential ring ornament may extend beyond it.
- Spacing rhythm: 4 / 8 / 12 / 16 / 24 px; use 32 px only for artwork-to-edge breathing room.
- Main content column is at most 264 px wide and centered. Keep the first and last text baseline within y=34…326.
- Default shape is a hairline or open form. Radius 6 for small control beds, 12 for artwork frames; avoid heavy pill cards.
- Primary touch targets are 48×48 minimum. Icon glyph may be 16–20 px within the target.

## Icons and controls
Use simple 1.5 px rounded line icons, no filled pictograms except the active play/pause glyph. Use original geometric SVG paths for back, previous, play/pause, next, and menu; no external icon font is required. Icon-only targets carry an accessible text label in the design handoff. Primary play is a 52 px mint ring with a 16 px ivory glyph. Secondary transport buttons are 48 px hit areas with 18 px strokes. Disabled state uses a 35% opacity icon and no movement. Pressed state fills the local control bed with `ink-800`, brightens the icon to `mint-200`, and compresses to 0.97 scale; focus uses a 2 px mint outline offset by 3 px.

## Components and navigation
- **Home carousel:** a centered listening dial. “MUSIC” is the section marker; the current destination is large, surrounding destinations appear as faint left/right peeks on the same horizontal axis. Swipe/tap/arrow selection is reflected by a short mint sweep around an open perimeter arc. There is no fixed bottom tab bar.
- **Now Playing:** square cover above title and artist; one short “ALBUM · Soft Tides” context line; a thin seek rail and compact transport row below.
- **Library:** a compact three-way Albums / Artists / Tracks selector, then quiet, full-width rows separated by hairlines. Rows show artwork or a single-letter artist mark, title, secondary context and duration. The selected tab has a mint underline and readable label.
- **Artwork Focus:** artwork is enlarged to 188×188 with an open border and ample dark margin; back is at a stable upper-left point. Track title and artist sit below. Lyrics are hinted as a secondary gesture, not drawn as a control over the artwork.
- **Cards/list rows:** selected Home destination is a low-contrast open frame; list rows are 52 px high, no shadows. Focus adds a thin outline without changing geometry.

## Artwork
`Soft Tides` is one shared fictional square image in every system: muted coral sun, warm ivory tidal disc, and layered teal horizon bands. In this direction it is shown without a heavy bezel, with a soft 1 px `moss-700` edge. Preserve the same motif and aspect ratio; do not place title text inside the image.

## Progress and playback
Track duration is 4:32 (272 seconds); the current position 1:42 (102 seconds) is 37.5%. Draw a 2 px hairline rail, mint fill to 37.5%, and a 6 px mint position marker. Current and total time labels remain legible on both ends. The rail is a minimum 48 px high touch target despite its hairline visual. While dragging, enlarge the marker to 10 px and announce time via accessibility feedback; release settles it back to 6 px. Playback state changes play to pause in place; do not animate track metadata as if audio itself changed.

## Motion
Motion is quiet and tied to selection or feedback. Carousel selection: 260 ms, cubic ease-out `(0.22, 0.75, 0.25, 1)`; move the ring/labels together and support interruption. Press: 90 ms ease-out; release: 140 ms. Seek marker: 120 ms ease-out after release. Screen change: 180 ms crossfade with a 4 px directional settle, no zoom. Reduced motion removes travel and fades over at most 100 ms. No perpetual spinning, pulse, or background animation.

## Accessibility and circle review
Keep action targets at least 48×48 and label every icon action; never rely on mint hue alone—also change label position/underline/icon state. Use the safe-circle overlay for all text and touch bounds, and inspect all four diagonals where the circle is narrowest. Support short and long metadata with a two-line maximum and end ellipsis; do not shrink text below 9 px. Keep focus visible and stable during navigation. Reduced-motion mode must keep all state changes immediate and clear. This is a design proposal; CJK font availability and LVGL rendering metrics require owner/platform confirmation before implementation.

## Shared mock content
- Playing: **Still Between** — Mira Sol; *Soft Tides*; 1:42 / 4:32.
- Library rows: Still Between — Mira Sol — Soft Tides — 4:32; Glasshouse — Keo Tan — Windowlight — 3:48; Paper Satellites — Juniper Vale — Paper Satellites — 5:02; Blue Hour — Mira Sol — Soft Tides — 3:55; Northbound — Keo Tan — Windowlight — 4:16; Foam Lines — Juniper Vale — Paper Satellites — 4:08.
