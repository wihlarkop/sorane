# Shared content and design-only fixtures

## Approved v1 dataset (used across the expanded mockups)

Current track: **Still Between** — Mira Sol — *Soft Tides*, position **1:42 / 4:32**.

| Track | Artist | Album | Duration |
| --- | --- | --- | ---: |
| Still Between | Mira Sol | Soft Tides | 4:32 |
| Blue Hour | Mira Sol | Soft Tides | 3:55 |
| Glasshouse | Keo Tan | Windowlight | 3:48 |
| Northbound | Keo Tan | Windowlight | 4:16 |
| Paper Satellites | Juniper Vale | Paper Satellites | 5:02 |
| Foam Lines | Juniper Vale | Paper Satellites | 4:08 |

Keep artist, album, duration, title, collection membership, and queue references consistent between every SVG/state. Collection labels are Favorites, Playlists, and Album Artists. Collection detail names are Evening Notes and After the Rain. Use these consistent illustrative memberships:

- Favorites: Still Between, Blue Hour, Foam Lines.
- Evening Notes: Glasshouse, Blue Hour, Paper Satellites.
- After the Rain: empty illustrative playlist, clearly labeled as a designed empty state.
- Album Artists: Mira Sol, Keo Tan, Juniper Vale. Their details use each artist’s albums and the matching tracks from the six-track catalog.

The queue begins with Still Between as current and uses Glasshouse, Blue Hour, Paper Satellites, Foam Lines, and Northbound as the next tracks; its scrolled and empty states are view states of this same queue.

## Long metadata stress fixture

The optional Now Playing long-metadata state uses the label **“The Coastline Holds Its Breath Through Morning”** as a deliberately extended *design stress string* on a clearly marked `TITLE WRAP TEST` variant. It is not added to the six-track shared catalog and is not represented as a seventh canonical track.

The shared flat-list text specimen also uses **“星屑の海へ続く長い道”** and **“静かな夜明けへ続く説明文”** only to check CJK fallback widths and truncation with the duration column reserved. These are text-fit stress strings, not tracks, artist names, album names, or collection data.

## Lyrics fixtures

The synced Lyrics mockup uses the current Still Between listening position with this original fictional design fixture:

| Start | Original fixture line |
| ---: | --- |
| 0:00 | Lanterns lean across the harbor |
| 0:06 | Warm rain gathers in the blue |
| 0:12 | I keep one window lit for you |
| 0:18 | While the quiet carries through |

The Lyrics page carries a persistent visible label **ORIGINAL DESIGN FIXTURE · NOT RELEASED TRACK LYRICS**. The content is newly authored for this design artifact. Separate variants cover a known-empty lyric set and no lyric data/unavailable state. Do not present this fixture as lyrics bundled with Sorane or the fictional album.

## Source-data boundary

The merged source catalog at `e405f128` has a different read-only demo set (Aster Vale, Mira Sol, Juniper Relay, and Hoshi no Oto; see `src/demo_library.c`). Approved v1 mockups use the DE-approved content above for visual continuity. Treat their differences as an explicit handoff reconciliation item; do not silently change source data or claim the mockup fixture is implemented.
