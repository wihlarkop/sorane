# Queue and Collections SVG studies

All files are editable, native 360×360 SVGs with a true circular viewport. The root artwork uses DE Hybrid v1 colors, type, icon treatment, page framing, row styles, and safe-area rules. Targets are at least 48×48 px; state is reinforced by text/shape as well as color.

| File | Route/state represented |
| --- | --- |
| `queue--populated.svg` | Queue page, current Still Between and next tracks Glasshouse, Blue Hour, Paper Satellites |
| `queue--scrolled.svg` | Scrolled queue position 3–5: Paper Satellites, Foam Lines, Northbound |
| `queue--empty.svg` | Empty next-up list, current track retained, clear Queue state |
| `collections--root.svg` | Collections category chooser: Favorites, Playlists, Album Artists |
| `collections--favorites.svg` | Favorites list with current track explicitly marked Playing |
| `collections--playlists.svg` | Playlist list with Evening Notes and the illustrative empty After the Rain |
| `collections--album-artists.svg` | Album Artist grouping for Mira Sol, Keo Tan and Juniper Vale |
| `collection-detail--populated.svg` | Evening Notes populated detail with all three tracks and Back |
| `collection-detail--empty.svg` | After the Rain illustrative empty detail and return action |

Queue and collection memberships follow the shared design fixture approved for this exploration. `After the Rain` is explicitly an illustrative empty playlist, not a claim about runtime data. These are design studies, not native LVGL screen captures.

## Geometry notes

The complete 48×48 Back target is circle-safe. Queue rows taper in width to follow the circular safe geometry while keeping their full hit-box corners inside radius 156. Collection and playlist rows use 48 px height and are progressively narrowed near the lower circular edge. The populated play action is 48×48 px, and the empty-state return action is 112×48 px; both remain within radius 156 including outlines.

## Validation status

- Structural SVG parsing, 360×360 `viewBox`, circular viewport clip, and minimum 12 px text checks: **PASS**.
- Interactive target geometry was checked from each full rectangle/circle extent, including outlines: **PASS by coordinate review**.
- Rendered screenshot inspection: **NOT RUN**. FFmpeg reported no SVG decoder; the local Edge headless GPU process exited before producing a PNG in this sandbox. Do not treat structural validation as visual acceptance; rendered owner review remains pending.
