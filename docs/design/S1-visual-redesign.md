# S1 Quiet Signal visual redesign

**Design lead:** parent/integrator. **Status:** implementation contract for the owner-authorized S1 repair in Draft PR #10.

## Evidence and before/after rationale

The owner rejected the current Windows S1 preview for an unfinished Now Playing screen, an unbalanced menu, a cluttered Library, and an alphabet scrub that was too difficult to activate. Those findings set the redesign goal: clearer hierarchy and recognizable controls, while preserving the selected Quiet Signal palette, current mock data, and S1-only boundaries.

| Area | Before | After | Reason |
| --- | --- | --- | --- |
| Now Playing | Text-only PREV / PLAY / NEXT targets; small centered abstract art; no visible round-screen boundary. | Original geometric cover composition, a quiet inset perimeter ring, measured title/metadata block, and centered LVGL playback symbols with PREV / PLAY / NEXT captions. | Familiar symbols make actions scannable; captions preserve meaning; the boundary reads as a round device without competing with content. |
| Menu | Nearly full-screen translucent layer lets underlying text bleed through; destinations and Queue status read as unrelated blocks; “Close” wraps. | Opaque dark circular panel, one heading, aligned destination cards, a visibly disabled Queue card, and a centered X button. Escape and Close return to the opening destination. | One surface masks the page and establishes one reading order; Queue remains understandable without looking interactive. |
| Library | Text Back control, cramped category buttons, inconsistent title/subtitle alignment, and a long hold that only showed feedback after movement. | Back-arrow icon; three balanced text tabs; consistent left-aligned two-line rows with a non-color-only selection marker; full-width detail heading and context; small inline gesture hint. | The layout separates navigation, category, and content, while maintaining readable rows and nested detail context. |
| Alphabet scrub | Hold recognition is coupled to pointer events and overlay feedback is not visible during a stationary hold. | An LVGL deadline timer arms at 450 ms while the row remains pressed and within slop; the overlay appears immediately at the current letter. Pointer movement previews directly; release commits; scroll, tap, Escape, and press loss remain distinct paths. | A timer makes the promised hold feedback independent of incidental movement and LVGL’s native long-press threshold. |

## Shared visual and interaction contract

- Canvas: 360×360, center `(180,180)`. Essential controls, labels, and focused outlines stay inside radius 156. The existing focused outline extends 3 px plus 2 px pad; allocate 5 px around each target.
- Main text: 18–20 px for headings, 16 px for ordinary metadata and rows, 14 px only for the compact gesture hint and disabled explanatory copy. Use existing Montserrat for Latin text and SimSun as the Japanese glyph fallback. UI symbols use the verified LVGL bundled glyphs listed below.
- Existing Quiet Signal colors only: background `#11171C`, surface `#202A30`, secondary surface `#2B373E`, text `#F2F5F4`, muted `#BEC9C8`, accent `#91D8C9`, accent-dark `#193B38`.
- Icons use LVGL's already bundled `LV_SYMBOL_PREV`, `PLAY`, `PAUSE`, `NEXT`, `CLOSE`, and `LEFT` glyphs in Montserrat 24. Runtime glyph lookup verified every codepoint as present and non-placeholder. No new icon library or image asset is added. Hitboxes remain at least 48×48. Focus and selected state use shape/border as well as color.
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
| Artist / album | `(46,194,268,20)` maximum | 16 px; omit unavailable fields, join available values with ` / `, end-ellipsis if needed. |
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
| Now Playing | `(88,136,184,48)` | Active, labeled destination. |
| Library | `(88,190,184,48)` | Active, labeled destination. |
| Queue unavailable | `(88,244,184,52)` | Non-focusable disabled card, “Queue” plus “Unavailable until S2”. |

Active-card focus-expanded corners remain within radius 153 px. Queue is explanatory text, not an action. Keyboard focus enters the first active destination; Escape and X restore the saved origin destination.

### Library

| Element | Root bounds | Detail bounds | Notes |
| --- | --- | --- | --- |
| Back arrow | `(90,62,48,48)` | `(90,62,48,48)` | Aligns vertically with the root header and stays inside radius 156. It leaves 18 px from its button box to the tabs; the expanded focus outlines have about 8 px between them. |
| Header | `(146,73,138,24)` | `(73,119,239,26)` | Root shows current category; detail shows `ALBUM DETAIL` or `ARTIST DETAIL`. |
| Gesture hint | `(146,100,138,18)` | Hidden | Compact “Hold row, slide A-Z”; 14 px muted but readable. |
| Category tabs | `(50,128,80,48)`, `(140,128,80,48)`, `(230,128,80,48)` | Hidden | Albums / Artists / Tracks; focus-expanded corners stay below 156 px. The left tab's outer upper corner is about 147 px from center. |
| Detail title | — | `(73,119,239,26)` | 20 px, end-ellipsis, left-aligned with row text and below the Back focus outline. |
| Detail context | — | `(73,147,239,18)` | 14 px artist/count/context; omit empty metadata. |
| List viewport | `(62,186,236,96)` | `(62,186,236,96)` | Scrollbar stays inside viewport; exactly two 48 px rows are visible. Its lower outer corner is about 154 px from center. |
| Row card | `(67,186+48n,224,48)` | `(67,186+48n,224,48)` | 16 px title, 14 px secondary metadata; left-aligned consistently. A focused row clipped by the viewport keeps its outline inside the circle. |

Selected rows use a leading accent marker plus border/fill, never color alone. The active detail stack retains category, parent selection, and per-level scroll. Long text ends with an ellipsis in fixed rows; full values remain available in the matching detail/context path. Japanese metadata stays in the CJK font and is never transliterated.

### Alphabet interaction

- Idle rows keep normal 48 px tap behavior and vertical scrolling.
- A stationary press starts a 450 ms deadline. If the press is released, lost, or moves beyond 10 px before the deadline, cancel without a jump; vertical movement continues as list scrolling.
- At the deadline, while the pointer is still down and within slop, show the overlay immediately at the current bucket. The compact overlay is `(70,182,220,96)`, centered over the list rather than the tabs; its 32 px letter and 14 px instruction fit within radius 156. The overlay is visual-only and does not steal the pressed row.
- While active, pointer x maps continuously over the list band `x=58..302` to `#`, `A–Z`, `Other`; update the large letter during the same pointer read, without easing. Disable list scrolling until release/cancel.
- Release selects the first row in the bucket. Empty buckets show and select the next populated bucket, wrapping to the first, matching the existing S1 fixture ordering. Escape and LVGL press loss dismiss without moving scroll or changing selection. The originating row’s later click is consumed.

This remains the design and file-ownership contract for this same-PR repair; it does not add a new issue, expand into S2, or represent owner visual acceptance. Owner interaction acceptance remains pending.

## Native render verification and icon correction

The first repaired captures showed the controls centered in their hitboxes, but the custom diagonal line paths still rendered as fragments. Repositioning was not the remaining problem: the line-based symbols were not recognizable in the actual LVGL/SDL software renderer. The final implementation uses the bundled LVGL symbol glyphs above, and keeps the same centered button geometry and state changes. This removes the hand-drawn diagonal paths and adds no dependency.

The following are 360×360 frames captured from the actual LVGL 9.2.2 + SDL software renderer using `SDL_RenderReadPixels`. They are render evidence for independent source review, not owner acceptance.

| Frame | Capture |
| --- | --- |
| Now Playing, Play | ![Now Playing with Play symbol](evidence/now-playing-play.png) |
| Now Playing, Pause | ![Now Playing with Pause symbol](evidence/now-playing-pause.png) |
| Menu, Close symbol | ![Opaque Menu with Close symbol](evidence/menu.png) |
| Library, Albums | ![Library Albums with Back symbol](evidence/library-albums.png) |
| Library, Japanese artist metadata | ![Library Japanese artist metadata](evidence/library-artists-japanese.png) |
| Alphabet scrub active | ![Active alphabet scrub overlay](evidence/alphabet-scrub-active.png) |
