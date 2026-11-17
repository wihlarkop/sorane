# B — Studio Hardware

## Design intent
A precision instrument for listening: the screen reads as a small piece of machined hi-fi equipment, with a calibrated perimeter, engraved legends, stepped plates, and a prominent physical-style selector. The object language is deliberately unlike a flat mobile music app. At 360 px, instrumentation is a framing device; every label remains readable and every active action remains visually distinct.

## Palette tokens
| Token | Value | Use |
|---|---|---|
| `case/blackened-steel` | `#101719` | circular display field |
| `surface/graphite` | `#1A2325` | primary panel |
| `surface/raised` | `#263033` | control plates |
| `surface/edge` | `#394447` | machined bevel/highlight |
| `ink/primary` | `#F0EEE5` | primary labels |
| `ink/secondary` | `#A8B2AF` | metadata |
| `ink/engraved` | `#71807E` | inactive legends |
| `signal/amber` | `#F3B85C` | selection, playhead, active key |
| `signal/teal` | `#73BDB5` | secondary signal |
| `art/coral` | `#D98973` | shared album sun |
| `art/ivory` | `#EFE4C7` | shared tide disc |
| `art/deep-teal` | `#315C5C` | shared horizon bands |

Amber is reserved for the current selection and playback position. It never carries meaning alone: selected state also has an outline and a filled indicator.

## Type
- Display: `Arial Narrow`, `Arial`, `sans-serif`; uppercase, medium weight, slightly expanded tracking. No downloaded fonts.
- Readable track / album names: `Arial`, `sans-serif`, 14–18 px, sentence case where it helps recognition.
- Engraved labels: `Arial`, `sans-serif`, 8–10 px, uppercase, 1.1–1.5 px tracking.
- Metadata: 10–12 px; minimum detail labels 9 px, with high contrast.
- Device fallback: use bundled LVGL Montserrat subset where available; CJK fallback is Noto Sans CJK SC/JP if packaged, otherwise system sans. Verify glyph coverage before release; this design exploration does not claim bundled CJK coverage.
- Long names truncate with ellipsis at a word boundary; full names are available in a detail/focus view.

## Geometry and spacing
- Canvas: 360×360; true circular viewport centered at `(180,180)`, radius 180.
- Content and interaction bounds: safe circle radius 156, centered `(180,180)`. Instrument rings can approach radius 151 as decoration; essential text, actions, and focus strokes remain inside 156.
- Base spacing unit 4 px; use 8/12/16/24 px increments. Keep dense engineering legends separated from touch targets.
- Panels use chamfered 4–8 px corners rather than soft cards. Fine bevels are 1 px; one inset plus one top-edge highlight suggests a milled face.
- Main selector is a circular dial 112–136 px in diameter. Keep at least 48×48 px targets; adjacent keys have 8 px clear gap.
- List rows are 32 px tall; keep labels and selected marker within each row's central rectangular plate.

## Icon grammar
Use simple 1.6–2 px monoline glyphs, square ends, no filled emoji or platform-specific symbols. Transport: standard triangle / paired bars, separated previous/next ticks. Navigation uses physical direction marks and one-word engraved labels. Decorative gauge ticks are short and hairline; they must not resemble buttons.

## Components and states
- **Selector/dial:** graphite stepped rings, warm amber pointer, inner label window. Selected destination gets an amber perimeter and `SELECTED`/index text; neighboring choices remain named. Pressed state moves the inner face 1 px and drops its top highlight; focus state adds a 2 px ivory outer keyline. Disabled state uses 45% contrast plus an explicit disabled label.
- **Button/key:** raised graphite plate with a 1 px edge, 48×48 minimum touch rectangle, low-radius chamfers. Hover is omitted for touch. Pressed is a 1 px inset plus darker face. Keyboard focus is a double ring; do not rely on color alone.
- **List row:** engraved track number, title, smaller artist and album, short amber selection bar; selected row uses an inset plate. Rows remain distinct without alternating low-contrast hairlines.
- **Tabs:** three physical channel keys marked Albums / Artists / Tracks; selected key is lit and underlined, with a non-color state cue.
- **Cards:** generally avoided; when artwork needs a frame use a beveled aperture, not a floating rounded rectangle.

## Navigation
Home is an indexed three-position source selector: Music (selected), Now Playing, Library. A short tap of the central dial opens the selected destination; left/right swipe or hardware key changes the index. The current destination is printed in the face so the carousel is not conveyed by position alone. Back is a persistent top-left key on inner screens; focus view preserves a clear return label to Now Playing.

## Artwork presentation
Use the same original abstract cover in every system: muted coral sun, ivory tide disk, and layered teal horizon bands. Studio Hardware presents it through a square-ish octagonal inspection aperture with four corner registration marks and a thin circular record spindle mark. Keep the art at 1:1 ratio and undistorted. The frame can change between screens; the cover motif itself must remain consistent.

## Playback and progress
Progress is a 3 px linear amber meter with a separate graphite track and numeric `1:42 / 4:32` labels; no decorative gauge substitutes for readable time. Previous, play/pause, next are 48 px hit targets in a lower control bay. Play/pause has the largest face and a double-ring active state. Scrubbing supports drag; its touch lane expands to at least 48 px without changing the 3 px visible track.

## Motion language
Motion resembles a damped selector mechanism, with no continuous animation.
- Carousel step: 240 ms, cubic ease-out (`cubic-bezier(0.16, 1, 0.3, 1)`); rotate the amber index pointer 12° and slide the display face 8 px.
- Button press: 90 ms, ease-in-out; 1 px face depression, then return in 140 ms.
- Screen transition: 220 ms, ease-out, panel translates no more than 6 px while opacity shifts; avoid rotating the entire screen.
- Playhead: follows real progress only; no decorative pulsing. Reduced motion: remove translations and transitions; update selection in place with keyline and text.
- Motion values are proposals for design review, not measured LVGL timings.

## Accessibility and circle constraints
- Keep all critical content in radius 156 and verify outermost focus rings as well as base geometry.
- High contrast for primary text; amber states are paired with outlines/text. Do not use thin engraved gray for track titles.
- 48×48 minimum touch targets, distinct focus state, readable time and track title, visible Back label. Preserve keyboard direction/Enter/Escape semantics in a future implementation.
- Respect reduced motion; never blink or use a continuously animated VU meter. Do not communicate sound quality, codec, Bluetooth, or device status that the mock data does not supply.
- Dense micro-labels are decorative context only and may be omitted at smaller text scale. This circular layout still needs physical-device legibility review.

## Fixed mock content
Still Between — Mira Sol — Soft Tides — 4:32; current playback 1:42. Library rows use the six-track shared set shown in the SVG. All values are fictional. Artwork is an original vector motif made for this exploration; no external image or font assets are used.
