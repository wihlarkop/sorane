# Open Sky Audio Ring & VU Meter (v1.9)

Optional, opt-in live audio visualization for the 360×360 round Open Sky UI.

- **Ring mode (`ui.meter=1`):** 24 subtle radial perimeter ticks around the outer edge (`r = 170..176`), active on Open Sky **Home** and **Now Playing**. Left half reflects left-channel energy (bass at 6 o'clock sweeping upward to treble at 12 o'clock); right half mirrors the right channel.
- **VU mode (`ui.meter=2`):** twin curved stereo L/R VU arc meters flanking the album art (`r = 146..152`, angles `212°..238°` and `302°..328°`) with fast-attack/gentle-decay ballistics, 600 ms peak-hold dots, and a hot-zone accent (`>= -4.8 dBFS`), active on Open Sky **Now Playing**.
- **Off (`ui.meter=0`, default):** zero meter LVGL widgets allocated, zero shared-memory opens, zero timers, and zero DSP work in `disc_eq.c`.

## Architecture

```text
MPD -> ALSA disc_eq (dac / spdif / bt / usb)
          |
          |  post-EQ read-only level tap (integer only, wait-free seqlock)
          v
    /run/disc_meter  (64-byte mmap, mode 0600, $DISC_RUN_DIR/disc_meter)
          ^
          |  seqlock reader + monotonic consumer heartbeat
          v
    discui (src/discui/opensky_meter.{h,c}, Open Sky only, <= 20 fps)
```

Because `board/disc/rootfs-overlay/etc/asound.conf` routes `disc` (DAC), `disc_spdif`, `disc_bt`, and `disc_usb` through `type disc_eq`, tapping inside `src/discd/disc_eq.c` covers all four outputs without double-buffering audio, adding an MPD `fifo` output, or touching DAC hardware.

## Shared-Memory Layout (`src/common/include/disc/meter.h`)

`struct disc_meter` is exactly **64 bytes** (`_Static_assert` verified under C11), naturally aligned with zero padding holes, and lives at `disc_run_path("disc_meter")` (`/run/disc_meter` on device, `$DISC_RUN_DIR/disc_meter` in host tests).

| Offset | Size | Field | Description |
| --- | --- | --- | --- |
| `0` | `4` | `magic` | `0x444D5452` (`"DMTR"`) |
| `4` | `4` | `version` | `1` |
| `8` | `4` | `seq` | Seqlock counter (odd while writing, even when stable) |
| `12` | `4` | `consumer_hb_ms` | Monotonic ms written by active UI consumer (`0` = inactive) |
| `16` | `4` | `last_audio_lo` | Low 32 bits of producer `CLOCK_MONOTONIC` ms |
| `20` | `4` | `last_audio_hi` | High 32 bits of producer `CLOCK_MONOTONIC` ms |
| `24` | `2` | `peak_l` | Left peak linear amplitude (`0..65535`) |
| `26` | `2` | `peak_r` | Right peak linear amplitude (`0..65535`) |
| `28` | `2` | `rms_l` | Left RMS linear amplitude (`0..65535`) |
| `30` | `2` | `rms_r` | Right RMS linear amplitude (`0..65535`) |
| `32` | `8` | `band_l[4]` | Left 4-band RMS (`bass`, `low-mid`, `high-mid`, `treble`) |
| `40` | `8` | `band_r[4]` | Right 4-band RMS (`bass`, `low-mid`, `high-mid`, `treble`) |
| `48` | `4` | `rate` | Sample rate in Hz (informational) |
| `52` | `12` | `reserved[3]` | Zeroed for future expansion |

### Concurrency & ABI Notes

- **32-bit atomics only:** all atomic loads, stores, and CAS use `uint32_t` (`__atomic_*`) so no `libatomic` dependency (`__atomic_load_8` / `__atomic_store_8`) is introduced on 32-bit MIPS32r5.
- **Single-CAS wait-free producer:** `disc_eq.c` checks `seq & 1` and advances `seq` with `__atomic_compare_exchange_n`; if another writer is mid-update, it drops that meter frame immediately with zero spinning or blocking.
- **Multi-open safety:** `meter_open()` uses `O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW` (mode `0600`), verifies `S_ISREG`, calls `ftruncate()` only when `st_size < sizeof(struct disc_meter)`, and initializes `magic`/`version` only when absent or mismatched (so opening a second output does not reset an active peer's heartbeat or sequence). `meter_close()` calls `munmap()` only and does not `unlink()` the file.
- **Permissions:** on device, `discd`, `mpd`, and `discui` all run as `root` via `/etc/inittab`, so mode `0600` restricts access appropriately while still working under a single user in `$DISC_RUN_DIR` host tests.

## Real-Time Audio & DAC Safety Invariants

1. **No DAC changes:** `/dev/cs43131`, `/dev/cs43131c`, `src/discd/disc_hook.c`, and MPD output configuration are untouched.
2. **Zero allocation / locks / logging in `eq_transfer`:** `open`/`fstat`/`ftruncate`/`mmap` run once in plugin open; `munmap` runs in `eq_close`. The PCM transfer path performs zero `malloc`, zero blocking locks, and zero logging.
3. **Zero overhead when inactive:** `meter_tap()` reads `consumer_hb_ms` first; when it is `0` (meter Off, screen off, lock screen, screensaver, modal/shade open, paused/stopped, or on a non-Open-Sky theme), it returns immediately before calling `clock_gettime()` or touching PCM samples.
4. **Stale heartbeat cutoff:** when `consumer_hb_ms` is non-zero but older than `DISC_METER_STALE_MS` (`500 ms`), all meter DSP math is skipped immediately.
5. **Pure integer DSP:** samples are normalized to signed Q15 in `[-32767, +32767]` with explicit `INT16_MIN` / `INT32_MIN` guards, covering all four `eq_fmt` formats (`EQ_S16`, `EQ_S24`, `EQ_S24_3`, `EQ_S32`) and 1–2 channels (mono mirrors to L/R). High sample rates (`> 64 kHz`) decimate toward ~48 kHz. The 4-band split uses three 1-pole shift filters with sign-safe rounding toward zero (`meter_sar`), and RMS uses integer `meter_isqrt64` (no floating-point, no NaN/Inf, no `-lm` calls).
6. **Pointer & stride guards:** checks `nch` bounds, `dst[c] != NULL`, and `dstep[c] >= fmt_width` before reading any byte; falls back silently if `/run/disc_meter` cannot be opened or mapped so audio playback never fails.

## Memory, CPU, and Battery Gating (`discui`)

- **Lazy widget creation:** widgets for Ring or VU mode are built only when first activated; users with `ui.meter=0` pay zero widget/shm/timer cost.
- **Immediate timer stop:** `opensky_meter_sync()` deletes the LVGL timer, clears `consumer_hb_ms` to `0` (only if this instance owns the heartbeat), releases its shm ref (unmapping when refcount hits `0`), resets ballistics, and hides widgets whenever any gate fails:
  - `!ui_theme_is_opensky()`
  - `!app.sys.screen_on || app.sys.shutting_down`
  - `app.sys.locked || opensky_saver_active()`
  - `ui_modal_active() || shade_is_open()`
  - `app.mpd.state != PS_PLAY`
  - Screen is not the active top screen (`scr_home` for Ring only; `scr_np` for Ring and VU)
  - `ui.meter` is `0` (or `2` on Home)
- **Redraw cap & dirty-rect minimization:**
  - Timer capped at `50 ms` (~20 fps max).
  - Each of the 24 Ring ticks is an `lv_line` placed in a tight ~10×14 px bounding box, updated only when its quantized step changes (`0..12`).
  - VU arcs skip `lv_arc_set_value()` below delta `8/1000` (0.8%); peak-hold dots skip repositioning below `12/1000` (1.2%).
  - Zero per-frame heap allocations; missing, wrong magic/version, or stale (`> 500 ms`) shm degrades silently to zero levels with open retries throttled to `1000 ms`.

## Settings & Translations

- **Schema (`src/common/settings_schema.c`):** `E("ui.meter", "0", "0=Off|1=Ring|2=VU", "display", "Audio meter")`
- **Settings UI (`src/discui/scr_settings.c`):** shown under **Display** only when `ui_theme_is_opensky()` is true so `discfw-dark` layouts remain unchanged.
- **Translations (`src/discui/lang/id.tsv`):** `Audio meter`, `Ring`, `VU`.

## Geometry Check (360×360 Round Display)

- **Open Sky sky ring / progress arc:** `r = 164..168`, orbiting sun/moon orb `14×14` centered at `r = 168` (`r = 161..175`).
- **Audio Ring:** `r_out = 176`, `len = 2..6 px` (`r = 170..176`), `3 px` rounded stroke, completely outside the `r = 168` progress arc and clear of status bar (`y = 24`), clock, dots, carousel, player card, sleep chip, wings, cover, and playback buttons.
- **VU Mode (Now Playing):** arcs `304×304` (`r = 147..152`, centerline `149.5`, width `5 px`), left `212°..238°` (rising clockwise), right `302°..328°` (`LV_ARC_MODE_REVERSE`, rising counter-clockwise), clear of halo (`r = 98` at `(180, 142)`), wing buttons (`(52, 133)` / `(308, 133)`, radius `22`), and status bar (`x = 107..253`, `y = 24..42`).

## Pending Verification (Not Run — Coding-Only Branch)

This branch was produced in coding-only mode (no builds, tests, Docker, UI harness, or device runs were executed). Run the following checks before merging or flashing:

1. **Host tests & compilation (Linux / Docker):**
   - `scripts/host-test --container` (verifies `src/common/test/test_settings`, `src/common` build with `meter.h`, `src/discd/libasound_module_pcm_disc_eq.so` compile with `-Wall -Wextra`, and `src/discui` host build with `-Wall -Wextra`).
   - Confirm zero `-Wfloat-conversion`, `-Wsign-compare`, or `-Wmaybe-uninitialized` warnings in `disc_eq.c` and `opensky_meter.c`.
2. **MIPS32r5 target Buildroot build (GitHub Actions `workflow_dispatch`):**
   - Confirm `libasound_module_pcm_disc_eq.so` and `discui` link cleanly with no undefined `__atomic_*_8` symbols against uClibc-ng.
   - Verify `disc_eq.so` installs cleanly and `check-abi.sh` passes.
3. **Standalone shm / DSP edge-case test (optional follow-up):**
   - Feed `EQ_S16`, `EQ_S24`, `EQ_S24_3`, `EQ_S32` buffers including `0`, `INT16_MIN`, `INT32_MIN`, `INT32_MAX`, mono, and stereo into `disc_eq.c` with stale/zero vs fresh `consumer_hb_ms`.
   - Verify `sizeof(struct disc_meter) == 64`, seqlock consistency under concurrent reader/writer, and silent fallback when `DISC_RUN_DIR` is unwritable.
4. **UI harness screenshots (host LVGL build):**
   - Open Sky Light & Dark Home with `ui.meter=1` (Ring) at silence, mid-level, and peak — verify perimeter ticks do not overlap clock, weather, carousel, dots, player card, sleep chip, or sun/moon orb.
   - Open Sky Light & Dark Now Playing with `ui.meter=1` (Ring) and `ui.meter=2` (VU) — verify flank arcs, `L`/`R` labels, and peak-hold dots do not overlap wings, halo, status bar, pill, title/artist, or transport buttons.
   - Verify `discfw-dark` Display settings hide `Audio meter` and no `discfw-dark` screen changes.
5. **Real-device checks (only after owner approval per `MIGRATION-AND-RESTORE.md`):**
   - Confirm zero audio glitches/xruns across DAC (3.5/4.4 mm, 44.1–384 kHz), S/PDIF, Bluetooth, and USB DAC with `ui.meter=0/1/2`.
   - Confirm whether stock Linux 4.4.94 MIPS uses vDSO for `CLOCK_MONOTONIC` when `consumer_hb_ms != 0`.
   - Measure CPU delta (`top` / `/proc/stat`) and battery draw on `ui.meter=0`, `1`, and `2` while playing, paused, locked, screensaver active, and screen off.
