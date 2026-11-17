# Sorane Design System v1 — Editorial Dial

**Selected direction:** DE Hybrid. D2 and E2 remain supporting references; they are not alternative v1 systems. This is a design-only foundation and does not describe production LVGL behavior.

## Identity

The system combines Japanese-inspired editorial type and ordered album reading with a warm walnut-and-amber listening instrument. Navigation stays circular. Artwork Focus moves to a quiet ink-dark surface. Components use flat paper, fine rules, measured asymmetry and a shared coral/ivory/teal cover motif. No grain, glow, faux hardware or continuously moving decoration.

## Semantic colors

The complete values are in [`tokens.json`](tokens.json). Light pages use `surface.light.canvas` and `surface.light.raised`; dark focus uses `surface.dark.canvas` and `surface.dark.raised`. Primary and secondary text use the paired light/dark tokens. Amber is a shape/progress accent; small amber text uses `text.light.accent` or `text.dark.accent` to maintain contrast. Do not encode selected, playing, disabled or lyrics states through color alone.

| Role | Light | Dark |
| --- | --- | --- |
| Canvas | `#F4EBDD` | `#171714` |
| Raised surface | `#E9DDC8` | `#24231F` |
| Primary text | `#30241D` | `#F1EDDF` |
| Secondary text | `#5A4636` | `#C8B69D` |
| State text | `#7F4A20` | `#E6B15F` |
| Focus outline | `#824518` | `#E6B15F` |
| Signal mark | `#B56D2B` | `#E6B15F` |

## Typography

Use a Georgia-led editorial stack with CJK-aware alternatives: `Georgia, Yu Mincho, Noto Serif CJK JP, serif`. Interface labels use `Arial, Yu Gothic, Noto Sans CJK JP, sans-serif`; timing uses tabular numerals. The preview uses available system fonts, so final raster metrics still need owner review at native size.

The scale is 28/32 display, 22/27 screen title, 18/23 track title, 15/19 section title, 14/19 body, 13/17 controls, 12/16 metadata and time, and 11/14 folio microcopy. Essential labels and track information never fall below 12 px. The 11 px folio is supplementary and never the only control label. Keep CJK and Latin fallbacks in every text style; wrap long track titles to two lines before truncating.

## Geometry and spacing

- Every asset is a true 360×360 circle clipped around `(180,180)`, `r=180`.
- Keep essential glyph bounds, outlines and the full extent of each touch target inside the safe circle `r=156`. For rectangular targets check the corners, not only the center.
- Use a 4 px base rhythm: 4, 8, 12, 16, 24, 32 px. Main text blocks stay centered or follow one editorial rail.
- Minimum hit target is 48×48 px; primary playback is 56×56 px. Extend hit areas around fine icons only when the full target remains safe and does not overlap a neighbor.
- Use circular transport controls, 4 px editorial folios, 2 px artwork sleeve corners and 1 px dividers. No clipped rectangular page layouts disguised as circular compositions.

## Icon set and conventions

[`assets/icons.svg`](assets/icons.svg) holds the editable 24×24 line icons. Use a 2 px round stroke, simple open contours and no filled silhouette except play/active media glyphs. Previous is a left-facing triangle beside a vertical bar on its left; next is the mirrored right-facing triangle followed by a bar. Pair less familiar routes with a short label. Reuse `symbol` ids; do not draw emoji, use text glyphs as icons, or use opposing chevrons for transport.

## Components and variants

[`assets/components.svg`](assets/components.svg) is an editable specimen sheet. It covers the circular Home stop, transport row, paper album row, artwork sleeve, progress control, focus ring, and Lyrics empty-state call to action.

| Component | Shape and default | Pressed | Selected | Disabled | Focus |
| --- | --- | --- | --- | --- | --- |
| Route stop | Raised paper, 4 px corners, number and 13 px label | Walnut fill, paper text, scale 0.97 | Amber index rule and explicit active label | Muted surface with readable label | 2 px outer ring plus 2 px gap |
| Transport | 48 px round side targets; 56 px play target | Darken/invert immediately, then return | Amber ring and state glyph | Keep label and icon at contrast-safe disabled token | Double high-contrast ring |
| Album row | 52 px folio, cover thumb, album/artist, one divider | Raised surface darkens | Amber left index and `Playing`/`Selected` label | Keep text readable; no opacity-only fade | Double outline within safe area |
| Artwork sleeve | Square vector cover, 2 px corners | 0.97 press on tap target only | Amber edge confirms Focus entry | Not applicable | Visible contrast outline |
| Progress | 2 px line, 8 px playhead, printed times | Playhead grows while held | Filled elapsed length and current time | Static line and legible time | 48 px seek target with visible edge |
| Lyrics action | Raised 48 px-high labeled action | Walnut fill, paper text | Amber index and explicit active page | Readable unavailable state | Double ring; Back remains separate |

Pressed feedback is transient. Selected state persists. Focus is a keyboard/hardware state and remains until focus moves. Disabled state is not communicated by opacity alone.

## Screen patterns

### Home

Four labeled route stops occupy the cardinal points: Now Playing, Library, Queue and Collections. A central cover/record mark anchors the circle; a short album/side line replaces instructional copy. A tap opens the named route. A clockwise or counter-clockwise swipe selects the adjacent stop; release keeps the selection, and a second tap/Enter opens it. Left/right keys follow the same order.

### Now Playing

Cover first, then track title, artist/album, elapsed and total time, seek line, and previous/play-pause/next. The play control has the strongest size and fill. Tap artwork opens Artwork Focus. The seek line has a 48 px hit band and scrubs directly with the pointer.

### Library

Default to Albums with three comfortable rows. Tabs Albums, Artists and Tracks remain text-labeled with minimum hit targets. Album row title, artist and track count use a stable editorial grid. Long metadata wraps; it is never compressed into the diagonal safe wedges. This one screen represents the pattern only; it is not the complete set of Library routes.

### Artwork Focus → Lyrics

Artwork Focus uses the dark surface and enlarged art. The labeled `LYRICS` action sits below track metadata; the artwork itself also accepts an upward swipe. The dedicated Back target sits outside the art’s gesture origin. Either Lyrics action crossfades to the Lyrics page in 180 ms. Lyrics Back or a downward swipe returns to Artwork Focus; Back from Focus returns to Now Playing. A vertical gesture beginning on the Back target is treated as a Back tap, not an art swipe.

The shared fictional track has no supplied lyric fixture. The Lyrics mockup therefore shows an honest “Lyrics unavailable” state. If lyrics later exist, the same page pattern can highlight the current line with an amber index, keep adjacent lines quiet but readable, and follow vertical scrolling without taking over Back. No lyric text is fabricated in this design artifact.

## Motion and gestures

Motion values are tokens in [`tokens.json`](tokens.json). Home selection is a 220 ms cardinal move without overshoot. Route changes crossfade and shift 4 px over 180 ms. Transport presses scale to 0.97 over 90 ms and return in 140 ms. Seek follows the pointer 1:1 and settles in 120 ms. Artwork Focus to Lyrics crossfades in 180 ms; it does not move the cover independently. Interactions are interruptible; cancellation restores the source screen and current route. Reduced motion removes spatial travel and retains a 90 ms opacity cue.

Home circular swipes move only between route stops; a vertical-dominant gesture cancels. Artwork Focus recognizes an upward swipe only when it starts on the image area and exceeds the horizontal movement. Lyrics downward swipe returns to Focus. All taps remain available as the non-gesture path. Do not introduce an auto-advancing lyric or record rotation.

## Accessibility and native-size review

- Minimum 4.5:1 contrast for text; 3:1 for large text and control boundaries. Amber on light paper is decorative only; small amber labels use the dark text token.
- Essential text is at least 12 px. Time uses tabular figures. Labels name transport actions and route destinations.
- All controls meet 48×48 px; show selected, focus and disabled states with shape/text in addition to color.
- Check all foreground bounds at native 360×360, including CJK fallback metrics, longest shared track/album labels, Lyrics empty state, Back hit area and all four Home routes.
- Reduced motion keeps state changes immediate and readable. No audio, device, firmware, or LVGL behavior is implied by these static design assets.

## Shared fictional content

Now Playing: **Still Between** — Mira Sol — *Soft Tides*, 1:42 / 4:32. The Library’s six tracks and their artist/album/duration metadata match the earlier exploration package and are listed in the README.
