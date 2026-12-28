# Open Sky on LVGL 9.6 — Screen & Token Specification (Sorane Next)

Status: **Draft design spec** (no `src/discui/*` changes yet).
Target UI base: `discfw` `src/discui/` (LVGL **9.6.0**, XRGB8888, software renderer, TinyTTF runtime fonts, `360×360` round panel).
Companion modules (LVGL-free, pure ISO C11):
- `src/sorane/include/sorane/theme.h` / `src/sorane/theme.c` (tokens, presets, WCAG contrast, round-screen safe-area geometry)
- `src/sorane/include/sorane/membudget.h` / `src/sorane/membudget.c` (`/proc/meminfo` + `/proc/pagetypeinfo` `HighAtomic` budget & cover-decode admission)

---

## 1. Scope & Principles

1. **English-first scope.** All primary UI copy, labels, empty states, and acceptance tests target English first (`en`). User metadata (track titles, artists, albums, folders, playlists) continues to use `discui`'s existing TinyTTF fallback chain (`DejaVu Sans` + `Droid Sans Fallback` CJK + `Montserrat` icons). Non-Latin complex shaping (Indic/HarfBuzz) is explicitly out of scope for v1 until Buildroot toolchain support is verified.
2. **Design port, not code transplant.** As established in research report D §2.4, Sorane's `ui/theme_opensky.c` (317 lines) cannot be dropped directly onto `discui`. Open Sky is ported as **semantic tokens + layout geometry + screen acceptance criteria** while preserving `discui`'s original `discfw-dark` theme and 9 accents as selectable presets.
3. **No `if (theme == "Open Sky")` branches in screens.** All visual differences flow through `struct sor_theme_tokens` (and, where a screen changes layout structure such as Home or Now Playing, an explicit screen layout variant vtable). Never poke children with `lv_obj_get_child()` after layout.
4. **Honest motion on software rendering.** X2000 software rendering only (no 2D acceleration). Static two-stop vertical gradients (`LV_GRAD_DIR_VER`) replace full-screen blurred cover backdrops. Respect `ui.anim_fps` and power-profile animation toggles.

---

## 2. Token Mapping (`sor_theme_tokens` → LVGL 9.6)

### 2.1 Built-in presets

| Token | `discfw-dark` | `opensky-light` | `opensky-dark` | LVGL 9.6 property / usage |
|---|---:|---:|---:|---|
| `bg` | `#000000` | `#F8FCFF` | `#1C5278` | `lv_obj_set_style_bg_color(root, ..., 0)` / gradient bottom stop |
| `bg_grad_top` | `#000000` | `#1689D5` | `#071B42` | `bg_color` top stop with `bg_grad_color = bg`, `LV_GRAD_DIR_VER` |
| `surface` | `#1A1A1A` | `#FFFFFF` | `#103C60` | Card/sheet fill (`bg_opa`: `COVER` or `60–70%` glass on sky) |
| `surface_alt` | `#262626` | `#EAF6FC` | `#17476B` | Raised/pressed row, secondary button, placeholder art tile |
| `border` | `#3A3A3A` | `#B7D7E8` | `#43718D` | 1 px hairline border (`border_width = 1`, `border_opa = 20–100%`) |
| `text_primary` | `#FFFFFF` | `#082E51` | `#F1FAFF` | Primary titles, labels, active icons (≥ 4.5:1 contrast verified) |
| `text_muted` | `#A0A0A0` | `#315B78` | `#A2C6D7` | Subtitles, metadata, timestamps, hints (≥ 4.5:1 contrast verified) |
| `accent` | `#009688` (default) | `#06628E` | `#51CEE3` | Active arc, indicator, selected state, primary icon, play tint |
| `accent_soft` | `#143D39` | `#D3EAF5` | `#2B6384` | Pressed/selected subtle fill, inactive arc track |
| `danger` | `#FF453A` | `#C4121E` | `#FF6D65` | Destructive actions, errors, low-battery critical |
| `warning` | `#FFC400` | `#A93C00` | `#FF716E` | Partial failures, OTA caution, warnings |
| `ok` | `#4CAF50` | `#1B7A34` | `#34C759` | Connected, done, verified |

All 9 `discui` accents remain selectable (`ui.accent`):
`teal #009688`, `cyan #00BCD4`, `blue #2196F3`, `purple #9C27B0`, `pink #E91E63`, `red #FF2A2A`, `orange #FF8000`, `amber #FFC400`, `green #4CAF50`.
`sor_theme_apply_accent()` updates `accent` and computes a harmonious `accent_soft` blend against `surface`.

### 2.2 Shape, spacing, and typography tiers

- **Spacing:** `space_xs=4`, `space_sm=8`, `space_md=12`, `space_lg=16`, `space_xl=24` px.
- **Radii:** `radius_compact=12` (thumbnails, compact rows), `radius_card=22` (`18` on `discfw-dark`), `radius_pill=999` (round buttons, switches, chips).
- **Font tiers (mapped to `app.font` TinyTTF slots in `src/discui/main.c`):**
  - `font_xs` (13 px): timestamps, format tags, badges.
  - `font_sm` (14–16 px): `app.font.s` — secondary row text, date, captions.
  - `font_md` (16–19 px): `app.font.m` — primary list labels, buttons, body.
  - `font_lg` (20–23 px): `app.font.l` — Now Playing track title, emphasis values.
  - `font_title` (22 px): `app.font.title` — screen headers (`HEADER_Y = 30`).
  - `font_clock` (72 px): `app.font.clock` — Home & Lock clock.
- **Note:** Open Sky presets pass WCAG AA (≥ 4.5:1) for both `text_primary` and `text_muted` against `bg` and `surface` (enforced by `test_theme.c`).

---

## 3. Round-Screen Safe-Area Contract

Physical panel: `360×360` circular mask, center `(180, 180)`, radius `180 px`.

- **Invariant:** Every interactive control's bounding box `[x, x+w] × [y, y+h]` must pass `sor_rect_in_round_screen(x, y, w, h, 180, margin)` where:
  - `margin = 0` is the absolute hard clip limit (CI failure).
  - `margin = 10` (effective radius `170 px`) is the default safe margin for text and buttons.
  - `radius = 166 px` is the canonical Now Playing seek ring (`127° → 413°`, clockwise).
- **Minimum touch target:** `44 × 44 px` (matching `SOR_MIN_TOUCH_PX`), using `lv_obj_set_ext_click_area()` only inside unobstructed space.
- **PR #74 regression rule:** A `70×34` button placed at `(263, 47)` has its top-right corner at `(333, 47)` — **202.7 px from center** (`> 180 px`), visibly clipped by the circular bezel. `test_theme.c` locks this exact coordinate as a failing case.
- **Row list geometry:** Standard `vlist` screens keep `HEADER_Y = 30`, `CONTENT_Y = 62`, header width `≤ 230 px`, and row width/padding inside the chord width at the row's `y` (top/bottom rows taper slightly inside the circle; edge band stays free for bezel scroll).

---

## 4. Memory Safety & Cover Decode Contract

Device constraint (report C §5.1, §5.5, §6): `117.5 MiB` Linux RAM, no swap/zram, kernel `HighAtomic` can trap up to ~`16 MiB` while still counted inside `MemAvailable`.

- Before decoding any cover image in `cover.c` (or allocating a growing row array in `mpdc.c`), call `membudget.h`:
  1. Parse `/proc/meminfo` and `/proc/pagetypeinfo` (`sor_mem_parse_all`).
  2. Compute `usable_bytes = saturating(MemAvailable - HighAtomic)`.
  3. Run `sor_mem_check_cover_ex()` with codec (`SOR_COVER_PNG` / `SOR_COVER_JPEG`), checked dimensions (`≤ 6 Mpx`), file size (`≤ 12 MiB`), decode budget (`≤ 16 MiB`), and reserve (`≥ 12 MiB`).
  4. On `SOR_MEM_SKIP_LOW_MEM` or any `REJECT_*`, retain placeholder artwork and log the verdict token (`sor_mem_verdict_name()`). Never OOM-kill the UI.
- **PNG decoding upgrade:** `src/discui/cover.c` currently calls `png_image_finish_read()` into a full RGBA buffer (up to ~`36 MiB` peak with a 12 MiB file). Switch to row-by-row libpng decoding (`png_read_row`) so peak RAM drops below `4 MiB` even at `2400×2400`.
- **Row growth guard:** Use `sor_mem_can_grow_bytes(snap, cfg, cur_count, new_count, elem_size, &new_bytes)` before `realloc()` so transient `old + new` allocation never breaches the `12 MiB` reserve.

---

## 5. LVGL 9.2.2 → 9.6 Migration Pitfalls

Observed from `src/discui/` vs `sorane/ui/` (report D §2.1, §2.4):

| Area | LVGL 9.2.2 (`sorane/ui/`) | LVGL 9.6 (`src/discui/`) | Migration rule |
|---|---|---|---|
| Visibility / flags | `lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN)` / `clear_flag` | Uses helper `lv_obj_set_hidden(o, bool)`, `lv_obj_set_clickable(o, bool)`, `lv_obj_set_scrollable(o, bool)` | Prefer LVGL 9.6 setters consistently; avoid mixing idioms |
| Label scrolling | `LV_LABEL_LONG_SCROLL_CIRCULAR` | `LV_LABEL_LONG_MODE_SCROLL_CIRCULAR` | Use the `LONG_MODE_` enum names in 9.6 |
| Fonts | Prebaked C bitmap fonts / FreeType+HarfBuzz | Runtime TinyTTF (`mmap`'d TTF) + Montserrat icon fallback | Do not add per-theme bitmap fonts to `discui`; use `app.font` slots driven by token pixel sizes |
| Theme / styling | `TC()/TF()` macro hooks + post-build restyling (`lv_obj_get_child`) | `lv_theme_default_init(d, app.accent, ...)` | Apply `sor_theme_tokens` at widget creation time (style init helper), never via post-layout child indexing |
| Screen transitions | `fb_pan.c` glide compositor (2 extra frames, 1 MiB) | Direct `/dev/fb0` partial flush (`2 × 1/4` screen) | Keep partial flush default; evaluate Disco's glide compositor separately as a measured optimization |
| Events & modals | Custom `ui_on(action, tier)` | `screen_ops` + `nav_*` + `ui_modal_*` | Preserve every `screen_ops` entry, back gesture, and modal dismiss path verbatim |
| Color format | XRGB8888 | XRGB8888 (RGB565 fallback in `disp.c`) | Store tokens as RGB24 (`0xRRGGBB`); convert with `lv_color_hex(tok)` so RGB565 fallback stays automatic |
| Rounded clipping | `clip_corner = true` on cards/art | Same, but software cost rises with large radii | Use `clip_corner` only on small thumbnails/cards (≤ 180 px), never on the full-screen root |

---

## 6. Screen-by-Screen Mapping (`src/discui/`)

All 16 screen modules (including sub-views registered in `src/discui/ui.h`) keep their exact `screen_ops` names, navigation stack behavior, and core MPD/discsys commands.

| Module / `screen_ops` | Open Sky Visual Design | Key Tokens & Geometry | Explicit Acceptance Criteria |
|---|---|---|---|
| **`scr_home`** (`home`) | Static 2-stop vertical sky gradient (`bg_grad_top → bg`). **Clean destination switcher** OR 2×3 icon grid variant: centered clock (`font_clock`), short date (`text_muted`), single active destination icon+label with left/right directional arrows (44 px) + horizontal swipe, and a single frosted mini-player card (`(70, 234, 220, 76)`, `radius_card=22`, 48 px thumb + 2 px progress bar). Keep `discfw-dark` 2×3 tile grid intact when `discfw-dark` is selected. | `bg_grad_top`, `bg`, `surface` (60–70% opa), `border` (20% opa), `text_primary`, `text_muted`, `accent`, `accent_soft` | All 6 destinations reachable (`Playing`, `Folders`, `Playlists`, `Library`, `Queue`, `Settings`). Mini-player card & nav arrows pass `sor_rect_in_round_screen(..., 180, 0)` (bottom corners stay within 170.3 px). Clock readable at 1 m. Contrast ≥ 4.5:1. |
| **`scr_np`** (`nowplaying`) | Uninterrupted sky gradient, no cover-derived backdrop. Outer seek ring (`ring_radius=166`, `ring_stroke=3` track / `2` indicator, `127°→413°`, knob `text_primary`). Center artwork (`172×172` static/rotating `radius=16`, or `180 px` vinyl disc + `86 px` label). Compact 3-line metadata (`y=192/216/234`, widths `260/238/218`). Single transport row (`y=264–268`, Prev/Next `44 px`, Play/Pause `52 px` with `accent` 30% fill). Elapsed/total times (`y=321`). Side actions (Queue/Menu/Cover mode) `44 px` circular glass buttons. | `bg_grad_top`, `bg`, `accent`, `accent_soft`, `text_primary`, `text_muted`, `surface_alt` | Ring seek drag works smoothly without triggering back/shade. Play/Pause/Prev/Next ≥ 44 px and never overlap metadata. Rotating/vinyl animations honor `ui.anim_fps` & pause when modal/screen-off. Format line (`FLAC 44.1 kHz / 16 bit`) never clips horizontally. |
| **`coverview`** (fullscreen modal overlay) | Edge-to-edge album art (`360×360` circularly framed) or centered synced lyrics page (`LINE_W = 280`, top/bottom `70 px` fade scrims matching `bg_grad_top`/`bg` or `scrim`). Active lyric line `text_primary` (`font_lg`); surrounding lines `text_muted` (`font_md`). `TAP_GUARD_MS = 200` preserved. | `bg`, `surface`, `text_primary`, `text_muted`, `accent` | Tapping art/lyrics switches page or exits cleanly. Lyrics lines wrap within 280 px chord with zero clipped descenders. Auto-scroll keeps active line centered vertically without jumping during manual hold (`HOLD_MS = 4000`). Uses `membudget` admission; shows placeholder on low RAM. |
| **`scr_library`** (`library`) | Sky gradient root, transparent `vlist` container, centered title (`HEADER_Y = 30`, width `230 px`), rows separated by subtle `border` hairline (40% opa) with `surface_alt` pressed state. Group headers in `accent` uppercase (`font_xs`). Letter jump badge pill uses `surface` + `accent`. | `bg_grad_top`, `bg`, `surface`, `surface_alt`, `border`, `text_primary`, `text_muted`, `accent` | All browse views (`Songs`, `Albums`, `Artists`, `Album Artists`, `Genres`, `Recent`) render inside safe horizontal chords. Active playing song highlighted with `accent`. Empty/loading states legible (≥ 4.5:1). Opening 30k+ songs does not trigger unchecked `realloc` OOM. |
| **`scr_folders`** (`folders`) | Same sky `vlist` treatment as `scr_library`. Folder icons tinted `accent` (or `text_muted` on `opensky-light` if preferred); song icons `text_muted`; CUE sheets distinct icon/badge. Subpath shown in header scroll-circular label. | `bg_grad_top`, `bg`, `surface_alt`, `border`, `text_primary`, `text_muted`, `accent` | Long folder names scroll cleanly inside 230 px header. Back navigates up one folder before popping screen. Hold context menu (`Play`, `Add to queue`, `Add to playlist`) passes safe-area check. Scan-then-act busy toast clearly readable. |
| **`scr_playlists`** (`playlists`), **`scr_playlist`** (`playlist`) | Sky `vlist` with warm/accent playlist glyph. `scr_playlist` displays track count subtitle and drag/move/remove affordances via hold menu. Creation/rename text modal uses themed input surface + `accent` confirm pill. | `bg_grad_top`, `bg`, `surface`, `surface_alt`, `border`, `text_primary`, `text_muted`, `accent`, `danger` | Create, rename, reorder, delete, and M3U import all visually confirm via `ok`/`danger` themed toasts. "Add to playlist" dialog buttons never clip circular edge (fixes Disco 5.0.1 class bug). Empty playlist shows helpful English prompt. |
| **`scr_queue`** (`queue`) | Sky `vlist` where currently playing row displays `accent` indicator/left bar and `surface_alt` translucent fill. Compact track duration right-aligned in `text_muted`. Footer/menu actions (`Clear`, `Save as playlist`) styled as `accent`/`danger` pills inside safe area. | `bg_grad_top`, `bg`, `surface_alt`, `border`, `text_primary`, `text_muted`, `accent`, `danger` | Active track auto-scrolls into view on open. Queue move/remove/clear keep `vlist` indices synced after MPD update. Clear confirmation modal highlights destructive action in `danger`. |
| **`scr_eq`** (`eq`), **`scr_eq_presets`** (`eq_presets`) | Sky root with output-route cards (`DAC`, `BT`, `USB`) using frosted `surface` cards (`radius_card=22`, 1 px `border`), showing active preset summary and toggle switch (`accent` ON, `accent_soft` OFF). Preset picker separates `My Presets` and `Built-in` with `font_xs` `accent` headers. | `bg_grad_top`, `bg`, `surface`, `surface_alt`, `border`, `text_primary`, `text_muted`, `accent`, `accent_soft`, `ok` | Output switches & preset rows ≥ 48 px height. Active EQ indicator visibly distinct without relying on color alone (label + icon/state). Creating a new preset navigates cleanly to `scr_eq_edit`. |
| **`scr_eq_edit`** (`eq_edit`), **`scr_eq_param`** (`eq_param`), **`scr_eq_filter`** (`eq_filter`) | Sky root with response curve canvas on `surface` card (`border` grid lines at 30% opa, curve stroke `accent` 2 px, 0 dB baseline `text_muted`). Graphic band sliders & parametric spin controls use `accent_soft` track, `accent` fill, `text_primary` knob. Filter type picker uses `vlist` modal. | `bg_grad_top`, `bg`, `surface`, `surface_alt`, `border`, `text_primary`, `text_muted`, `accent`, `accent_soft`, `danger` | Curve canvas fits inside horizontal chord with zero corner clipping. Band dB values, freq, and Q stay readable at ≥ 4.5:1. Preamp/clip warning shown in `warning`/`danger`. Save/Revert/Delete buttons ≥ 44 px and inside safe area. |
| **`scr_net`** (`wifi`, `bluetooth`) | Sky root with frosted status header card (radio toggle + connected SSID/device in `ok` + signal/codec badge). Network & paired device rows in `vlist` with clear state icon + right-aligned lock/battery/codec tag. Password prompt uses themed `ui_text_input`. | `bg_grad_top`, `bg`, `surface`, `surface_alt`, `border`, `text_primary`, `text_muted`, `accent`, `ok`, `warning`, `danger` | Connection state never uses color alone (shows text label + icon). Connecting/pairing spinner/toast clearly distinct from connected (`ok`) and failed (`danger`). All action buttons (Scan, Forget, Disconnect, Codec) fit inside circular safe area. |
| **`scr_settings`** (`settings`), **`scr_settings_page`** (`settings_page`) | Sky `vlist` with category rows (Display, Audio, Power, System, Network, About) and right-aligned current value in `text_muted`. Theme & Accent pickers show live color swatches (`ui_pick_swatches`) including `discFW Dark`, `Open Sky Light`, and `Open Sky Dark`. Switches/sliders match `accent` / `accent_soft`. | `bg_grad_top`, `bg`, `surface`, `surface_alt`, `border`, `text_primary`, `text_muted`, `accent`, `accent_soft` | Changing theme preset or accent updates active screen immediately without restart and persists across reboot. Every setting page header & bottom row clear the circular edge. Boolean toggles have ≥ 44 px hit zone. |
| **`scr_mode`** (`mode`) | Sky root with centered mode selector cards (`Local`, `USB DAC`, `AirPlay`, `RTP`/receiver) on frosted `surface` tiles (`radius_card=22`). Active mode card gains 2 px `accent` border + `ok` status dot + label. | `bg_grad_top`, `bg`, `surface`, `surface_alt`, `border`, `text_primary`, `text_muted`, `accent`, `ok`, `warning` | Switching mode displays clear status (`active`, `waiting`, `ip/ssid`) and a visible Back/Exit action inside safe area. Text wraps cleanly for long SSIDs/peer names. |
| **`scr_about`** (`credits`, `changelog`) | Sky root with scrollable `ui_text_box` inside safe chord (`width ≤ 260 px` centered). Version badge, build hash, license (GPL-3.0-or-later), and QR modal (`fixed` black-on-white high contrast card for reliable phone scanning). Changelog markdown headers tinted `accent`. | `bg_grad_top`, `bg`, `surface`, `text_primary`, `text_muted`, `accent` (plus fixed `#000`/`#FFF` for QR) | QR code renders pure `#000000` on `#FFFFFF` regardless of theme polarity so camera scanners work reliably. Changelog text legible (≥ 4.5:1) with clean scroll margins. |
| **`lock`** (lock overlay) | Sky gradient scrim (`bg_grad_top → bg`, `LV_OPA_COVER` when locked) with battery/status row (`BAT_Y = 24`), centered clock (`CLOCK_Y = 54`, `font_clock`), rounded album art thumbnail (`COVER_R = 12`), track/artist (`SONG_Y = 268`), and bottom slide-to-unlock hint (`UNLOCK_PX = 60` drag threshold). | `bg_grad_top`, `bg`, `text_primary`, `text_muted`, `accent`, `ok`/`warning`/`danger` (battery) | Drag unlock threshold (`60 px`) prevents accidental wake-tap presses (matching Disco 5.0.2 PR #73 lesson). Battery low/critical clearly highlighted with icon + percentage. Cover art respects `lock_cover_px` and `membudget`. |
| **`shade`** (pull-down quick settings) | Frosted sky drawer (`surface` 88–95% opa + 1 px `border` rim, `bg_grad_top` veil behind). Top grabber pill (`text_muted`), compact quick-toggle tiles (Wi-Fi, BT, Output, Cover Mode, Brightness slider, Lock/Power) using `radius_pill` / `radius_compact`, active state `accent`. `OPEN_PX = 80` threshold preserved. | `bg_grad_top`, `surface`, `surface_alt`, `border`, `text_primary`, `text_muted`, `accent`, `accent_soft`, `danger` | Every toggle label fits without clipping (fixes Disco 5.0.1 Tide quick-settings name clipping class bug). Tiles ≥ 44 px. Drag up/tap scrim closes cleanly without leaking touch events to the screen underneath. |
| **`otaview`** (OTA update overlay) | Sky root with centered disc-progress visualization (`DISC_R = 105`, `HUB_R = 44`, `DISC_CY = 140`): outer disc track `accent_soft`, verified/written sector blocks `ok` / `accent`, laser dot `text_primary`, percentage and phase label (`Downloading`, `Verifying`, `Writing`, `Trial boot`) below disc. | `bg_grad_top`, `bg`, `surface`, `accent`, `accent_soft`, `ok`, `warning`, `danger`, `text_primary`, `text_muted` | Progress is honest (never fake percentage; matches DESIGN_SYSTEM principle 5). Failure state switches accent to `danger` with clear error code/label and safe recovery text. Block map and text labels stay strictly inside `r = 170 px` safe zone. |

---

## 7. Verification Checklist (for future implementation PRs)

- [ ] `test_membudget` and `test_theme` pass cleanly with `/std:c11 /W4 /WX` (MSVC) and `-std=c11 -Wall -Wextra -Werror` (GCC/Clang).
- [ ] Headless `discui --host` screenshots captured at `360×360` for all 16 screen modules in `discfw-dark`, `opensky-light`, and `opensky-dark`.
- [ ] Automated safe-area check verifies every interactive widget passes `sor_rect_in_round_screen(..., 180, 0)` (and flags any control exceeding `margin = 10` for review).
- [ ] Automated WCAG AA check verifies text contrast ≥ 4.5:1 on both Open Sky presets across all 9 `ui.accent` overrides.
- [ ] Device memory check verifies RSS and `MemAvailable - HighAtomic` during 30k-song browse and `2400×2400` PNG cover decode.
