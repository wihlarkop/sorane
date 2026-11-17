# Design-to-LVGL feasibility notes

Design handoff only; no C/LVGL code, assets, configuration, build or device behavior is changed here. These are mapping considerations against the current LVGL 9.2.2 host preview and source modules, not runtime proof.

## Likely mapping

| Design primitive | Plausible LVGL mapping | Review item before implementation |
| --- | --- | --- |
| 360 px circle and safe circle | Root object clipped to a circular mask; keep geometry in 360×360 coordinates | Verify clip and focus outline behavior in the target renderer and every input mode. |
| Paper surfaces, folios, rules, circular controls | `lv_obj`, `lv_label`, styles and a small set of reusable C helpers | Use a bounded reusable object count; avoid deep object trees for decorative nesting. |
| Artwork cover motif | Small source vector translated to basic shapes or a reviewed raster asset | Do not assume browser SVG support, external image loading, or a bundled photo pipeline on-device. |
| Content rows and Home destinations | `lv_button`/`lv_obj` + `lv_label`, keyboard group and focus style | Home's centered destination must keep a full 48×48 hit/focus target within the radius-156 safe circle. The retired Global Menu is out of the current proposal. |
| Previous / Play-Pause / Next transport | Three `lv_button` targets with 24 px media glyphs; 48/56/48 px targets | Use triangle-plus-bar Previous/Next glyphs. Playing exposes Pause; paused exposes Play. Check focus bounds, 156 px safe circle, seek clearance, and release/cancel feedback. |
| Edge return, Home and Library swipes | Input event deltas mapped to named edge/content regions | Verify touch/pointer availability, cancellation, scroll conflicts, and equivalent hardware/keyboard mapping. Back remains the established right-edge leftward gesture; the former left-edge menu gesture is unassigned and is not assigned to Quick Settings. Optional artwork track swipes are NOT VERIFIED. |
| Seek line and alphabet scrub | `lv_slider` or event-driven rail; pointer position mapped to a bounded value | Preserve 1:1 drag, release/cancel semantics and hardware input reachability. |
| Home carousel and route movement | `lv_anim` with a short horizontal ease-out slide; opacity only as a supporting transition | Test frame cost, interruption, reduced-motion and cancellation on the actual Windows preview. |
| Lyrics active line | Static labels updated from timestamp state; one emphasized line plus quiet adjacent context | Limit visible lines, avoid continuous text animation and keep a non-autoscrolling path. |
| Loading and unavailable states | Static skeleton blocks or labeled empty/error state | Prefer no timer for skeleton; never turn missing data into a stock/device status claim. |

## Constraints and known questions

- Current DE typography specifies Georgia/Yu Mincho and Arial/Yu Gothic/Noto CJK fallbacks for design preview. The target LVGL build currently uses Montserrat symbols; native serif/CJK coverage, font licensing, memory use, and glyph availability must be resolved before implementation. No font files are included.
- The preview’s small abstract cover uses editable vector shapes. An implementation may need a few basic primitives or a pre-rendered low-color asset; neither cost nor target framebuffer performance has been measured.
- Circle-safe focus outlines can exceed visible object bounds. Implementation geometry must validate the outline and hitbox corners, not only the SVG/card bounds.
- The route inventory includes independent nested views and overlays. `src/ui.c` at the base SHA does not yet dispatch all of them; HUX PR #44 remains Draft. This design does not resolve source API/history/state ownership or supersede that PR’s future review.
- No LVGL build, SDL render, Windows screenshot, firmware/QEMU run, or device acceptance was performed as part of the design-only deliverable unless recorded in the final validation report.
