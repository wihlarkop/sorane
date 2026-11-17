# Queue and Collections SVG studies

All files are editable, native 360×360 SVGs with a true circular viewport, frozen DE Hybrid v1 tokens, and the shared flat-row contract in `docs/design/kit/flat-list-contract.md`. Full row hitboxes are at least 48 px and state is paired with shape/text. Card-style predecessors remain in `docs/design/archive/flat-list-before/mockups/collections/`.

| File | Route/state represented |
| --- | --- |
| `queue--populated.svg` | Queue page, current Still Between and next tracks Glasshouse, Blue Hour, Paper Satellites |
| `queue--scrolled.svg` | Scrolled queue position 3–5: Paper Satellites, Foam Lines, Northbound |
| `queue--empty.svg` | Empty next-up list, current track retained, clear Queue state |
| `collections--root.svg` | Collections chooser: Favorites, Playlists, Album Artists |
| `collections--favorites.svg` | Favorites list with current track explicitly marked Playing |
| `collections--playlists.svg` | Playlist list with Evening Notes and illustrative empty After the Rain |
| `collections--album-artists.svg` | Album Artist grouping for Mira Sol, Keo Tan and Juniper Vale |
| `collection-detail--populated.svg` | Evening Notes populated detail with all three tracks |
| `collection-detail--empty.svg` | After the Rain illustrative empty detail with a left-swipe return cue |
| `collection-detail--unavailable.svg` | Playlist read error with Retry and swipe return |

Queue and collection memberships follow the shared fictional fixture. `After the Rain` is explicitly an illustrative empty playlist, not a runtime-data claim. These are design studies, not native LVGL captures.

## Geometry and review

- Queue and collection rows keep a consistent text rail and trailing duration/count column. Where the circle limits vertical capacity, show fewer complete rows and indicate scrolling instead of tapering successive rows.
- The populated Play Playlist action remains a 48×48 target. Swipe return replaces visible Back buttons and icons.
- Structural SVG parsing, native viewport/circle checks, and text-size checks passed for these states. Target-sized rectangle and circular extents were checked against the radius-156 safe circle; local cover-art symbol coordinates are exempt because they are transformed into their visible row positions.
- Threadlines rendered visual inspection covered representative queue and collection states; this is not full-set, owner, LVGL, or device visual acceptance.
