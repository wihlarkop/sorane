# E2 — Warm Analog, refined

## Continuity
Retain Warm Analog’s cream/walnut/amber palette, circular selector, paper sleeve cues, and weighted playback controls. The Home becomes a four-stop dial so Now Playing, Library, Queue and Collections are direct routes. The Library is reorganized into three album shelves to use the circle’s width efficiently and give the six tracks more room.

## Tokens
`paper-50 #F4EBDD`; `paper-100 #E9DDC8`; `walnut-900 #30241D`; `walnut-700 #5A4636`; `walnut-500 #80684F`; `amber-600 #B56D2B`; `amber-300 #E6B15F`; `rule-300 #C8B69D`; `oxblood-700 #7D3D35`. Shared cover art uses muted coral, ivory and teal. Amber marks active/progress but is paired with an index mark or label.

## Type and circle sizing
Georgia / Noto Serif CJK fallback for track titles at 13–18 px; Arial / Noto Sans CJK for navigation and supporting text at 11 px or more; tabular numerals at 11 px. The true 360×360 viewport is clipped to a circle at `(180,180)`, r=180. Essential text, focus outlines and 48×48 hit bounds stay inside r=156. Use 4/8/12/16/24 px spacing. Supporting labels have a 10.5 px floor; no tiny all-caps instructions.

## Components and states
Home keeps a circular four-stop navigation: Now Playing north, Library east, Queue south, Collections west around a central record/art hub. Each stop has an explicit text label and at least a 48×48 hit region. A short amber index confirms selection. The Library groups six readable track entries into three album shelves: Soft Tides / Mira Sol (Still Between, Blue Hour), Windowlight / Keo Tan (Glasshouse, Northbound), and Paper Satellites / Juniper Vale (Paper Satellites, Foam Lines). Every row presents title and duration; shelf heading supplies the artist and album context. Rows use 12 px titles and 10.5 px supporting text, with 48 px touch bands overlapping adjacent whitespace rather than the next row. Use walnut text for small labels; amber stays on large marks, rules and control shapes. Active row gets a paper inset, amber tick and play glyph. Playback knobs are round, warm-metal rings, 48×48 minimum hit size; focus gets a double ring, pressed compresses to 0.97, disabled remains labeled at 45% opacity.

## Correct transport icon grammar
Previous is a left-pointing triangle ending at a vertical bar on its left. Next is a right-pointing triangle followed by a vertical bar on its right. Play/pause is a centered triangle or two parallel bars. All icons share a 2 px rounded stroke and visible labels in accessibility metadata; no arrow-only substitute for transport direction.

## Navigation and gestures
Tap one of the four cardinal Home labels to open its destination. A short clockwise/counter-clockwise swipe around the center selects the next/previous stop; release snaps to the nearest stop in 180 ms, and the text label updates with the amber index. Arrow keys select; Enter opens. Library scrolls vertically by album shelf, with a persistent category selector. Seek drag follows the finger on its 48 px band; release commits the position. Artwork tap opens Artwork Focus. Back/Escape returns to the screen that opened it.

## Playback, artwork and motion
Show 1:42 / 4:32; progress is a 2 px amber rule with a 7 px needle and 48 px touch band. The play knob is 52 px visually, with previous/next hit regions at least 48 px. Cover imagery stays square with the same coral sun, ivory tide disk and teal bands; E2 Artwork Focus uses a large cream paper sleeve with a subtle concentric groove frame.

Home dial stop: 220 ms cubic ease-out `(0.2,0.7,0.25,1)`, no overshoot. Press: 90 ms compress and 150 ms return. Shelf scroll follows the finger; a short 140 ms settle after release. Seek settles in 120 ms. Artwork Focus crossfades and rises 3 px over 180 ms. Reduced motion removes movement and preserves the index mark and control state.

## Shared fictional content
Now Playing: **Still Between** — Mira Sol — *Soft Tides*, at 1:42 of 4:32. Library: Still Between — Mira Sol — Soft Tides — 4:32; Glasshouse — Keo Tan — Windowlight — 3:48; Paper Satellites — Juniper Vale — Paper Satellites — 5:02; Blue Hour — Mira Sol — Soft Tides — 3:55; Northbound — Keo Tan — Windowlight — 4:16; Foam Lines — Juniper Vale — Paper Satellites — 4:08.
