# UX-001 — Sorane 360×360 round-screen design proposal

**Status: design-only, owner has selected direction A — Quiet Signal (2026-11-15).** Specific visual tokens, UI feature priorities and input edge rules remain proposals. This document does not authorize implementation; ROADMAP-001 #2 remains DRAFT for remaining feature decisions. Independent review found circular-geometry/layout issues at original HEAD `ea21327f2460901dea0657e192145ffe552ae8b4`, addressed below.

## Context and evidence boundary

- Live `main` at design start: `bc05a88907eb5b624004743e178a7af37b262b6e` (README-only baseline).
- Source Draft PR #1 was open at design start, at `c678adcfe834821d7eec708c2a5be4d3fcb82365` (later adjusted its `.gitignore` in the same PR). It is a C/LVGL 9.2.2 + SDL2 host preview with mock playback, a Now Playing view, a three-track Library and demo volume. It is not audio playback, stock-player IPC, a device build, or device acceptance. Check its actual merged state before source work.
- Governance PR #4 was a Draft at design start (`25eb48fb0179cf39c664528c628be9f4fcaa20d2` was a historical intermediate head); it was subsequently updated for the owner's Quiet Signal + batch-first QA preference and **squash merged into `main` at `99f8da0978efc16a560e56a51ef0dbed443b7253`**. Its AGENTS.md and parallel-execution playbook now govern further agent work; verify the latest `main` before dispatch.
- The alphabet gesture below is a Sorane proposal. It is not a verified stock UI gesture.
- This PR contains only this design specification. No source, CMake, player runtime, firmware, QEMU, or hardware work is part of it.

## Direction comparison

All three concepts use original Sorane composition and generated or rights-cleared artwork. None copies a competitor UI, brand skin, or existing album cover.

| Direction | Visual language | Type and color | Artwork and motion | Round-screen fit |
| --- | --- | --- | --- | --- |
| **A. Quiet Signal — minimal modern** | Calm, precise, music-first. Broad breathing room, one strong cover tile, thin progress indicator, restrained dividers. | Neutral sans with tabular numerals. Ink/graphite background, warm-white text, one ice-blue or mint accent. Secondary text remains readable, not faded into decoration. | Geometric color fields or abstract generated covers; no permanent ornament. Only a brief state transition; static by default. | Strongest scanability and easiest contrast control. Use the center band for metadata and transport; put small brand details at the rim only. |
| **B. Afterimage — Japanese/J-rock editorial** | Independent livehouse / liner-note energy: asymmetric title blocks, poster-like crop, short vertical rule, occasional oversized index numeral. | Bold condensed Latin display paired with a legible Japanese sans where Japanese metadata exists. Charcoal/ink, paper-white, one vermilion accent. Never render Japanese as decorative pseudo-text. | Original gig-poster textures and abstract photography-like shapes, with high-detail art kept behind a darkened or solid metadata area. Motion is a short reveal, never a continuous marquee. | Expressive art stays in the broad center. Keep text and controls on a quiet solid field; avoid edge-anchored captions that clip on the circle. |
| **C. Side B — analog/CD** | Tactile but restrained: jewel-case framing, center-label artwork, track index and a fine disc-like progress arc. No fake physical knobs. | Humanist sans for labels, tabular time; silver, charcoal and a warm amber highlight. | Static CD center label / abstract ring. No always-spinning disc; motion only follows an actual state change and can be disabled. | The circle naturally supports a disc motif, while controls remain conventional. Keep the progress arc decorative unless it has a clear labeled equivalent. |

### Trade-offs

- **Quiet Signal** is the leanest first direction: it leaves room for long labels, maintains focus on playback and needs the least animation.
- **Afterimage** gives Sorane the clearest editorial personality, with extra care needed for Japanese glyph availability, mixed-script line breaks and text contrast.
- **Side B** makes the round display feel intentional, but can overemphasize disc decoration and imply physical playback states that do not exist.
- **Owner selection:** A — Quiet Signal is selected for v0.1. Afterimage and Side B remain archived comparison ideas, not parallel design implementations. Mixing all three would weaken hierarchy.

## Proposed v0.1 visual foundation

**Selected by owner for Sorane v0.1:** Quiet Signal, dark-first, a restrained cool accent, original abstract cover art and short state changes only. Exact accent, font families and later light-mode support remain owner-reviewable. No working UI implementation is authorized by this selection.

### Round geometry and content rules

Coordinates below assume a 360×360 logical display with center (180, 180). They are layout guidance, not measurements of a physical panel mask.

- Keep essential content inside a centered safe circle with radius **156 px** (24 px inset from the logical rim). Decorative art may extend behind that circle, but labels, focus indicators and controls may not.
- A **centered square entirely inside the radius-156 safe circle** has side at most `156 × sqrt(2) ≈ 220.6 px`; prefer **216×216 px** if essential content occupies its corners. A 240×240 square would place its corners ~169.7 px from center and **violate the safe circle**. Wider individual middle-band rows are allowed only where their entire *hitbox/focus outline* fits the circle's chord at each y position; decorative content may extend outside this essential-safe region. Avoid essential controls in the top/bottom poles.
- Keep the window/canvas background dark beyond the circle so square host-window corners do not read as part of the screen. A future device mask must be checked independently.
- Use **48×48 px minimum interactive hit areas** for primary actions and navigation, even if a visible icon is smaller. Use at least 48 px row height for track rows. Keep controls separated enough that adjacent targets do not overlap.
- Titles may wrap to two lines on detail views. In compact rows, use a single-line ellipsis; never shrink below the chosen readable text size to force a full title. Provide a visible detail path to the full metadata.
- Do not put play, Back, or destination controls in the narrow outer arcs. Do not communicate selected, playing, or unavailable state with color alone.
- Review the final composition against a true circular mask at 360×360, including focus outline and longest mock title. A rectangular SDL window is not proof of device clipping behavior.

### Measured 360×360 allocation (layout contract, not working screenshot)

Use coordinate origin at the top-left. The proposed essential safe disk is centered at (180,180), radius 156: at any vertical position `y`, an essential box must fit within horizontal half-width `sqrt(156² - (y-180)²)` **at its top and bottom corners**. Include focus outlines and row interactions in the bounds. Design positions below are representative **48 px minimum square hit targets**; validate actual LVGL font metrics and pointer hitboxes in the later owner-approved build.

**Now Playing, one-screen layout (Quiet Signal):**

| Element | Proposed bounds (x, y, width, height) | Why / fallback |
| --- | --- | --- |
| **MENU** (opens a small destination panel) | (148, 32, 64, 48) | Top-pole safe: farthest corner ~151.4 px from center; one 48px-high entry, **not** three permanent tabs |
| Original cover art | (122, 82, 116, 106) | Decorative art may be larger/trimmed, essential metadata remains outside; top corners are inside safe circle |
| Title (one line) | (68, 194, 224, 25) | Ellipsis if long; full two-line title belongs to track detail or overlay instead of squeezing transport |
| Artist/album context | (80, 220, 200, 23) | One line and ellipsis; can show artist only if album text is too long |
| Progress + elapsed/total (optional) | (72, 244, 216, 18) | Omit if backend duration is unavailable; mock must say DEMO where shown |
| Prev / Play / Next hit targets | (100, 264, 48, 46), (156, 264, 48, 46), (212, 264, 48, 46) | **Minimum height is 48**: implementation must use y=262..310 or better; extreme outside corner (x100,y310) is ~152.6 px from center |
| Secondary destinations | Separate **MENU** overlay with individually ≥48px hitboxes | No always-visible 3-way bottom nav; there is insufficient safe space beneath transport |

Correct final transport allocation is **(100,262,48,48), (156,262,48,48), (212,262,48,48)**. The preceding 46px draft height is explicitly superseded. The bottom row ends at y=310; no required 48px destinations are placed below it. An alternative is to shrink/omit artwork or move metadata to another page, **not** shrink targets.

**Library Albums (similar category list for Artists/Tracks):**

| Element | Proposed bounds | Why / fallback |
| --- | --- | --- |
| Heading `LIBRARY` | (142, 32, 76, 24) | Within the narrow top arc |
| Albums/Artists/Tracks category hitboxes | (100, 66, 48, 48), (156, 66, 48, 48), (212, 66, 48, 48) | Three small labeled/icon category slots; if labels cannot fit readably, use one ≥48px category selector and a category overlay instead |
| Three visible rows | (70, 122, 220, 48), (70, 177, 220, 48), (70, 232, 220, 48) | Fits in the wide middle; max horizontal offset 110 at y280, safe chord half-width ~118; truncate long album names |
| Back to MENU/Now Playing | (156, 283, 48, 48) | At y331, radius ~153 px with x offset 24; avoids lower-pole clipping. The Back action must be meaningful and visible |
| Queue and Now Playing destinations | Through MENU, not an always-visible bottom tab bar | A fourth row or permanent nav would collide with Back/safe bounds |

The measured screen is **one possible layout**; details/Queue reuse a similar central list with fewer rows and explicit Back. Touch targets must not be obscured by text, artwork, overlays or gesture capture. If a 16px label cannot fit a 48px category control, open a labeled category selection panel rather than using unreadable glyphs. The MENU overlay itself needs separate geometry review before implementation.

### Screen sketches (conceptual, not screenshots)

**Now Playing — Quiet Signal**

```
                [MENU]
          ┌──────────────────┐
          │   abstract cover │
          │     ~116 px      │
          └──────────────────┘
            Track title
           Artist/Album
          01:24 ━━━●━━━ 03:51
          [Prev] [Play] [Next]
          (MENU opens Library / Queue)
```

Keep the time/progress row only when the backend reports meaningful position and duration. In the current mock preview, clearly mark playback values as demo state or omit them; do not imply audio is being produced. The sketch's single-line title has a detail path for long metadata; the former two-line title plus fixed bottom navigation was not safely allocatable.

**Library and album detail**

```
                 LIBRARY
         [Alb] [Art] [Tracks]
          ┌────────────────────┐
          │  Album title       │
          ├────────────────────┤
          │  Album title       │
          ├────────────────────┤
          │  Album title       │
          └────────────────────┘
                   [Back]
           (other screens via MENU)
```

The list scrolls vertically. Album detail uses a visible Back action, album/artist metadata and selectable track rows. Artist detail presents albums, then tracks. Track view presents selectable tracks with artist and album as secondary context. Preserve the same row hit area and selected-state treatment across all three categories.

**Queue**

```
                   [Back]
                  Up next
          Now playing  Track title
          1             Track title
          2             Track title
          3             Track title
          [Now Playing] [Library] [Queue]
```

For the recommended v0.1, make Queue a read-only view with a clear current-track marker. Add, remove and reorder affordances only after a queue mutation contract exists and the owner selects them.

**Settings (later / owner-selected scope)**

A compact list with explicit labels and Back: display/theme, reduced motion, and available playback preferences. Show a setting only when the host mock/backend has a defined value and action. Do not show guessed battery, Bluetooth, network, EQ, or device status in the host mock. Settings depth is not required for the lean v0.1.

## Navigation and screen flow

Provide **discoverable access** to **Now Playing, Library, and Queue** through a visible, 48px-high MENU entry and a labeled destination overlay, rather than an impossible persistent three-tab bar in the 360px circle. On Library/detail/Settings screens, show a visible Back control; the menu overlay also has an explicit close action. Back returns to the originating list/category and preserves its scroll position and selected item. If a destination is disabled/unavailable, expose that state plainly rather than routing to a blank screen.

```mermaid
flowchart TD
  NP[Now Playing] -->|Library| LIB[Library]
  NP -->|Queue| Q[Queue, read-only v0.1]
  LIB --> AL[Albums]
  LIB --> AR[Artists]
  LIB --> TR[Tracks]
  AL --> AD[Album detail]
  AR --> ARD[Artist detail]
  AD -->|select track| NP
  ARD -->|select track| NP
  TR -->|select track| NP
  Q -->|select current/queued item if supported| NP
  NP -->|Settings entry, later| SET[Settings]
  AD -->|Back| AL
  ARD -->|Back| AR
  SET -->|Back| NP
```

The flow is a proposal, not authorization for each screen. A smaller v0.1 may omit Settings, artist detail, and queue selection while preserving the explicit paths.

## Interaction specification

### Alphabet scrubber: long-press, then horizontal scrub

**Drag geometry:** the alphabet is a continuous, not 26-target, control. Map relative x across a safe central band `x=55..305` to 26 evenly spaced bins `index = clamp(floor((x-55) * 26 / 250),0,25)`; clamp pointers outside the band to A/Z. The selected letter is displayed in large text in the middle of the overlay, optionally with **sparse** tick labels (e.g. A, G, M, S, Z) as decoration. Do not render 26 tiny labeled tap targets; 250/26 ≈ 9.6 px per bin is a drag resolution, not a minimum hit area. Use a visible, focusable “Jump to letter” alternative for keyboard/accessibility and review the overlay safe-area geometry separately.

The scrubber supplements normal list use. It is not a visible 26-button keyboard and does not replace vertical scrolling or row selection.

1. **Idle:** Library list scrolls vertically. A tap selects a row. A vertical drag scrolls the list.
2. **Arm:** A stationary press on the list for **450 ms** enters scrub mode. Before the hold completes, vertical movement beyond the gesture slop (proposed 10 px) cancels the hold and scrolls normally; a tap still selects its row.
3. **Scrub:** Show a high-contrast overlay within the safe circle: a large current letter, a **continuous horizontal A–Z drag band** across the wide middle (sparse ticks optional), and “Release to jump”. Pointer/finger x maps to a letter via the explicit clamped-bin formula above. Disable list scrolling and row activation while the overlay is active.
4. **Preview:** Update the large letter as the pointer moves. For an empty letter, show the nearest populated destination (proposed tie-break: next populated letter, then previous) so release never silently does nothing. The owner should confirm this behavior and the locale ordering.
5. **Commit:** Release jumps to the first row in that populated bucket and exits overlay. Keep the destination row visibly selected/focused. If the library is empty, show the ordinary empty state and do not open the scrubber.
6. **Cancel:** Pointer cancellation, system Back/Escape, or loss of the active pointer exits without changing list position or selection. A second finger is ignored while scrubbing. No haptic feedback is assumed.
7. **Other scripts:** Latin A–Z uses locale-aware ordering only if the implementation has a specified locale source. Group digits and leading punctuation under **#**. Preserve non-Latin titles as entered; do not silently transliterate. The owner must choose whether v0.1 uses a separate “Other” bucket or locale-aware first-grapheme groups for non-Latin entries.
8. **Windows preview equivalence:** Mouse down/hold/move/up mirrors touch press/drag/release; mouse wheel remains vertical list scroll. Escape cancels. Keyboard focus should expose an alternative: focus the list, press-and-hold is not required, and arrow/page navigation plus Enter can reach the same rows. This is a proposed host interaction, subject to actual input-stack review.

### Other gestures and playback controls

| Input | Proposed behavior | Visible alternative / conflict handling |
| --- | --- | --- |
| Tap | Activate labeled button, destination, category or row | All core actions remain visible buttons/rows. |
| Vertical drag on a list | Scroll list | Axis-lock after initial movement; scrub mode is inactive until long-press completes. |
| Horizontal movement before hold | No screen change | Keep it from accidentally switching destinations; release retains current selection. |
| Long-press then horizontal move | Alphabet scrub on Library list only | Overlay shows selected letter and release instruction; Back/cancel aborts. |
| Back/Escape | Return to previous screen/list, or cancel active scrub first | Visible Back is always present on detail/Settings. Define an exit confirmation only if a future flow can lose data. |
| Volume control | Only display/adjust in a clearly labeled mock/demo control if current preview supports it | No device volume or hardware-key semantics are implied. |
| Seek/progress | Display and allow seek only with a real reported duration/position and an approved backend contract | Otherwise show no seek control or label synthetic preview values. |

Do not use a swipe as the only way to reach Queue or change screens. Hardware-button mappings require separate evidence and owner selection.

## Accessibility and resilience

- Use persistent text labels with icons for primary actions; provide accessible names for icon-only elements in the eventual LVGL accessibility/input layer.
- Use high-contrast text and control states. Aim for WCAG AA contrast where the color/text pairing permits measurement; do not rely on accent color alone for playing, selected, focus, or error.
- Use 16 px or larger for ordinary metadata and controls where practical; reserve smaller type for nonessential context only. Respect the round safe area instead of shrinking type to fit.
- Maintain visible keyboard focus in the host preview. Enter/Space activates focused controls, Escape/Back returns, and arrow/page keys navigate lists; exact bindings are owner-reviewable.
- Reduced-motion mode is a first-class setting if motion is introduced. Default to static artwork and short transitions; no spinning disc, pulsing decoration, or continuous marquee.
- Provide explicit loading, empty, unavailable and recoverable error states. Use honest copy such as “Library is empty” or “Queue unavailable”; never substitute invented tracks or claim live playback.
- Preserve list position when returning from detail. Keep labels stable as selection changes. Truncate long metadata predictably and expose full text on detail.
- Screen-reader semantics and physical touch-controller behavior are capabilities to verify against the eventual LVGL/device stack; this design does not claim they are already supported.

## Lean v0.1 proposal

**Recommended candidate scope, pending explicit owner selection:** one selected visual direction; a visible three-destination shell; Now Playing with artwork, title/artist/album, transport state and only backend-supported progress; album/artist/track Library categories; album and artist detail with track selection; the long-press alphabet scrubber; a read-only Queue; deterministic synthetic data and explicit mock labels. Keep settings shallow or omit them if needed to preserve legibility.

Defer queue editing/reordering, search, favorites/playlists, lyrics, equalizer, themes, network services, device status, audio output, real seeking/volume, MIPS integration and installation/update flows. These remain roadmap candidates, not implicitly approved features. No device capability should be represented by a host mock unless the state is clearly synthetic.

## Owner choices needed

1. **DECIDED:** Quiet Signal (direction A) for v0.1; retain the comparison as historical design alternatives.
2. Which accent, text face(s), and artwork approach should be selected? Should v0.1 be dark-only or also offer a light variant?
3. Should Library open on Albums (recommended for this scope), Artists, or a remembered category?
4. Confirm the 450 ms hold and empty-letter snapping rule, and choose non-Latin/numeric grouping and collation behavior.
5. Should Queue be read-only in v0.1, and should selecting a queued row navigate to Now Playing?
6. Which controls can the first mock truthfully expose: progress, seek, volume, shuffle/repeat? What must be omitted until a player contract exists?
7. Include Settings and reduced motion in v0.1, or defer Settings until visual direction and motion are selected?
8. Is 48×48 px the accepted minimum hit area and 16 px the minimum ordinary text size for this display?

## Suggested future issue split (not created)

These are dependency proposals only. The owner selected Quiet Signal and prefers **one cohesive feature batch with a single end-of-batch Windows manual preview**, while retaining firmware-free CI build/smoke checks; other feature selections remain draft. This document alone does not authorize source implementation.

| Proposed slice | Strict dependency | Parallel eligibility after dependencies | Scope boundary |
| --- | --- | --- | --- |
| **Shared round-screen shell and navigation** | PR #1 independently reviewed and merged to the target base; owner selects design direction and v0.1 scope | Single writer for navigation/shared screen primitives. Other work may proceed read-only meanwhile. | Safe area, visible destinations, Back/selection behavior, common target and text conventions. Keep `src/ui.c` single-writer while monolithic. |
| **Playback metadata/state contract and mock catalog** | Owner selects which playback states to show; common state/data shape reviewed and merged before screen writers split | May run beside shell only if paths are disjoint and the agreed interface exists; otherwise serialize. | Explicit synthetic state; metadata needed by screens; no IPC or real audio. |
| **Now Playing presentation** | Merged shell + agreed metadata/state contract + design selection | Can run beside Library presentation if modules/files and APIs are disjoint. | Artwork, metadata, transport, progress only where supported, empty/unavailable states. |
| **Library categories and detail** | Merged shell + agreed track/album/artist data shape + design selection | Can run beside Now Playing presentation under disjoint file reservations. | Album/artist/track list, detail, row selection, Back and preserved scroll. |
| **Alphabet grouping and scrub interaction** | Library list and sort/group contract reviewed and merged | Follows Library; not parallel with changes to the same list/gesture files. | A–Z mapping, hold/axis conflict, preview, cancel/release, edge cases and non-Latin policy. |
| **Read-only Queue** | Shared track shape and current-queue semantics reviewed and merged; owner selects Queue | Can run beside screen work only with a disjoint module and stable contract. | Display current/up-next truthfully; no reorder or mutation until a separate contract is approved. |
| **Settings and motion/accessibility refinements** | Owner selects the settings included; selected visual tokens and screen shell merged | Independent additions only in disjoint modules; serialize any shared navigation/token changes. | Reduced motion and any selected UI settings; do not invent device indicators. |

The strict source gate is that PR #1 is reviewed and merged before production source features depend on its host foundation. PR #4 has been **merged**; its AGENTS.md applies to future implementation. For an explicitly approved **single bounded batch issue**, the parent can coordinate isolated file-disjoint workers behind one merged shared interface and deliver one integrated Draft PR; do not request manual Windows preview per feature. Other cross-issue strict dependencies still require independently merged PRs. The exact implementation DAG, file reservations and issue granularity should be finalized only after the owner selects a direction/features and updates ROADMAP-001. No feature implementation issues are created by this proposal.

## Review and acceptance boundary

This is a written concept and interaction specification, not a rendered prototype, source UI, host visual acceptance, firmware/QEMU result, or hardware validation. Independent read-only design reviews informed this proposal. No build, firmware, QEMU or hardware action was performed. The next step is independent ChatGPT exact-HEAD review of this repaired Draft PR, followed by confirmation of the outstanding visual tokens/feature choices. Do not merge, create implementation issues, or start implementation from this document alone.

Refs #3 and #2.
