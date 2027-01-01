# USB DAC Audiophile Screen (`v1.36`)

Design and verification notes for the upgraded **USB DAC** mode view in
[usbdac_view.h](../../src/discui/usbdac_view.h) and
[usbdac_view.c](../../src/discui/usbdac_view.c), hooked from `K_USBDAC` in
[scr_mode.c](../../src/discui/scr_mode.c).

## Scope

- Only `K_USBDAC` uses `usbdac_view_create()` / `usbdac_view_refresh()`.
- `K_STORAGE`, `K_BTRX`, `K_AIRPLAY`, and `K_RTP` layouts and handlers in
  [scr_mode.c](../../src/discui/scr_mode.c) are untouched.
- All `Back to player` confirmation flows (`on_leave`, including `mode_always`)
  and volume slider IPC (`vol_changed` -> `sysc_send("vol %d", ...)`) are reused
  verbatim.
- All new user-facing English strings are mirrored in
  [id.tsv](../../src/discui/lang/id.tsv).

## Real Telemetry vs. Known Gaps

| UI element | Source | Honest behavior |
| --- | --- | --- |
| USB connection state | `app.sys.usb` (`discsys` `bat.vbus`) | Drives status dot and `Standby` vs. `No USB`. |
| Sample rate (`kHz`) | `app.sys.uac_rate` (`discuac.c` -> `uac rate=<hz>` -> `!uac`) | Supports `32`, `44.1`, `48`, `88.2`, `96`, `176.4`, `192`, `352.8`, `384` kHz. Shows `Standby` / `No USB` when `0`. |
| Bit depth / format badge | **Not reported** by `discuac` or `discsys` | Shows `USB Audio` while streaming (never fabricates `16-bit`, `24-bit`, `32-bit`, or `DSD`). `S14usbgadget` sets `c_ssize=4` (fixed 32-bit USB transport container) and `discuac.c` opens `SND_PCM_FORMAT_S32_LE`; source track bit depth is unavailable to userspace. |
| Output endpoint | `set_get_bool("audio.spdif")` and `app.sys.jack` (`35` / `44`) | Analog mode shows `USB > CS43131 > 3.5mm` or `4.4mm`. S/PDIF mode shows `USB > S/PDIF` because `discd.c` powers off the CS43131 (`dac_off()`) when `audio.spdif` is enabled. Note: `sys.jack` tracks the most recently active jack (`35` or `44`), not live plug-removal state. |
| DAC filter pill | `set_get("audio.filter")` (`settings_schema.c`) | Analog mode cycles `fast_ll`, `slow_ll`, `slow_pc`, `fast_pc`, `nos`, `wideband` via `sysc_set("audio.filter", id)` (`discsys` saves, broadcasts `!set`, and reloads `discd` after 300 ms). Unknown values display `Unknown`. S/PDIF mode shows `Filter · Bypassed` (non-clickable). |
| Volume arc, slider, `%` | `app.sys.volume` (`!vol` / `!state`) | Analog mode syncs the 270-degree outer arc, slider, and `%` readout. S/PDIF mode hides the slider and indicator sweep and shows `S/PDIF · Fixed level`. |
| Boot persistence | `app.sys.mode_always` | Appends `· Always on` to the hero state badge when set; `on_leave` keeps the `"Leave for good and restart as a player?"` confirmation. |

## DAC & Memory Safety

- **AGENTS.md rule 4:** `usbdac_view.c` never opens, kills, or replaces
  `/dev/cs43131`, `/dev/cs43131c`, or `src/discd/disc_hook.c`. Filter changes go
  exclusively through `sysc_set("audio.filter", ...)` so `discd` remains the
  sole owner of DAC sequencing.
- **No polling / zero per-frame heap churn:** Refreshes run solely on
  `EV_SYS | EV_VOLUME | EV_SETTINGS`. The view caches last-rendered values
  (`last_rate`, `last_jack`, `last_filter`, `last_vol`, `last_usb`,
  `last_spdif`, `last_always`) and skips LVGL updates when state is unchanged.
  An `LV_EVENT_DELETE` handler clears static widget pointers when leaving the
  screen.

## 360x360 Circular Geometry & WCAG AA Contrast

All widget corners were checked analytically against the `360x360` bezel
(`R = 180`) and the inner edge of the `344x344` 270-degree volume arc
(`R_inner = 167`; bottom 90-degree gap open across `45°..135°`, `x = 58..302`):

- **Outer volume arc:** `344x344` centered, `rotation = 135°`, `0..270°`, width
  `4 px` (Open Sky) / `5 px` (`discfw-dark`).
- **Inner concentric ring:** `308x308` centered, `1 px` hairline.
- **Header (`● USB DAC`):** `y = 28..50` (clear of arc and bezel).
- **Hero card:** `216x96` at `y = 56..152`, `radius = 22/20` (top corners
  `r = 164.4 < 167`, visually pulled further inward by rounding).
- **Signal-path row:** centered at `y = 160`, max width ~`284` (`r <= 144`).
- **DAC filter pill:** height `34 px` + `ext_click_area(6)` (`46 px` touch
  target) at `y = 198..232`.
- **Volume row / S/PDIF fixed label:** `236x30` at `y = 242..272`
  (`r <= 151`).
- **`Back to player` button:** height `40 px`, aligned `BOTTOM_MID -32`
  (`y = 288..328`), inside the open bottom arc gap (`r <= 170.2`, `9.8 px`
  inside bezel at unrounded corners).

### WCAG Contrast Summary (computed via sRGB luminance formula)

| Theme | Worst surface / background | Primary text | Accent | Back button |
| --- | --- | --- | --- | --- |
| Open Sky Light | White `@ LV_OPA_70` over `#B4C9DE` | `#082E51`: **11.91:1** | `#064568`: **8.79:1** | `#FFFFFF` on `#064568`: **10.20:1** |
| Open Sky Light (raw sky) | `#B4C9DE` | `#082E51`: **8.13:1** | `#064568`: **6.00:1** | — |
| Open Sky Dark | Surface `#103C60 @ 96` over `#6B4A50` | `#F1FAFF`: **8.75:1** | `#BCF5FF`: **7.78:1** | `#071B42` on `#BCF5FF`: **14.18:1** |
| Open Sky Dark (raw sky) | `#6B4A50` | `#F1FAFF`: **7.30:1** | `#BCF5FF`: **6.49:1** | — |
| `discfw-dark` | Card/pill `#121212` | `#FFFFFF`: **18.73:1** | Teal `#009688`: **5.10:1** | `#000000` on `#009688`: **5.72:1** |
| `discfw-dark` (bg) | `#000000` | `#FFFFFF`: **21.00:1** | Teal `#009688`: **5.72:1** | — |

Notes:
- Avoided `white @ 34` glass on Open Sky Dark (`#BCF5FF` drops to `4.59:1` on
  `#6B4A50`) by tinting Open Sky Dark glass with `ui_color_surface()`
  (`#103C60 @ 96`), raising accent contrast to `7.78:1`–`8.35:1`.
- Avoided `#262626` (`surface_alt`) behind `#009688` text on `discfw-dark`
  (`4.12:1`, below AA). Cards/pills use `#121212` (`5.10:1`).

## Optional `v1.9` Audio Ring Note

`v1.9` is intentionally **not** merged here. If paired later, the `308x308`
non-interactive concentric `inner_ring` created in `usbdac_view_create()` sits
in the ideal radial band between the `344x344` volume arc (`R = 172`) and the
hero card corners (`R <= 164`) for a subtle optional level/activity ring without
altering vertical spacing.

## Verification Status (Coding Only)

Not run in this coding-only pass (no compiler, Docker, or UI harness invoked):

- Host build & unit tests:
  - `scripts/host-test --container`
  - `make -C src/discui host HOST_LVGL=<lvgl-dir> LV_CONF_DIR=<conf-dir>`
- UI screenshot captures (host harness) to visually confirm layout and font
  metrics (including `ui.font` Small / Medium / Large):
  - Idle (unplugged `No USB`, USB connected `Standby`)
  - Streaming `44.1 kHz`, `96 kHz`, `352.8 kHz`, `384 kHz`
  - Output modes: `3.5mm`, `4.4mm`, `S/PDIF` (fixed level + `Filter · Bypassed`)
  - Filter cycling across all 6 values + `mode_always` (`· Always on`)
  - Themes: `opensky-light`, `opensky-dark` (dusk/dawn/day/night), `discfw-dark`
- Real-device V2.73 hardware verification (only with explicit owner approval):
  - Switch to USB DAC mode from Settings, connect host, verify live rate
    switching, jack toggle (`3.5mm` / `4.4mm`), S/PDIF fixed level, hardware
    volume slider & arc tracking, DAC filter switching audible/register reload
    without pops or `/dev/cs43131*` contention, and `Back to player` restart.
