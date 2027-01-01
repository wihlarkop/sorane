# Cassette Deck Theme (`v1.13`)

Retro-tactile cassette deck theme (`cassette-deck`) for the FiiO SNOWSKY DISC's 360×360 circular display, registered via `ui_theme` (`src/discui/ui_theme.{h,c}`) and `src/sorane/theme.c`.

> **Verification status:** Coding-only implementation on `wihlarkop/v113-cassette-deck`. Static source review, WCAG contrast calculations, and `git diff --cached --check` were completed; host builds, unit tests, UI screenshots, and real-device checks are pending.

## 1. Design Tokens & Aesthetic

Warm brushed-graphite / smoked-acrylic cassette body with VU amber and warm ivory accents (`allow_accent_override = false`, `UI_THEME_FIXED_ARTWORK | UI_THEME_SOLID_CHROME | UI_THEME_SMOKED_CARDS`):

| Token | Hex | Role |
|---|---|---|
| `bg` / `bg_grad_top` | `#121417` | Deep smoked graphite background (flat) |
| `surface` | `#1E2126` | Brushed-graphite cassette shell & smoked charcoal cards |
| `surface_alt` | `#2A2E35` | Raised graphite / pressed key state |
| `border` | `#5B606B` | Machined bevel & smoked card hairline |
| `text_primary` | `#F4EFE6` | Warm ivory primary text & mechanical counter digits |
| `text_muted` | `#C8C2B8` | Brushed silver-ivory secondary metadata |
| `text_faint` | `#A09A90` | Subtle etched labels & disabled text |
| `accent` | `#F2A649` | Warm VU amber (play key, active icon, progress, focus ring) |
| `accent_soft` | `#3A2B18` | Smoked-amber active list pill background |
| `on_accent` | `#17130E` | Deep warm charcoal on amber |
| `danger` / `warning` / `ok` | `#FF8A80` / `#F2A649` / `#8CD99B` | Semantic status indicators |

### Layout Highlights (360×360 Circle)
- **Now Playing (`src/discui/cassette_np.c`):**
  - Brushed-graphite cassette shell (`60, 58, 240×148`, all corners inside `r <= 171 px`) with 4 corner screw details and lower cassette bridge.
  - **Label strip** (`216×48`): gently tinted from album artwork (`sample_cover_accent` over `ARGB8888` cover on `EV_COVER`/`EV_SONG` only) with strict WCAG AA contrast clamping.
  - **Translucent tape window** (`200×64`): dual spinning 3-lug sprocket hubs (`30×30` each) over dynamic ferric-oxide tape packs (`54 px` ↔ `32 px` diameter shifting subtly with track progress), guide rollers, and ferric tape ribbon.
  - **4-digit mechanical elapsed counter** (`0000`–`9999` s) in individual recessed drum cells (`14×20`) beside `mm:ss / mm:ss` and a seekable progress bar (`232×5`).
  - **Tactile deck transport keys** (`Queue`, `Prev`, `Play/Pause`, `Next`, `Menu`, `Favorite`), each `>= 44×44 px` with `LV_STATE_FOCUS_KEY` amber focus outline.
  - Gestures: tap shell/window for cover/lyrics (`coverview_open`), horizontal swipe for next/prev, upward swipe for lyrics/cover, long-press + drag on shell or drag on progress bar to seek.
- **Home (`src/discui/cassette_deck.c`):**
  - Compact cassette-shelf mini deck (`56, 62, 248×86`) with miniature dual-reel window, state/time readout, live title/artist, and progress bar.
  - Six `44 px`-tall smoked-charcoal access pills (`Library`, `Favorites`, `Folders`, `Playlists`, `Queue`, `Settings`) within the safe circular chord.
- **Lock & Screensaver (`src/discui/cassette_deck.c`):**
  - **Lock background:** dim near-black scrim (`#050608`) + paused cassette silhouette (`#090A0C` / `#242830`) to minimize lit OLED/LCD pixels behind `lock.c` text.
  - **Screensaver:** near-black (`#040506`) canvas, 12-minute `±3×2 px` burn-in shift, dim clock (`#CFC9BE`), paused cassette silhouette, and static snapshot 4-digit counter (`#A67C43`). Zero animation loop and zero per-second counter updates.
- **Lists / Dialogs / Settings (`vlist.c`, `ui.c`, `scr_settings.c`):**
  - Smoked charcoal cards (`#1E2126`, 1px `#5B606B` border), subtle amber/ivory active pill (`#3A2B18` fill, `#F2A649` border), and `2 px` amber focus ring (`LV_STATE_FOCUS_KEY`) for wheel/button navigation.
  - `discfw-dark`, `opensky*`, and `vinyl-deck` remain visually unchanged.

## 2. WCAG Contrast Math

Relative luminance $L = 0.2126 R_{lin} + 0.7152 G_{lin} + 0.0722 B_{lin}$ and contrast $(L_{hi}+0.05)/(L_{lo}+0.05)$:

| Pair | Foreground | Background | Ratio | Threshold |
|---|---|---|---|---|
| `text_primary` on `bg` | `#F4EFE6` ($L=0.8668$) | `#121417` ($L=0.0069$) | **16.11:1** | >= 4.5:1 (AA) |
| `text_primary` on `surface` | `#F4EFE6` ($L=0.8668$) | `#1E2126` ($L=0.0150$) | **14.10:1** | >= 4.5:1 (AA) |
| `text_primary` on `surface_alt` | `#F4EFE6` ($L=0.8668$) | `#2A2E35` ($L=0.0270$) | **11.90:1** | >= 4.5:1 (AA) |
| `text_primary` on `accent_soft` | `#F4EFE6` ($L=0.8668$) | `#3A2B18` ($L=0.0270$) | **11.91:1** | >= 4.5:1 (AA) |
| `text_muted` on `bg` | `#C8C2B8` ($L=0.5432$) | `#121417` ($L=0.0069$) | **10.42:1** | >= 4.5:1 (AA) |
| `text_muted` on `surface` | `#C8C2B8` ($L=0.5432$) | `#1E2126` ($L=0.0150$) | **9.12:1** | >= 4.5:1 (AA) |
| `text_muted` on `accent_soft` | `#C8C2B8` ($L=0.5432$) | `#3A2B18` ($L=0.0270$) | **7.70:1** | >= 4.5:1 (AA) |
| `text_faint` on `bg` / `surface` | `#A09A90` ($L=0.3259$) | `#121417` / `#1E2126` | **6.61:1** / **5.78:1** | >= 4.5:1 (AA) |
| `accent` on `bg` / `surface` / `accent_soft` | `#F2A649` ($L=0.4662$) | `#121417` / `#1E2126` / `#3A2B18` | **9.07:1** / **7.94:1** / **6.70:1** | >= 4.5:1 (AA) |
| `on_accent` on `accent` | `#17130E` ($L=0.0068$) | `#F2A649` ($L=0.4662$) | **9.09:1** | >= 4.5:1 (AA) |

**Dynamic cassette label clamping (`compute_label_colors`):**
- Blends 26% sampled album accent with 74% `#22252B`.
- Iteratively darkens toward `#14161A` until `sor_color_contrast(0xF4EFE6, bg) >= 5.0` AND `sor_color_contrast(0xC8C2B8, bg) >= 4.5` (with `#1E2126` fallback), guaranteeing WCAG AA >= 4.5:1 for both title and artist/album regardless of cover brightness.

## 3. Memory & Battery Profile (117.5 MiB RAM, No Swap)

- **Extra heap RAM:** Zero dynamically allocated pixel buffers (`0 B` sprite/canvas buffers; pure LVGL objects & `lv_line` primitives only).
  - Active Now Playing screen: `sizeof(struct cassette_np)` (~`360 B`) + ~36 LVGL objects (~`4–5 KB` LVGL object heap), freed on screen delete.
  - Active Home screen: `sizeof(struct cassette_home)` (~`64 B`) + ~31 LVGL objects (~`3.5–4.5 KB`).
  - Active Screensaver: `sizeof(struct cassette_saver)` (~`72 B`) + ~20 LVGL objects (~`2.5 KB`).
- **Per-frame heap allocations:** `0 B`. All `lv_point_precise_t` spoke endpoints live inline in `struct cassette_np`.
- **Reel animation cadence:** `lv_timer_t *motion` runs at `LV_CLAMP(4, ui.anim_fps, 12)` fps (`83–250 ms` period) **only** when `lv_screen_active() == scr`, `app.sys.screen_on`, `!app.sys.locked`, `!app.sys.shutting_down`, `!ui_modal_active()`, `!shade_is_open()`, `!opensky_saver_active()`, `app.mpd.state == PS_PLAY`, `!seeking`, and `power.<profile>.anim` is enabled. Otherwise the timer is immediately deleted (`stop_motion`).
- **Steady-state redraw area:**
  - Between whole-second transitions: only the two `30×30` sprocket hubs update via `lv_line_set_points` (`2 × 900 = 1,800 px`, ~`1.4%` of the 360×360 display).
  - Digit cells (`last_digits[4]`), time label (`last_time`), progress bar (`last_progress`), and tape pack diameters (`last_pack_l`/`last_pack_r`) use differential checks so unchanged elements are never invalidated.

## 4. Pending Verification Commands

Run in Linux / CI container before merging or flashing:

```sh
# 1. Host build & LVGL-free check + unit tests (incl. test_theme with 5 presets)
scripts/host-build test
scripts/host-build test-asan

# 2. Full container host tests & headless UI suite
scripts/host-test --container unit
scripts/host-test --container ui

# 3. Headless UI screenshot capture across Cassette Deck screens (Now Playing, Home, Settings, Lock, Saver)
#    plus regression screenshots for discfw-dark, opensky-dark, and vinyl-deck:
#    inspect output/host-test/artifacts/ for visual clipping, focus ring, and contrast.

# 4. Real-device verification (only after owner gates pass):
#    - Confirm reel rotation and counter stop immediately on pause, stop, lock, screensaver, modal, and screen-off
#    - Verify touch seeking (progress bar & long-press tape scrub) and wheel/button focus ring
#    - Verify RSS remains well within 117.5 MiB headroom during long playback
```
