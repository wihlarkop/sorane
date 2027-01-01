# Chrono Minimal Theme (`v1.10`)

**Status:** Implemented on branch `wihlarkop/v110-chrono-minimal` (coding only; build, host tests, UI harness screenshots, and on-device verification pending).

**Preset ID:** `chrono-minimal` (`Chrono Minimal`)
**Capabilities:** `UI_THEME_SOLID_CHROME | UI_THEME_MINIMAL_CHROME` (`allow_accent_override = true`, `UI_THEME_SKY` and `UI_THEME_WEATHER_SETTINGS` unset)

---

## 1. Design Direction & Architecture

Chrono Minimal brings a Swiss-minimal monochrome/titanium-on-obsidian watch aesthetic to the FiiO SNOWSKY DISC's 360×360 circular panel:

- **Registry integration (`ui_theme`):**
  - Token preset `"chrono-minimal"` added to `src/sorane/theme.c`.
  - Setting enum choice `chrono-minimal=Chrono Minimal` added to `ui.theme` in `src/common/settings_schema.c`.
  - Registered as built-in slot #6 (`UI_THEME_BUILTIN_COUNT 6`) in `src/discui/ui_theme.{h,c}` with `chrono_home_*`, `chrono_np_*`, `chrono_lock_*`, and `chrono_saver_content`.
  - Minimal dispatch hooks added in `scr_np.c` (`np_fav_changed` + `chrono_np_menu`), `nav.c` (status inset inside the bezel on Home/NP), `vlist.c` (hairlines, active row pill, focus ring), `ui.c` (button focus rings, bordered dialog card, accent volume bezel), and `scr_settings.c` (accented icons/chevrons), leaving `discfw-dark`, `opensky*`, and `vinyl-deck` visually untouched.
- **Home (`chrono_home_create` / `chrono_home_shown`):**
  - 350 px outer bezel hairline + 60 precomputed perimeter watch ticks (12 hour indices, 48 minute marks) with an active 4×4 px glacier-blue second pip (`r = 156 px`) that automatically pauses and hides when dimmed, locked, obscured, or screen-off.
  - High-contrast digital time (`72 px`) + compact date (`%a · %d %b`), three 84×48 destination pills (`Library`, `Playing`, `Settings`), a 224×60 bottom mini-player pill (`r_max = 155.6 px`) with circular thumbnail, progress bar, play/pause button, horizontal swipe skip, and long-press Queue shortcut, plus a 6 o'clock 44×44 `Browse` menu (`Folders`, `Playlists`, `Queue`, `Connect`).
- **Now Playing (`chrono_np_create` / `chrono_np_shown`):**
  - 352×352 outer circular progress bezel (`lv_arc`, 4 px stroke) + 12 inner hour ticks.
  - Top volume/output/format status strip (`y = 46`), centered 128×128 circular artwork disc (or minimal monogram/glyph dial when art is absent or `ui.cover_mode = none`), 44×44 side actions (`Queue`, `Play order`, `Menu`, `Favorite`), dynamic-spaced title & artist/album, thin elapsed/remaining numerals (`MM:SS` / `-MM:SS`), and 46/52/46 px transport controls inside `r <= 162.9 px`.
  - Supports tap-to-open `coverview`, swipe left/right track skip, swipe up for lyrics/cover, and long-press rotary scrubbing on the center disc.
- **Lock & Screensaver (`chrono_lock_*`, `chrono_saver_content`):**
  - Pitch-black `#000000` OLED canvas with 12 ultra-dim perimeter ticks, minute-only updates with ±3 px 12-minute pixel shift for burn-in protection, dimmed silver numerals (`#CFD8E3`), and zero animation timers.
- **Lists, Dialogs & Navigation Focus:**
  - Subtle 1 px bottom hairline separators in `vlist`, hairline-underlined section headers, `accent_soft` + `accent`-bordered active row pills, bordered `surface` dialog cards, and a 2 px `ui_color_accent()` focus ring on `LV_STATE_FOCUSED` / `LV_STATE_FOCUS_KEY` across list rows, buttons, and text inputs.

---

## 2. Design Tokens & WCAG 2.1 Contrast Verification

### 2.1 Main UI Palette (`src/sorane/theme.c`)

| Token | Hex | Luminance $L$ | Contrast vs `bg` (`#080A0D`) | Contrast vs `surface` (`#14181F`) | Contrast vs `surface_alt` (`#1E242E`) | Notes |
|---|---:|---:|---:|---:|---:|---|
| `bg` / `bg_grad_top` | `#080A0D` | `0.00298` | — | — | — | Flat obsidian dial |
| `surface` | `#14181F` | `0.00901` | — | — | — | Brushed dark titanium card/pill |
| `surface_alt` | `#1E242E` | `0.01735` | — | — | — | Pressed/raised titanium |
| `border` | `#3A4352` | `0.05523` | `1.99:1` | `1.78:1` | — | Hairline dividers & minor ticks |
| `text_primary` | `#F2F5F8` | `0.90959` | **18.11:1** | **16.26:1** | **14.25:1** | Primary text, clock, cardinal ticks |
| `text_muted` | `#A6B0BD` | `0.42834` | **9.03:1** | **8.11:1** | **7.10:1** | Subtitles, metadata, date |
| `text_faint` | `#838E9E` | `0.26641` | **5.97:1** | **5.36:1** | **4.70:1** | Sub-hour ticks, disabled labels |
| `accent` | `#6EC6FF` | `0.50921` | **10.56:1** | **9.48:1** | **8.30:1** | Glacier blue (active ring, focus, 12h tick) |
| `accent_soft` | `#1B3142` | `0.02822` | — | — | — | Active row pill (`text_primary` = **12.27:1**, `accent` = **7.15:1**) |
| `on_accent` | `#080A0D` | `0.00298` | — | — | — | On `accent` (`#6EC6FF`): **10.56:1** |
| `danger` | `#FF7A70` | `0.36349` | **7.80:1** | **7.01:1** | — | Destructive / critical alerts |
| `warning` | `#F5C257` | `0.58684` | **12.02:1** | **10.79:1** | — | Warnings |
| `ok` | `#6FE3A1` | `0.60891` | **12.44:1** | **11.17:1** | — | Connected / verified |

All text and UI stroke tokens exceed WCAG AA (**≥ 4.5:1** for normal text, **≥ 3.0:1** for large text/strokes).

### 2.2 Dim Chronograph Palette (Lock & Screensaver on `#000000`)

| Token | Hex | Contrast vs `#000000` | Usage |
|---|---:|---:|---|
| `DIM_TEXT_HEX` | `#CFD8E3` | **14.58:1** | Dimmed silver clock & track title |
| `DIM_SUBTLE_HEX` | `#8E99A8` | **7.27:1** | Battery & AM/PM tag |
| `DIM_MUTED_HEX` | `#838E9E` | **6.33:1** | Date & artist metadata |
| `DIM_HINT_HEX` | `#737D8C` | **5.04:1** | Lock screen `swipe up` hint |
| `DIM_TICK_HEX` | `#3E4856` | `2.27:1` | Decorative dim 12-hour perimeter ticks |

---

## 3. Memory & Steady-State Redraw Budget

- **Static `.bss` geometry:** `tick_pts[60][2]` + `tick_box[60][4]` ≈ **1.4 KiB** shared across Home, Now Playing, Lock, and Screensaver.
- **Offscreen pixel buffers:** **0 B** (uses pure LVGL 9.6 vector/primitive objects; zero 360×360 software bitmaps).
- **Per-frame heap allocations:** **0 B** (all screen contexts allocated once at creation and freed on `LV_EVENT_DELETE`).
- **Estimated per-screen heap (LVGL objects + screen struct):**
  - Home (`struct chrono_home` + ~85 LVGL objects): **~8–11 KiB**
  - Now Playing (`struct chrono_np` + ~35 LVGL objects, excluding shared `cover.c` cache): **~4–5 KiB**
  - Lock (`struct chrono_lock` + ~26 LVGL objects): **~3–4 KiB**
  - Screensaver (`struct chrono_saver` + ~19 LVGL objects): **~2–3 KiB**
- **Steady-state redraw area (`101,788 px²` round panel):**
  - **Home:** 2× `4×4 px` regions (`32 px²`, ~0.03%) per second for the second pip when active & un-dimmed; `0 px²/s` when dimmed, locked, or obscured; clock/date label (~11%) once per minute.
  - **Now Playing:** elapsed/remaining labels (`~170×18 px`, ~3.0%) + arc bezel delta once per second while playing; `0 px²/s` when paused or screen off. Cover rotation honors `ui.anim_fps` and `power.<profile>.anim` and pauses when hidden/dimmed/modal/shade/paused.
  - **Lock & Screensaver:** **0 px²/s** steady-state; updates once per minute with ±3 px burn-in shift.

---

## 4. Pending Verification Commands

Run the following on a Linux/Docker host before merging or flashing:

1. **Pure-C core & theme unit tests (`libsorane`):**
   ```sh
   make -C src/sorane test
   ```
   (Verifies `sor_theme_preset_count() == 5`, `"chrono-minimal"` token presence, and WCAG ≥ 4.5:1 contrast invariants in `test_theme`, plus `check-no-lvgl`.)

2. **Full containerized host build & test suite:**
   ```sh
   scripts/host-test --container unit
   scripts/host-test --container ui
   ```

3. **Headless `discui --host` screenshot capture (`360×360`):**
   Capture and visually inspect Home, Now Playing (playing with art, playing without art/monogram, paused), Lock, Screensaver, Settings root/page, and Library/Queue list under `ui.theme = chrono-minimal`:
   - `scripts/host-build all` (or inside `scripts/host-test --container`) and use the `discui` debug socket commands (`shot`, `goto nowplaying`, `goto settings`, `goto library`, `saver`, `lock`) as exercised by `test/harness/ui.py` to capture PNGs for all 6 views.
   - Re-run existing `test/test_home.py`, `test/test_nowplaying.py`, `test/test_lock_screen.py`, and `test/test_settings.py` to confirm zero regressions on `discfw-dark`, `opensky*`, and `vinyl-deck`.

4. **Real-device check (after owner gates pass):**
   - Measure RSS of `discui` with Chrono Minimal active on `117.5 MiB` Snowsky Disc hardware across Home, Now Playing, Lock, Saver, and long lists.
   - Verify wheel/button focus ring visibility, touch targets near the 360×360 bezel, and screen-dim/idle power draw.
