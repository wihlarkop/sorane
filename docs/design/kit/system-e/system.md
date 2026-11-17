# E — Warm Analog

## Intent
A contemporary listening instrument with the intimacy of a well-kept record sleeve. Cream stock, walnut-dark ink, oxidized amber, and finely printed marks make the screen feel tactile without pretending it is a literal turntable. The hierarchy follows sleeve → track → elapsed listening → transport.

## Semantic palette

| Token | Value | Use |
|---|---|---|
| `paper-50` | `#F4EBDD` | Main field |
| `paper-100` | `#E9DDC8` | Raised card / sleeve |
| `walnut-900` | `#30241D` | Primary text and ink |
| `walnut-700` | `#5A4636` | Secondary labels |
| `walnut-500` | `#80684F` | Quiet ticks and inactive controls |
| `amber-600` | `#B56D2B` | Progress and active selection |
| `amber-300` | `#E6B15F` | Pressed state and meter light |
| `oxblood-700` | `#7D3D35` | Small editorial accent |
| `rule-300` | `#C8B69D` | Printed separators |
| `art-coral` | `#E79474` | Shared cover sun |
| `art-ivory` | `#F2E6CE` | Shared cover tide disk |
| `art-teal` | `#356C68` | Shared cover bands |

Text uses walnut ink on cream; amber never carries meaning alone. Avoid faux paper grain patterns that reduce small-screen clarity. Cover art keeps the same three-color identity as every direction.

## Typography
Use a restrained serif for display titles (Georgia or bundled Noto Serif where available), paired with Montserrat/Arial for controls and a tabular mono face for time. Scale: display 22 px / 600, screen title 16 px / 600, track 14 px / 600, supporting line 11 px / 400, labels 9 px / 600, timing 11 px tabular. CJK fallback: Noto Serif CJK for display, Noto Sans CJK for controls, then system sans-serif. Permit a second title line for long metadata; ellipsize only after two lines.

## Sizing and circular geometry
Canvas is 360 × 360; mask at center `(180,180)`, radius 180. Essential controls, labels and focus bounds stay inside radius 156. Use 4/8/12/16/24 px spacing; main column 256 px maximum. Content starts no higher than y=42 and ends no lower than y=320. Prefer concentric arcs, centered blocks, and asymmetric offsets that still leave the diagonal safe wedges clear. Minimum touch target 48 × 48; decorative dial marks do not count as hit targets.

## Shape, icon and component rules
Sleeves use 2–4 px rounded corners, paper edges are hairline rules, and transport controls are round, weighted knobs. Icons are original mono-line drawings with slightly squared terminals; back and menu retain plain labels in focus/selection state. A selected tab receives an amber index mark and a printed label, not color alone. Rows are 46–50 px high with generous leading and one fine divider; active row uses a pale paper field and left rule. Pressed controls darken to amber, focus gets a double ink/amber ring, disabled controls remain labeled at 45% opacity.

## Navigation and artwork
Home is a three-position record-index selector: Music centered, Library and Now Playing as named side destinations; a small amber index dot shows the active position. Library uses album/artist/track tabs as a printed index strip over compact rows. Back is fixed at upper left. Artwork Focus enlarges the shared square cover into a sleeve on a warm paper field, with restrained concentric groove rings around—not over—the art. The cover itself is original vector geometry and carries no title text.

## Progress and playback
Elapsed and total time are printed in tabular numerals. Progress is a 2 px amber rule with a 7 px circular needle at 102 / 272 seconds (37.5%). The visible line is paired with a 48 px minimum touch strip; drag enlarges the needle to 11 px. The primary play/pause control is a 52 px warm-metal knob; previous/next remain 48 px hit areas. A state change swaps the glyph without moving the layout.

## Motion
Warm mechanical cues remain brief: Home index glides 220 ms with cubic ease-out `(0.2, 0.7, 0.25, 1)`; press compresses 0.97 over 90 ms and returns in 150 ms; seek settles in 140 ms; screen transitions crossfade and shift 3 px over 180 ms. No faux platter spin or perpetual meter motion. Reduced motion removes the glide and uses a 90 ms dissolve. Interaction feedback must not imply physical hardware movement or audio behavior.

## Accessibility and limits
All buttons are at least 48 × 48 and show a visible focus ring. Maintain 4.5:1 text contrast for regular labels, and use icons plus text/index marks to identify current state. Do not use paper texture beneath small text. Keep timestamps and secondary labels at 10 px or larger when practical; the 9 px index is noninteractive. Reduced-motion setting preserves immediate state changes. Serif/CJK font metrics and amber contrast require later platform review; SVG measurements do not establish LVGL fidelity.

## Shared content
Now Playing is “Still Between” — Mira Sol — *Soft Tides*, 1:42 / 4:32. The six library rows are: Still Between — Mira Sol — Soft Tides — 4:32; Glasshouse — Keo Tan — Windowlight — 3:48; Paper Satellites — Juniper Vale — Paper Satellites — 5:02; Blue Hour — Mira Sol — Soft Tides — 3:55; Northbound — Keo Tan — Windowlight — 4:16; Foam Lines — Juniper Vale — Paper Satellites — 4:08.
