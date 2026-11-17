# D — Tokyo Editorial

An editorial instrument for compact listening: ink, warm paper, one decisive vermilion mark, and asymmetric alignment. The screen reads like a music journal cover composed inside a circular page. Vertical folios and short rules carry navigation; large English display words carry the hierarchy. The visual language borrows the discipline of Japanese book typography without using national emblems, decorative pseudo-Japanese text, or copy that depends on a CJK glyph being present.

## Semantic palette

| Token | Value | Use |
| --- | --- | --- |
| `paper.canvas` | `#F1EDDF` | warm paper field |
| `ink.primary` | `#171714` | titles, icons, primary controls |
| `ink.secondary` | `#5C584F` | supporting labels; keep at readable sizes |
| `paper.raised` | `#E6DFCE` | editorial panels, list bands |
| `rule.subtle` | `#C9C1AF` | hairlines and dividers |
| `signal.vermilion` | `#D84132` | active tab, progress, selected folio |
| `art.sun` | `#D98779` | shared cover sun |
| `art.tide` | `#F2E8D3` | shared cover disk |
| `art.sea` | `#286D6A` | shared horizon bands |
| `state.disabled` | `#8C877C` | disabled affordance with text label retained |

The cover-art tokens are content colors rather than interaction states. Vermilion is reserved for one primary selection or progress marker at a time.

## Typography

- Display: Georgia Bold / Noto Serif JP Bold / Yu Mincho Bold / serif fallback. Oversized English menu word, 29–34 px.
- Screen heading: Georgia, 20–23 px; use sentence case or short uppercase folio labels.
- Track and row titles: Arial / Noto Sans JP / Yu Gothic / sans-serif, 13–15 px, weight 600.
- Secondary metadata: sans-serif, 11–12 px, regular, ink-secondary.
- Folio, time, and control captions: sans-serif, 10–11 px with modest tracking; never rely on these alone to identify a control.
- Restrict long labels to one line, then ellipsize after preserving the start of the title. Do not horizontally squeeze glyphs.

## Geometry and spacing

Canvas is 360 × 360. The circular viewport clips at center (180,180), radius 180. The content safe circle has radius 156; essential text, icon hit areas, and playback controls stay wholly inside it. Use center-aligned baselines and a left editorial rail, with 4 px as the base spacing increment; common gaps are 8, 12, 16, and 24 px. Keep primary interactive hit areas at least 48 × 48 px, using a larger invisible touch circle around fine line icons when implemented. Mockups place foreground elements well inside the edge; decorative color fields may bleed to the viewport edge.

Prefer square corners, short-cut diagonal corners, and thin ruled bands. Use 0–2 px corner radii on small plates; use circles only for touch targets, playback position, or the round album art. Avoid pill buttons and inflated card stacks. Hairlines are 1 px and never substitute for focus indication.

## Icon grammar

Use original one-stroke ink pictograms with a 1.7–2 px stroke, flat ends, and no enclosed fill except the selected play triangle. Pair icons with a short text caption where the action is not obvious. Folio numbers distinguish screen sections; they are navigation labels, not decoration. Focus state adds a 2 px vermilion corner bracket and ink-backed text where needed.

## Components and interaction states

- **Primary action:** rectangular paper-raised plate with an ink label; selected state gets a vermilion rule and stronger weight. Pressed state inverts to ink with paper text. Disabled state uses muted ink plus a visible label.
- **Transport:** previous/play/next in one centered horizontal row; play is a 48–52 px outlined circle, neighbors are 48 px hit zones with smaller line glyphs.
- **List row:** 30–34 px high ruled ledger line, title left, artist/album beneath or on a secondary baseline, duration aligned right. Selected row receives a short vermilion bar and a clear text marker.
- **Tab:** compact editorial word above a 2 px active underline; retain at least 48 px tap height despite the short visible rule.
- **Artwork:** repeat the shared coral sun, ivory tide disk, and teal horizon bands. Crop within a clean square or circular frame; pair with a small issue/track folio rather than a large rounded card.
- **Progress:** 2 px baseline with a 7 px vermilion playhead dot, time at either end. Drag region must be a 48 px high touch strip, while the visible line remains restrained.
- **Back:** top-left arrow plus the word `BACK`; keep it outside the active swipe lane and inside the safe circle.

Hover is not applicable to the device. Focused state is high-contrast and persistent until moved. Press feedback is immediate; no color-only state communication.

## Navigation and motion

Home uses an editorial carousel: Music is the current folio, with Now Playing and Library visible as adjacent labeled sections. Left/right swipe, directional key, and tap on the side label all reach the same destination. Library uses Albums / Artists / Tracks as compact tabs and ruled rows; Back always returns to the origin.

Use restrained page motion: 220 ms ease-out for selection feedback; 340 ms cubic ease-out for a page slide; 180 ms for artwork detail reveal. A carousel selection moves the type block as one editorial sheet, with a small 6–10 px offset and opacity change. Lyrics or artwork do not pulse continuously. On interruption, settle at the nearest valid page. Reduced-motion mode removes spatial slide and keeps an instantaneous selection rule change with a 100 ms opacity cue.

## Accessibility and circular constraints

The pale ink/paper pair carries all primary text. Keep secondary copy at `#5C584F` or darker on paper and do not use 10 px folio type for essential information. Selected, playing, focus, and disabled states use both text/shape and color cues. Preserve readable English labels when CJK fonts are missing; all type stacks include platform/system fallbacks. Maintain 48 px minimum touch regions, generous separation between Back and vertical gestures, and a true circle clip. Validate the four SVGs at 360 px and keep essential bounds within r=156. Tiny time and folio labels remain supplementary, not the only evidence of state.

## Asset, feasibility, and motion budget

All cover motifs and icons in this study are original vector primitives. No external font, photo, music, or proprietary player assets are included. The visual hierarchy intentionally favors flat fills and a few paths over heavy texture, glow, or continuous animation; LVGL implementation feasibility is exploratory and not asserted by these mockups. SVGs are editable design exports, not production LVGL screens.
