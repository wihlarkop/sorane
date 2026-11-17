# D2 — Tokyo Editorial, refined

## Continuity
Keep the existing Tokyo Editorial world: warm paper, black ink, a single vermilion index mark, Georgia-led editorial headlines, and ruled folio organization. D2 keeps that voice and changes the Home structure to expose all four required destinations. It is a design refinement, not a replacement identity.

## Tokens
`paper.canvas #F1EDDF`; `ink.primary #171714`; `ink.secondary #5C584F`; `paper.raised #E6DFCE`; `rule #C9C1AF`; `signal.vermilion #D84132`; `signal.text #A82E26`; cover colors stay `#D98779 / #F2E8D3 / #286D6A`. Keep vermilion to one active mark at a time. Use the darker signal text token for small text; supporting copy stays at 10.5 px or larger and is not used as the sole control label.

## Type and geometry
Georgia Bold / Noto Serif fallback carries page titles at 22–28 px; Arial or Noto Sans CJK carries controls at 11–13 px. All four SVGs are 360×360 with a true circular clip centered `(180,180)`, radius 180. Essential glyph bounds and 48×48 touch targets stay within radius 156. Primary text is 12 px minimum; supporting labels are 10.5 px minimum. Use 4/8/12/16 px spacing, 1 px rules, square folio corners, and no shadows.

## Components and states
Home uses a two-by-two folio board: Now Playing, Library, Queue, Collections. Each whole 80×56 panel is a tap target; the selected/focused item uses a darker vermilion folio number, underline and text weight. Library has three large album folio cards, each showing a square cover, album, artist, and two track/duration lines. Each 200×59 album card is a clear tap target, and all six shared tracks remain visible. The shared cover appears as a clean square, not inside a decorative card. Playback uses outlined round controls and consistent authored line icons; focused controls get a 2 px ink outline plus a vermilion tick. Disabled controls stay visible and labeled.

## Navigation and gestures
Tap any Home folio to open that destination. Left/right swipe or arrow keys move focus across the two-column board; tap/Enter confirms. In Library, vertical swipe scrolls between album folios; horizontal swipe does not change tabs. Now Playing supports tap on Previous / Play-Pause / Next and a 48 px seek strip; drag scrubs and release settles the playhead. Artwork Focus returns by the 48 px Back control, Escape, or a downward swipe on the image; Back is outside the vertical image gesture lane.

## Playback and artwork
Progress is a thin vermilion rule with a 7 px playhead, showing 1:42 / 4:32 (37.5%). Use 10.5 px tabular time labels. All candidates use the same vector Soft Tides identity: muted coral sun, ivory tide disk, teal horizon bands. D2 Artwork Focus preserves the original ink-dark page: warm ivory title, centered artwork, restrained vermilion detail and a clear Back action.

## Motion
Folio focus change: 180 ms ease-out with a 4 px rule/label settle. Home route change: 220 ms ease-out, 6 px lateral movement, interruptible at any point. Library scroll follows the finger; release uses a short 140 ms settle. Seek follows the pointer exactly while dragging and settles for 120 ms on release. Artwork Focus enters with a 180 ms opacity and 4 px rise; exit reverses it. Reduced motion removes travel and retains the state change with a 90 ms opacity cue.

## Shared fictional content
Now Playing: **Still Between** — Mira Sol — *Soft Tides*, at 1:42 of 4:32. Library: Still Between — Mira Sol — Soft Tides — 4:32; Glasshouse — Keo Tan — Windowlight — 3:48; Paper Satellites — Juniper Vale — Paper Satellites — 5:02; Blue Hour — Mira Sol — Soft Tides — 3:55; Northbound — Keo Tan — Windowlight — 4:16; Foam Lines — Juniper Vale — Paper Satellites — 4:08.
