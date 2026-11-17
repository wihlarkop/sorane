# F — Sonic Geometry

## Intent
A playful geometric instrument for listeners who like their music UI to feel energetic and direct. Large numbered shapes, clipped color planes, and confident sans-serif typography create a rhythmic hierarchy. It is the most expressive option in this set, but every action stays clear and touchable.

## Semantic color tokens

| Token | Value | Role |
|---|---|---|
| `night-950` | `#171936` | Main canvas |
| `night-800` | `#292B54` | Raised plane |
| `chalk-100` | `#F5F4E9` | Primary text |
| `chalk-400` | `#BFC0D3` | Supporting copy |
| `acid-300` | `#D8F35B` | Active state / progress |
| `coral-400` | `#FF7C68` | Accent geometry |
| `sky-300` | `#7CE0D5` | Secondary state |
| `violet-500` | `#8176D9` | Inactive decoration |
| `line-600` | `#4C4D72` | Separators |
| `art-coral` | `#E79474` | Shared cover sun |
| `art-ivory` | `#F2E6CE` | Shared cover tide |
| `art-teal` | `#356C68` | Shared cover bands |

Accent colors are always paired with shape, icon or text differences; hue is never the sole state signal. Keep decoration away from copy and hit areas.

## Typography
Use bundled Montserrat or Inter with bold, wide display faces and tabular numerals. Fallback: Arial / system sans-serif. CJK fallback: Noto Sans CJK with the same minimum line height. Scale: display 24 px / 700, page heading 18 px / 700, track 14 px / 650, body 11 px / 500, labels 9 px / 700, time 10 px tabular. Titles may wrap to two lines; never squeeze type to fit a polygon.

## Spacing and circle geometry
All frames use a 360 × 360 viewBox and a true circular mask centered at `(180,180)` radius 180. Essential content fits radius 156. Use 4 / 8 / 12 / 16 / 24 px steps; primary content width tops out at 260 px. Keep key rows between y=54 and 318; use the narrow top and bottom wedges only for centered, short labels. Minimum target is 48 × 48 even when the visible glyph is smaller. Diagonal content should be measured by its corner bounding box, not only its center point.

## Geometry and icon grammar
Use circles, thick bars, offset blocks, stepped corners and clipped wedges. Cards are firm, 8–14 px rounded rectangles mixed with open composition; no glass blur. Icons are bold, filled geometric silhouettes with one consistent stroke/weight. Labels stay next to symbols. Primary play is a 52 px circular button; secondary transport uses 48 px round or clipped-square hit targets. Pressed controls shrink to 0.94 and brighten one plane; focus uses a clear 2 px chalk outline plus a small acid corner flag; disabled is dimmed and striped, not removed.

## Components and navigation
Home presents three destinations as a staggered triangular selector: Music is the large center anchor; Library and Now Playing form smaller labeled satellites. A short progress wedge indicates drag/selection. Library uses numeric indexes and short aligned rows instead of conventional full-width cards; tabs are large labeled shapes with active underline/number. Artwork Focus turns the cover into a large medallion with two supporting color planes. Back is a stable labeled arrow at upper left. Rows are 46–50 px high, active track adds an acid bar and a small play glyph. Avoid icon-only navigation.

## Artwork
All systems share the muted coral sun, ivory tide disk and layered teal horizon bands. This direction puts the illustration in a sharp-edged tilted frame with a separate coral corner block; do not add invented text or alter the track/album identity. Vector shapes are original and have no third-party asset dependency.

## Progress and playback
Show 1:42 / 4:32 using tabular time. Progress is a 4 px acid bar to 37.5% with a 10 px circular handle and secondary tick marks. Minimum touch strip is 48 px high. Drag adds a short coral trail while retaining the acid handle and time labels. Play/pause swaps a filled geometric glyph in place; Previous and Next remain 48 px targets.

## Motion
Selection uses a 240 ms spring-like ease-out, no more than 4 px overshoot; page transition is 170 ms cross-slide of 6 px with a 70 ms color-plane reveal. Press is 80 ms; focus outline appears in 110 ms; seek catches in 130 ms. Interruptions cancel the old movement and snap to the newest selected destination. Do not animate decoration indefinitely. Reduced motion removes overshoot and travel, preserving the same visible selected-state shape.

## Accessibility and limits
Use 48 × 48 touch targets, explicit text with each navigation shape, a visible high-contrast focus outline, and text contrast of at least 4.5:1 for small labels. Avoid placing small copy on the accent planes; maintain a stable baseline and two-line title limit. Reduced motion and keyboard selection use the same focus marks. The polygonal treatment is an expressive mockup only; later LVGL work would need a measured primitive budget and platform font review. SVG legibility does not prove the actual 360 px device rendering.

## Shared content
Current track: **Still Between** — Mira Sol — *Soft Tides*, 1:42 / 4:32. Library: Still Between — Mira Sol — Soft Tides — 4:32; Glasshouse — Keo Tan — Windowlight — 3:48; Paper Satellites — Juniper Vale — Paper Satellites — 5:02; Blue Hour — Mira Sol — Soft Tides — 3:55; Northbound — Keo Tan — Windowlight — 4:16; Foam Lines — Juniper Vale — Paper Satellites — 4:08.
