# Sorane design exploration: A–F

This is a design-only comparison set for the 360 × 360 circular Sorane display. It records six independent visual systems and four vector screen studies per system. Each screen is a 360 × 360 SVG whose visible viewport is a true circle centered at (180, 180); essential text and controls are composed within the 156 px safe radius.

The six directions are alternatives for owner review. Quiet Signal remains the selected Sorane product direction in the project roadmap; this exploration does not select a replacement or authorize UI implementation. All screens are illustrative mockups, not LVGL captures or device output.

## Shared fictional content

- Current track: **Still Between** — Mira Sol · *Soft Tides*
- Duration and position: **4:32**, **1:42** (102 / 272 seconds)
- Library tracks:
  - Still Between — Mira Sol — Soft Tides — 4:32
  - Glasshouse — Keo Tan — Windowlight — 3:48
  - Paper Satellites — Juniper Vale — Paper Satellites — 5:02
  - Blue Hour — Mira Sol — Soft Tides — 3:55
  - Northbound — Keo Tan — Windowlight — 4:16
  - Foam Lines — Juniper Vale — Paper Satellites — 4:08

Album-cover identity stays constant: a muted coral sun, an ivory tide disk, and teal horizon bands. Systems may vary scale, framing, crop, and surrounding treatment, while keeping this recognizable artwork.

## Contents

- `kit/system-a` through `kit/system-f`: independent design foundations and semantic tokens.
- `mockups/system-a` through `mockups/system-f`: Home carousel, Now Playing, Library, Artwork Focus vector exports.
- `gallery/index.html`: local, static comparison gallery. Open it directly in a browser; it does not require a server or backend.
- `figma-handoff.md`: Figma availability and transfer notes.

Each system specifies colors, type, sizing, geometry, icons, interaction states, card/list treatments, navigation, artwork, playback, motion, accessibility, and 360-circle constraints. SVG files preserve editable vector and text source.
