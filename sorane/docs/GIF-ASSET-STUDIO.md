# GIF & Custom Asset Studio (`v1.33`)

Open **Personalize → GIF Studio** in `discfw-flasher` (`flasher-app`) to convert any local **GIF, PNG, or JPEG** into a Disc-ready `GIF89a` asset cropped or fitted for the FiiO SNOWSKY DISC's **360 × 360 circular screen**, preview it live inside a 360 × 360 Disc bezel, export locally, or send it directly to `/media/sd/CustomCover/` over Wi-Fi/SSH.

## Disc firmware limits (`v1.5` `saver_gif`)

The companion optimizer matches the streaming decoder limits in `src/discui/saver_gif.c` and `src/discui/gif_saver.c`:

| Constraint | Value | Source / Reason |
| --- | --- | --- |
| Max canvas dimensions | `360 × 360` px | Native Disc display (`MAX_SIDE = 360`) |
| Target size presets | `180` / `240` (default) / `320` / `360` px | Square 1:1 output matching circular mask |
| Hard file size cap | `2,000,000` B (2 MB) | `MAX_FILE_BYTES` in `saver_gif.c` |
| Recommended file target | `<= 800 KiB` | Fast SD card streaming & snappy playback |
| Max per-frame GIF block | `256 KiB` | `MAX_FRAME_BYTES` per-frame decoder budget |
| Minimum frame delay | `67 ms` (~15 fps max) | `saver_gif.c` clamps delays `< 67 ms` to `67 ms` |
| Input file / dimension guard | `<= 32 MiB`, `<= 8192 × 8192`, `<= 32 MP`, `<= 120` frames | PC decompression-bomb & memory guard |

## Idle-GIF RAM budget math

On the Disc (`117.5 MiB` usable RAM, no swap), `gif_saver.c` + `saver_gif.c` allocate:

1. **LVGL display frame buffer (`playback.pixels`):** `360 × 360 × 2` B (RGB565) = `259,200` B (`253.1 KiB`)
2. **Streaming GIF canvas (`saver_gif.canvas`):** `W × H × 2` B (`259,200` B at `360 × 360`, `115,200` B at `240 × 240`, `64,800` B at `180 × 180`)
3. **Disposal-3 restore buffer (`saver_gif.restore`):** `W × H × 2` B *only* if a frame uses GIF Disposal Method 3 (`Previous`). GIF Studio always encodes with `DisposalMethod::Background`, keeping `restore` at **0 B** (`~526 KiB` at `360 × 360`, `~386 KiB` at `240 × 240`).
4. **Fixed decoder & LZW tables:** `~20 KiB` (`prefix[4096]` + `suffix[4096]` + `stack[4096]` + palettes + structs), plus `32 KiB` when `saver.gif_rotate` scans `CustomCover`.
5. **Worst-case target:** even at `360 × 360` with `restore` + `gif_list`, total runtime RAM stays at `~811 KiB <= 820 KiB` (`~800 KiB` budget target).

### Live budget badge thresholds

- **Green:** `<= 360 × 360`, `<= 800 KiB` GIF file, `<= 256 KiB` per frame, `<= 600 KiB` runtime RAM
- **Amber:** `> 800 KiB` (still `<= 2 MB` hard cap) or `> 600 KiB` RAM (still `<= 820 KiB`) or source frames truncated at 120
- **Red:** Exceeds `360 × 360`, `2 MB` file cap, `256 KiB` per-frame cap, or `820 KiB` RAM budget (export/upload blocked)

## Optimization, preview & zero-idle-CPU timer

- **Framing:** **Center Crop** (`Cover`) fills the circular bezel edge-to-edge; **Contain Fit** (`Contain`) letterboxes the entire frame on obsidian black (`#000000`).
- **Subsampling & Palette:** Uniformly samples up to `12 / 24 / 36 / 60 / 120` frames while summing skipped frame durations so playback speed is preserved, and quantizes via exact palette (`<= max_colors`) or `NeuQuant` (`48 / 96 / 128 / 256` colors). Optional **Auto-fit within ~800 KiB Disc budget** steps down colors, frames, and resolution if needed.
- **Circular Preview & Idle CPU:** Shows the quantized output inside a 360 × 360 circular mask with **Play / Pause**, `‹` / `›` frame stepping, frame scrubber slider, and optional mini idle-clock & ring overlay styled with the active **Theme Studio** palette. The Slint `TimerMode::SingleShot` animation timer runs **only** while **GIF Studio** is the active tab AND playing (`> 1` frame, no modal/upload running), stopping immediately on tab switch, pause, scrub, or close (`~0%` idle CPU).

## Safe export & SSH upload (`/media/sd/CustomCover/`)

- **Filename validation:** Accepts `[A-Za-z0-9._-]`, requires `.gif` suffix (normalized if omitted), rejects leading `.` or `-`, `..`, `/`, `\`, and non-ASCII/control characters.
- **Local export:** Rejects symbolic links/reparse points and writes atomically via a same-directory temp file + `sync_all`.
- **Wi-Fi / SSH upload:** Reuses `SshSession` and `RemoteShell`, guards `/media/sd` and `/media/sd/CustomCover` against symlinks, temporarily remounts a read-only SD card `rw`, streams to a `mktemp -d` staging file, verifies `sha256sum` before `mv -fT` to `/media/sd/CustomCover/<safe_name>.gif`, cleans up staging, and restores `ro` mount state.

## Pending verification

This feature was delivered as coding-only (`cargo`, `rustc`, builds, tests, and screenshots were not executed locally). Run from `flasher-app/` when verification is authorized:

```sh
# 1. Core unit tests (decompression-bomb guard, crop/fit geometry, filename rules, PNG->360x360 GIF round-trip, RAM math, mock SSH SHA-256 upload)
cargo test -p discfw-flasher-core gif_studio::tests

# 2. Full workspace unit tests & release builds
cargo test --workspace
cargo build --release
cargo build --release --no-default-features

# 3. Render Slint UI screenshots (includes gif_studio.ppm)
DISCFW_SCREENSHOT_DIR=/tmp/sorane-flasher-shots \
  cargo test -p discfw-flasher -- render_ui_screenshots --ignored --exact
```

Interactive manual checks on desktop + real Disc (after separate owner authorization for device testing):
1. Load a real animated anime/idol GIF (e.g. > 500 px wide, > 60 frames), toggle **Center Crop** vs **Contain Fit**, adjust size (`180 / 240 / 320 / 360`), max frames, and palette colors, and verify the live circular preview and Green/Amber/Red RAM badge update cleanly.
2. Toggle **Show mini idle clock & ring overlay**, switch starter palettes in **Theme Studio**, and verify the overlay adopts the active palette.
3. Verify Play/Pause, scrubber, and switching away from **GIF Studio** stop animation updates immediately (zero idle CPU).
4. Push a generated `.gif` to `/media/sd/CustomCover/` over Wi-Fi, verify `sha256sum` on the Disc, and play it via **Settings → Display → Screensaver style → My GIF → Choose GIF**.
