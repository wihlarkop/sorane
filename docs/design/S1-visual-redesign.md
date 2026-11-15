# S1 Quiet Signal visual redesign

**Design lead:** parent/integrator. **Status:** implementation contract for the owner-authorized S1 repair in Draft PR #10.

## Evidence and before/after rationale

The owner rejected the current Windows S1 preview for an unfinished Now Playing screen, an unbalanced menu, a cluttered Library, and an alphabet scrub that was too difficult to activate. Those findings set the redesign goal: clearer hierarchy and recognizable controls, while preserving the selected Quiet Signal palette, current mock data, and S1-only boundaries.

| Area | Before | After | Reason |
| --- | --- | --- | --- |
| Now Playing | Text-only PREV / PLAY / NEXT targets; small centered abstract art; no visible round-screen boundary. | Original geometric cover composition, a quiet inset perimeter ring, measured title/metadata block, and centered line-drawn transport icons with PREV / PLAY / NEXT captions. | Icon silhouettes make actions scannable; captions preserve meaning; the boundary reads as a round device without competing with content. |
| Menu | Nearly full-screen translucent layer lets underlying text bleed through; destinations and Queue status read as unrelated blocks; “Close” wraps. | Opaque dark circular panel, one heading, aligned destination cards, a visibly disabled Queue card, and a centered X button. Escape and Close return to the opening destination. | One surface masks the page and establishes one reading order; Queue remains understandable without looking interactive. |
| Library | Text Back control, cramped category buttons, inconsistent title/subtitle alignment, and a long hold that only showed feedback after movement. | Back-arrow icon; three balanced text tabs; consistent left-aligned two-line rows with a non-color-only selection marker; full-width detail heading and context; small inline gesture hint. | The layout separates navigation, category, and content, while maintaining readable rows and nested detail context. |
| Alphabet scrub | Hold recognition is coupled to pointer events and overlay feedback is not visible during a stationary hold. | An LVGL deadline timer arms at 450 ms while the row remains pressed and within slop; the overlay appears immediately at the current letter. Pointer movement previews directly; release commits; scroll, tap, Escape, and press loss remain distinct paths. | A timer makes the promised hold feedback independent of incidental movement and LVGL’s native long-press threshold. |

## Shared visual and interaction contract

- Canvas: 360×360, center `(180,180)`. Essential controls, labels, and focused outlines stay inside radius 156. The existing focused outline extends 3 px plus 2 px pad; allocate 5 px around each target.
- Main text: 18–20 px for headings, 16 px for ordinary metadata and rows, 14 px only for the compact gesture hint and disabled explanatory copy. Use existing Montserrat Latin and SimSun CJK fallback. Do not depend on icon font glyphs.
- Existing Quiet Signal colors only: background `#11171C`, surface `#202A30`, secondary surface `#2B373E`, text `#F2F5F4`, muted `#BEC9C8`, accent `#91D8C9`, accent-dark `#193B38`.
- Native icons use LVGL line primitives inside a 24 px local draw canvas, with roughly 14–18 px visible silhouettes and consistent 2 px rounded strokes. Hitboxes remain at least 48×48. Focus and selected state use shape/border as well as color.
- Motion is limited to immediate state feedback. No spinning art, decorative pulse, or continuous marquee.
- Long Latin titles use end ellipsis in fixed rows; Now Playing uses a single ellipsis line so the title never crowds metadata or transport controls. Use the existing CJK fallback for Japanese text. Missing optional metadata omits its line; it does not render an empty dash. Detail headings and rows share left alignment.

## Measured layout

All coordinates are logical pixels from the 360×360 top-left. For a point `(x,y)`, check `sqrt((x-180)^2 + (y-180)^2) <= 156`; focusable bounds include the 5 px outline reserve.

### Now Playing

| Element | Bounds | Notes |
| --- | --- | --- |
| MENU | `(148,34,64,48)` | Existing clear label; topmost focus corner is 155.5 px from center. |
| Abstract artwork | `(104,76,152,76)` | Decorative, no hitbox; original bands, orbit, and core remain static. |
| Track title | `(46,160,268,26)` | 20 px Latin / 16 px CJK; one line with end ellipsis. When optional metadata is absent, place the title lower within this content band. |
| Artist / album | `(46,190,268,18)` maximum | 14 px Latin / 16 px CJK; omit unavailable fields, join available values with a centered dot, end-ellipsis if needed. |
| Previous | `(100,240,48,48)` | Icon target. Center aligns with Play/Pause; focus-expanded bounds remain within radius 156. |
| Play / Pause | `(152,236,56,56)` | Accent-filled primary target; center aligns with side controls. Icon follows mock `playing` state. |
| Next | `(212,240,48,48)` | Icon target, symmetric with Previous. |
| Captions | Previous `(104,298,40,18)`; Play/Pause `(152,298,56,18)`; Next `(216,298,40,18)` | 14 px centered labels; a 1 px gap clears the center focus halo, and side-label outer corners remain within radius 156. |
| Perimeter treatment | `(8,8,344,344)` | Decorative 2 px circular border in a low-contrast surface tone, clipped to canvas; it is not interactive. |

When the title has fewer lines, metadata follows it while the transport row remains anchored in the lower content band; leave the artwork and title visibly grouped. No progress or elapsed time is added because S1 has no deterministic duration/position contract.

### Menu overlay

| Element | Bounds | Notes |
| --- | --- | --- |
| Full overlay | `(0,0,360,360)` | Opaque background inside the circular clip; underlying copy must not show through. |
| Close X | `(156,38,48,48)` | Icon-only, focused, returns to the menu’s origin screen. |
| Heading | `(88,98,184,26)` | Centered 20 px “MENU”. |
| Now Playing | `(88,130,184,48)` | Active, labeled destination. |
| Library | `(88,184,184,48)` | Active, labeled destination. |
| Queue unavailable | `(88,238,184,52)` | Non-focusable disabled card, “Queue” plus “Unavailable until S2”. |

Active-card focus-expanded corners remain within radius 153 px. Queue is explanatory text, not an action. Keyboard focus enters the first active destination; Escape and X restore the saved origin destination.

### Library

| Element | Root bounds | Detail bounds | Notes |
| --- | --- | --- | --- |
| Back arrow | `(90,64,48,48)` | `(90,64,48,48)` | Focus-expanded farthest corner remains below 156 px. |
| Header | `(146,66,138,24)` | `(146,68,138,20)` | Root shows current category; detail shows `ALBUM DETAIL` or `ARTIST DETAIL`. |
| Gesture hint | `(146,93,138,18)` | Hidden | Compact “Hold row · slide A–Z”; 14 px muted but readable. |
| Category tabs | `(50,112,80,48)`, `(140,112,80,48)`, `(230,112,80,48)` | Hidden | Albums / Artists / Tracks; focus-expanded corners stay below 156 px. |
| Detail title | — | `(48,106,264,26)` | 20 px, end-ellipsis, left-aligned with the detail list. |
| Detail context | — | `(48,134,264,18)` | 14–16 px artist/count/context; omit empty metadata. |
| List viewport | `(58,170,244,96)` | `(58,170,244,96)` | Scrollbar stays inside viewport; exactly two 48 px rows are visible. |
| Row card | `(63,170+48n,224,48)` | `(63,170+48n,224,48)` | 16 px title, 14 px secondary metadata; left-aligned consistently. A focused row clipped by the viewport keeps its outline inside the circle. |

Selected rows use a leading accent marker plus border/fill, never color alone. The active detail stack retains category, parent selection, and per-level scroll. Long text ends with an ellipsis in fixed rows; full values remain available in the matching detail/context path. Japanese metadata stays in the CJK font and is never transliterated.

### Alphabet interaction

- Idle rows keep normal 48 px tap behavior and vertical scrolling.
- A stationary press starts a 450 ms deadline. If the press is released, lost, or moves beyond 10 px before the deadline, cancel without a jump; vertical movement continues as list scrolling.
- At the deadline, while the pointer is still down and within slop, show the overlay immediately at the current bucket. The centered overlay is `(40,136,280,88)`; its letter and compact instruction fit within radius 156. The overlay is visual-only and does not steal the pressed row.
- While active, pointer x maps continuously over the list band `x=58..302` to `#`, `A–Z`, `Other`; update the large letter during the same pointer read, without easing. Disable list scrolling until release/cancel.
- Release selects the first row in the bucket. Empty buckets show and select the next populated bucket, wrapping to the first, matching the existing S1 fixture ordering. Escape and LVGL press loss dismiss without moving scroll or changing selection. The originating row’s later click is consumed.

This is the pre-implementation design and file-ownership contract for this same-PR repair; it does not add a new issue, expand into S2, or represent visual acceptance. Owner interaction acceptance remains pending after source review.
