# v1.29 Desk Clock & Weather Station (Charging Standby Mode)

Status: **Implemented (coding-only; pending Linux/Docker host build, UI screenshot verification, and real-device V2.73 test).**

## Overview

`src/discui/scr_desk.{h,c}` adds a circular `360×360` **Desk Clock & Weather Station** standby screen for the FiiO SNOWSKY DISC when docked on a charger or opened manually from **Settings → Display → Open desk clock**.

### Layout & Features

- **Outer charging & battery arc (`344×344`, `r = 172`):** 360° ring around the bezel showing battery percentage, colored emerald (`#4CD97B`) while charging, cyan-mint (`#5CC8E6`) when full/held at charge limit, coral (`#FF7B72`) at `<= 15%` on battery, and muted sky-blue/slate otherwise, paired with 4 subtle cardinal bezel ticks (`12 / 3 / 6 / 9`).
- **Top battery badge:** `LV_SYMBOL_CHARGE` (when charging) / `LV_SYMBOL_USB` (when powered at limit/full) / battery glyph + exact percentage (`%d%%`, or `--%` when invalid).
- **Cached weather summary (Open Sky themes):** Reuses `weather_current()` from `src/discui/weather.c` with zero new network polling loops. Renders a static `20×20` procedural anti-aliased SDF weather icon (sun, night crescent moon, partly cloudy, cloud, fog, rain, thunderstorm, snow) + `"<temp>° · <condition>"`. When `weather.enabled` is on and no cached forecast is available, displays a clean `"Weather offline"` badge. Hidden cleanly when `weather.enabled` is off or on `discfw-dark` (where `weather.c` does not fetch).
- **Tabular clock & date:** `72 px` `HH:MM` (24h or 12h with `AM`/`PM`), optional fixed-width `:SS` seconds (`display.desk_clock_seconds`), and crisp date (`"%A, %d %b"`).
- **Compact mini-player strip (`248×60`):** Track title, artist, `2 px` elapsed progress bar, and an interactive `38×38` Play/Pause button (`mpdc_toggle()`). When idle with an empty queue, shows `"Nothing playing"`.
- **Quick orientation toggle (`0° / 90° / 270°`):** Bottom pill button cycling `0° → 90° → 270° → 0°` for desk stands with side/bottom USB-C placement.

---

## Settings & Entry / Exit Behavior

Defined in `src/common/settings_schema.c` (mirrored in `src/discui/lang/id.tsv`) and exposed under **Settings → Display**:

| Setting Key | Type / Choices | Default | Behavior |
|---|---|---|---|
| `display.desk_clock` | `0=Off\|1=Manual\|2=When charging` | `0` (Off) | Strictly opt-in. `2` auto-enters when `app.sys.powered` transitions `false → true`. |
| `display.desk_clock_dim_night` | `bool` (`.needs = "display.desk_clock"`) | `1` (On) | Uses dimmed night palette between `21:00` and `05:59`. |
| `display.desk_clock_seconds` | `bool` (`.needs = "display.desk_clock"`) | `0` (Off) | Enables `1 Hz` `:SS` updates; otherwise clock updates strictly on minute boundaries. |
| **Open desk clock** | Action row in Settings → Display | — | Opens `scr_desk` manually in any mode. |

### Exit & Coexistence Guarantees

- **Clean return:** Tapping the dial background (outside the Play/Pause and Rotation buttons), swiping back (`nav_back()`), pressing `KEY_ESC`, or unplugging the charger (when `auto_entered` or `display.desk_clock == 2`) pops `scr_desk` and returns to the exact previous screen.
- **Lock screen & saver preservation:**
  - Auto-enter only triggers on a `false → true` power edge in `"player"` mode when `!app.sys.locked && app.sys.screen_on && !app.sys.shutting_down` and no modal/shade/splash/first-run overlay is active.
  - `opensky_saver_tick()` skips opening the Constellation Clock Screensaver while `desk_clock_active()` is true, and exiting Desk Clock calls `opensky_saver_touch()` so the idle timer restarts cleanly.
  - `sysc.c` closes Desk Clock immediately if `!app.sys.screen_on`, `app.sys.locked`, or `!app.sys.shutting_down == false` (`!shutdown`).
  - `nav.c` skips `remember()` for `&scr_desk` so `ui.state` never persists `"desk"` as the boot start screen, and `status_set_visible()` keeps the top status bar hidden while `desk_clock_active()` is true.

---

## Anti-Burn-In Pixel Shift & Efficiency

- **Pixel shift (`±3 px`):** Every minute boundary, `scr_desk.c` advances through a 12-step perimeter loop bounded strictly within `[-3, +3]` px (`desk_shifts[12][2]`). The content container moves by `(sx, sy)` and the outer dial layer moves by `(sx / 2, sy / 2)` (`±1.5 px` on `r = 172`, max `173.5 px < 180 px` bezel).
- **Zero per-frame heap allocations:** Procedural `20×20` weather icons use static `uint8_t` buffers initialized lazily once (`1,600 B` per icon); all UI widgets are created once in `create()` and dirty-checked before updating text/style/position.
- **Minute-boundary fast path:** On `EV_SECOND` (1 Hz), if the minute has not changed and `display.desk_clock_seconds` is off (and playback is not advancing the progress bar percentage), `refresh()` returns immediately with zero LVGL invalidations.

---

## Rotation Restore Guarantee (`0° / 90° / 270°`)

In `src/discui/disp.c`, `disp_set_rotation(deg)` adds the hardware mount offset `fb.mount` (`180°` by default on the Disc) to `deg`, so `disp_rotation()` returns `(fb.mount + deg) % 360`, **not** the logical `ui.rotation` setting.

To ensure unplugging, locking, or exiting never leaves the UI sideways or upside-down:

1. `scr_desk.c` **never modifies `ui.rotation`** in settings; the desk-stand orientation (`0`, `90`, `270`) is persisted separately in `ui.state` as `desk.rotation`.
2. While active, `scr_desk.c` applies `disp_set_rotation((set_get_int("ui.rotation") + desk_rot) % 360)` and keeps `sysc.c`'s `!set ui.rotation` handler aware of `desk_clock_rotation()`.
3. `restore_rotation()` unconditionally calls `disp_set_rotation(set_get_int("ui.rotation"))` (not `disp_rotation()`, avoiding double-applying `fb.mount`) on:
   - `desk_clock_close()`
   - `LV_EVENT_DELETE` of `scr_desk` (covering `nav_back()`, `nav_home()`, `nav_open()`, and unplug)
   - Screen off (`!app.sys.screen_on`), lock (`app.sys.locked`), and shutdown (`!shutdown`).

---

## Deep Screen Sleep & Hardware Safety Compliance

- **AGENTS.md Rule 5 (Deep Screen Sleep Ban):** `scr_desk` introduces **zero** deep screen power-off, display engine scanout stop, `/dev/lcd_st77916`, `/dev/cst816t`, or touch controller sleep states. It renders a low-pixel-count dark LVGL screen using `discsys`'s existing backlight/dimming pipeline (`ui.brightness` and `SCR_DIM`), responding to `app.sys.dimmed` via `EV_SYS`.
- **No sysfs / DAC writes:** Reads `app.sys`, `app.bat`, `weather_current()`, and `CLOCK_REALTIME` (`localtime_r`) only. Touches zero sysfs paths and zero `/dev/cs43131*` nodes.

---

## WCAG 2.1 Contrast Verification (Calculated)

Relative luminance $L = 0.2126 R' + 0.7152 G' + 0.0722 B'$ and contrast ratio $CR = (L_{hi} + 0.05) / (L_{lo} + 0.05)$.

### Open Sky Twilight Dial (worst-case gradient bottom `#091628`, $L = 0.00785$)

| Element | Normal Color | Normal CR | Night-Dim Color (vs `#040B16`, $L = 0.0029$) | Night-Dim CR |
|---|---|---|---|---|
| Clock digits (`72 px`) | `#E8F1FC` | **15.9 : 1** (AAA) | `#8FA8C4` | **8.2 : 1** (AAA) |
| Date / Weather / Bat / Artist / Rot | `#A8C2DC` | **9.8 : 1** (AAA) | `#7A93AD` | **6.2 : 1** (AA) |
| Charging bolt & arc | `#4CD97B` | **10.0 : 1** (AAA) | `#34A85B` | **6.6 : 1** (AA) |
| Low-battery arc (`<= 15%`) | `#FF7B72` | **6.7 : 1** (AA) | `#C95B54` | **4.6 : 1** (AA) |
| Mini-player title (on `#0E2036` / `#081322`) | `#E8F1FC` | **14.0 : 1** (AAA) | `#8FA8C4` | **7.7 : 1** (AAA) |
| Mini-player artist (on `#0E2036` / `#081322`) | `#A8C2DC` | **8.7 : 1** (AAA) | `#7A93AD` | **5.8 : 1** (AA) |

### `discfw-dark` OLED Dial (`#000000`, $L = 0.0$)

| Element | Normal Color | Normal CR | Night-Dim Color | Night-Dim CR |
|---|---|---|---|---|
| Clock digits (`72 px`) | `#F2F5F8` | **19.3 : 1** (AAA) | `#9AA4B0` | **8.1 : 1** (AAA) |
| Date / Weather / Bat / Artist / Rot | `#B0B8C2` | **10.5 : 1** (AAA) | `#7E8690` | **5.6 : 1** (AA) |
| Mini-player title (on `#14161B` / `#0D0F12`) | `#F2F5F8` | **16.5 : 1** (AAA) | `#9AA4B0` | **7.4 : 1** (AAA) |

All foreground text, icons, and status indicators pass WCAG 2.1 AA (`>= 4.5 : 1`) in both normal and night-dim states.

---

## Pending Verification Commands

Not executed in this coding-only workspace; run in Linux / Docker CI before device install:

```sh
# 1. Host unit tests (validates settings_schema.c keys/defaults) and headless discui build
scripts/host-build test
scripts/host-build discui

# 2. Full containerized unit + UI test suite
scripts/host-test --container unit
scripts/host-test --container ui

# 3. Headless UI screenshot & state capture (charging, playing, offline, rotated)
# Inside test harness or discui debug socket (`DISCUI_HOST=1`):
#   weather 116 18        -> inject partly cloudy 18 C
#   desk                  -> open Desk Clock
#   shot desk-charging-playing.png
#   weather off           -> verify offline/hidden weather fallback
#   shot desk-offline.png
#   tap 180 308           -> toggle orientation 0 -> 90 -> 270
#   shot desk-rot90.png
#   desk close            -> confirm nav returns to prior screen and disp_rotation() restores

# 4. Real-device V2.73 verification (only after owner gates in MIGRATION-AND-RESTORE.md pass)
# - Verify Settings -> Display -> Desk clock (Off / Manual / When charging)
# - Verify auto-enter on USB-C plug-in, Play/Pause mini-bar, 0/90/270 rotation & unplug restore
# - Verify lock screen and normal SCR_DIM / SCR_OFF wake cycles with zero shutdowns or BT distortion
```
