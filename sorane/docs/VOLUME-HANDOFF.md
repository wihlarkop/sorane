# Safe Volume Handoff Between Outputs (v1.7)

This document maps every audio output transition in `discsys` / `discui`, documents the safety gaps closed by the v1.7 lane, records the exact interaction and merge rule with v1.1 sleep fade-out (`wihlarkop/v11-opensky` commit `bb905bb`), and lists the pending verification steps and safe real-device checklist.

## Hard safety boundary

Per `AGENTS.md` rule 4, this work does **not** open, kill, or reorder `/dev/cs43131`, `/dev/cs43131c`, or DAC PCM sequencing outside `MPD + libdisc_hook.so + discd`, and does **not** change DAC power sequencing or gain registers. All changes live in `discsys`, `src/common/settings_schema.c`, and `discui` (`sysc.c` toast formatting + `id.tsv`).

## Settings added

Defined in `src/common/settings_schema.c` (auto-rendered on **Settings → Audio** by `src/discui/scr_settings.c`):

| Key | Type | Default | Range | Notes |
| --- | --- | --- | --- | --- |
| `audio.safe_volume` | bool | `1` (on) | `0`/`1` | Caps volume when connecting/switching to a non-S/PDIF output. Only lowers, never raises. |
| `audio.safe_volume_max` | int | `30` | `0`–`100` % | Maximum level applied on connect when `audio.safe_volume` is on. Disabled in UI when `audio.safe_volume` is off. |

First-time output defaults in `src/discsys/volume.c`:

- `vol.jack35`: `15` % (`HEADPHONE_DEFAULT`)
- `vol.jack44`: `10` % (`BALANCED_DEFAULT`, lower because 4.4 mm balanced is louder at the same percentage)
- `vol.bt.<MAC>` / `vol.usb.<VID:PID>`: `15` % (`HEADPHONE_DEFAULT`)
- `vol.spdif`: `100` % (`SPDIF_DEFAULT`, bit-perfect; **not** capped by `audio.safe_volume` and **not** ramped)

Legacy migration in `volume_init()` (called from `src/discsys/main.c` right after `cfg_init()` in **all** modes):

- Reads legacy `vol.dac` (default `15`).
- If `vol.jack35` is absent, seeds it to `MIN(legacy, 15)`.
- If `vol.jack44` is absent, seeds it to `MIN(legacy, 10)`.
- A newly created slot can never start louder than the old `vol.dac` value.

## Codebase discrepancy noted

- `docs/USAGE.md` still states that `bt.abs_volume` is off by default, whereas `src/common/settings_schema.c` already defaults `bt.abs_volume` to `"1"` on `main` (`7a387fb`). This lane keeps that existing default and documented behavior intact.

## Transition table

The common safe handoff pipeline is:

1. **Begin (`volume_route_begin`)**: cancel any ramp, leave absolute-volume probing without restoring headset to 127, mark `ready = false`, call `set_mpd(0)` then `apply_hw(0)`, set `sys.volume = 0`, emit `!vol pct=0 out=<old> src=quiet`.
2. **Pause / switch**: pause MPD if playing, switch MPD outputs atomically (only 1 enabled), verify `enabled == 1`.
3. **Finish (`volume_route_finish`)**: apply active EQ file (`eq_apply_active()`), park the internal DAC when moving to BT/USB (`park_dac()`), apply level `0` on the new output (`volume_apply_level(0, "handoff")`), mark `ready = true`. Any failure at steps 1–3 calls `volume_route_abort()`, which mutes and pauses playback so failure always leaves the quieter level.
4. **Target & ramp (`volume_handoff.c`)**:
   - Unplugged analog DAC: target `0`, no toast.
   - S/PDIF in Player mode: stored `vol.spdif` (no safe-volume cap, no ramp), immediate toast.
   - S/PDIF in fixed modes (USB DAC / AirPlay / RTP): fixed `100`, no `set_mpd`, toast.
   - All other outputs: `MIN(stored, safe_volume_max)` (if `audio.safe_volume=1`), further capped by active sleep-fade ceiling (`volume_fade_limit`).
   - Ramp: 1 initial quiet tick (`80 ms`) for already-open ALSA EQ reload, then `5 × 80 ms` linear steps (`480 ms` total).
   - Output toast (`!toast kind=output out=... pct=... eq=... text=...`) is emitted when the ramp completes (or immediately on instant apply / user cancel).

| Transition | Volume slot / target | EQ applied | Order of operations | Could audio play at the wrong level briefly? | Gaps closed in v1.7 |
| --- | --- | --- | --- | --- | --- |
| **3.5 mm → 4.4 mm** | `vol.jack44` (default `10`), capped by `safe_volume_max` | `eq.jack44` | `volume_route_begin()` **before** changing `sys.jack` → pause if playing → `eq_apply_active()` → `0` → 480 ms ramp → toast | No in `discsys` software/attenuation path (hardware transient of physical plug insertion is outside `discsys`). | Previously shared `vol.dac` and switched `eq_apply()` without muting or ramping. Now separated, migrated safely, muted first, EQ applied while quiet, ramped. |
| **4.4 mm → 3.5 mm** | `vol.jack35` (default `15`), capped by `safe_volume_max` | `eq.jack35` | Same as above | No in `discsys` path. | Same as above. |
| **Jack out (last plug)** | `0` (remembered slot preserved) | Unchanged | `volume_route_begin()` → update `in35=in44=false` → `output_device_changed(OUT_DAC)` finishes at `0` (no toast) → `on_jack(false)` pauses if `audio.pause_jack_out=1` | No. Muted immediately before pause even if `audio.pause_jack_out=0`. | Previously did not mute when unplugged; pressing vol+ while unplugged could leave a high level. Now clamped to `0` while unplugged. |
| **Jack in (same jack or new jack)** | Active jack's slot (`vol.jack35` or `vol.jack44`), capped by `safe_volume_max` | Active jack's EQ | `volume_route_begin()` → update `in35`/`in44`/`sys.jack` → `output_device_changed(OUT_DAC)` → EQ → `0` → 480 ms ramp → toast | No in `discsys` path. | Previously `if (sys.jack == was) return;` skipped re-plugging the same jack. Now detects `was_plugged != now_plugged`. |
| **Both jacks plugged (overlap)** | `MIN(vol.jack35, vol.jack44)` in Player mode, capped by `safe_volume_max` | Last-inserted jack's EQ | `volume_route_begin()` → update overlap state → `output_device_changed(OUT_DAC)` → EQ → `0` → 480 ms ramp → toast | No in `discsys` path; both jacks share CS43131 analog output so capping to the quieter slot protects whichever pair is worn. | Uses `hw_jack_overlap()` to cap to the quieter slot. |
| **BT connect** | `vol.bt.<MAC>` (default `15`), capped by `safe_volume_max` | `eq.bt` or per-headset `eq.btname.<alias>` | `volume_route_begin()` → pause → switch MPD to `BT` → `eq_apply_active()` → `park_dac()` → `0` → abs-vol probe (if wanted) → 480 ms ramp → toast | No in `discsys` path; abs-vol probe runs with MPD at `0` until headset echoes verified target `0`. Note: when `abs_set` raises from `0` over D-Bus, step 1 raises MPD to `100` while AVRCP is still at `0` before sending step 1's AVRCP level. | Previously switched outputs and applied volume without begin/quiet/ramp or EQ-while-quiet ordering. |
| **BT disconnect** | Falls back to `OUT_DAC` (active jack, or `0` if unplugged) or `OUT_USB` | Target output's EQ | If held for `BT_HOLD_MS` (6 s) without `sys.bt_dev` cleared: muted immediately (`volume_route_begin()`). When switching: pause if `audio.pause_bt_loss=1`, switch MPD, EQ, `park_dac()`, `0`, ramp → toast | No. | Previously could fall back without muting first during the hold window. |
| **BT headset A → B** | `vol.bt.<B>` (default `15`), capped by `safe_volume_max` | Headset B's EQ | `headset_set()` calls `output_device_changed(OUT_BT)` → `volume_route_begin()` → `abs_device()` resets probe → EQ → `0` → probe → ramp → toast | No. | Previously called `volume_device_changed(OUT_BT)` directly without muting or ramping. |
| **BT abs volume ON → OFF** | Keeps current target (does not raise) | Unchanged | `abs_leave(true)` schedules AVRCP `127` after `RESTORE_MS` (2 s); `volume_ramp_start(target, show, true)` immediately drops MPD from `100` → `target` | No; MPD attenuation drops first, headset rises to `127` 2 s later. | Preserved documented behavior with explicit failure abort. |
| **BT abs volume OFF → ON** | Keeps current target (or `abs_target`) | Unchanged | `abs_prepare()`: `set_mpd(0)` → probe headset to `0` → verify → ramp to target. On `-ENOTSUP`: toast `"no absolute volume"`, `av.failed = true`, fallback ramp in software volume. | No; probe stays muted at `0`. | Uses unified ramp and abort-on-error path. |
| **USB DAC attach (HW or SW vol)** | `vol.usb.<VID:PID>` (default `15`), capped by `safe_volume_max` | `eq.usb` | `volume_route_begin()` → pause → switch MPD to `USB` → `eq_apply_active()` → `park_dac()` → `0` → 480 ms ramp → toast. HW vol pins MPD at `100` when `pct > 0`. | No in `discsys` path. | Previously lacked quiet/EQ/ramp ordering and safe-volume cap. |
| **USB DAC detach** | Falls back to `OUT_BT` or `OUT_DAC` (or `0` if unplugged) | Target output's EQ | `apply_hw(0)` skips `usbvol 0` because `sys.usbdac.state != "ready"`; `set_mpd(0)` mutes → pause if `audio.pause_usb_loss=1` → switch MPD → EQ → `0` → ramp → toast | No. | Fixed critical bug where calling `hw_usbvol(0)` on an already-detached card returned `err usbvol` and aborted the fallback switch. |
| **S/PDIF ON / OFF (Player mode)** | ON: `vol.spdif` (default `100`, **no** safe cap, **no** ramp). OFF: active jack slot (capped by `safe_volume_max`, ramped; `0` if unplugged). | `eq.spdif` / active jack EQ | `output_spdif_changed()`: `hw_volpct(0)` first → sets `awaiting_mpd = true` → `volume_route_begin()` → MPD restarts → `output_on_mpd_connect()` → `volume_route_finish()` | No. Analog DAC is muted before service restart and remains muted while `awaiting_mpd`. | Keeps bit-perfect S/PDIF at 100% by default; safe-caps and ramps when returning to analog. |
| **S/PDIF ON (USB DAC / AirPlay / RTP modes)** | Fixed `100` (no `set_mpd`) | `eq.spdif` | `output_device_changed(OUT_DAC)` → `volume_route_begin()` → `volume_route_finish()` sets `sys.volume = 100`, toast. `volume_set()` shows `"S/PDIF has a fixed level in this mode"`. | No (analog DAC is off/muted). | Preserves existing documented fixed-level behavior. |
| **Boot restore** | Player: runs via `output_on_mpd_connect()`, capped by `safe_volume_max` (or `0` if unplugged). Non-player modes: `vol.btrx`/`vol.airplay`/`vol.rtp` via `hw_init()` / `connect_watch()`. | Active output's EQ | `volume_init()` migrates `vol.dac` before `mode_init()` / `hw_init()` / `mpdc_init()`. `ready` stays `false` until `volume_route_finish()` completes. | No; `volume_on_mixer()` clamps MPD to `0` while `!ready`. | Fixed `volume_init()` not being called in `MODE_PLAYER`. |
| **MPD reconnect / restart** | Active output's slot, capped by `safe_volume_max` (unless S/PDIF) | Active output's EQ | On idle lost: `volume_mpd_lost()` cancels ramp, clears `ready`, resets `mpd_level`. On connect: `mpdc_refresh(true)` (clamps mixer to `0` while `!ready`) → `output_on_mpd_connect()` resolves outputs (even if MPD restored a gone USB/BT output) → full handoff. | No. | Eliminated `volume_output_changed()` race on `MPD_IDLE_OUTPUT` and boot reconnect. |
| **`discd` reconnect** | Active output's slot, capped by `safe_volume_max` (unless S/PDIF) | Active output's EQ | `hw.c:connect_watch()` calls `reload`, reads `status` and updates jack state; if jack update didn't trigger `output_device_changed(OUT_DAC)`, calls `output_device_changed(sys.output)`. | Brief window only if `discd` crashed and restarted mid-stream (outside `discsys` control). | Replaced removed `volume_reapply()` with safe handoff path. |

## User input and rapid plug/unplug

- **User input during a ramp**: `volume_set()` / `volume_step()` / `volume_on_headset()` call `volume_ramp_cancel()` first, immediately apply the user's requested level, persist it to the active output's slot, and emit the pending output toast if the ramp hadn't shown it yet.
- **Fast repeated plug/unplug**: every transition calls `volume_route_begin()` (cancels prior timer, mutes immediately, sets `ready = false`) and coalesces via `output_update()`'s single `run_src` idle callback, ending in the final hardware state.
- **Sleep-fade race during rapid switches**: `volume_route_begin()` does **not** overwrite `sleep_ceiling` with `0`, so two rapid switches during a fade cannot permanently crush the fade ceiling to `0`.

## Interaction with v1.1 sleep fade (`wihlarkop/v11-opensky`, commit `bb905bb`)

I inspected the actual v1.1 implementation in `src/discui/sleep_fade.c`, `src/discui/sleep_fade.h`, and `src/discui/sysc.c` on branch `wihlarkop/v11-opensky` (`bb905bb`):

### What v1.1 does today

- Runs a 1 s `lv_timer` (`theme_tick()` → `sleep_fade_run()`) inside `discui` during the last `SLEEP_FADE_SECS` (`20 s`) of the sleep timer.
- Calls `sysc_send("vol %d", target_vol)` to lower volume step-by-step and persists `sleep.restore_vol` in UI state.
- On `SLEEP_FADE_RESTORE_VOL`, `SLEEP_FADE_PRE_POWEROFF`, `!shutdown`, timer cancel, or reconnect recovery (`sleep_left == 0` with saved `sleep.restore_vol`), calls `sysc_send("vol %d", restore_vol)`.
- On `!vol`, calls `sleep_fade_on_external_vol(&sleep_fade, app.sys.volume, !strcmp(v, "headset") || !strcmp(v, "phone"))`, which aborts the fade whenever `pct != st->last_sent_vol`.
- On output change (`out != st->last_out`), clears `st->active = false; st->orig_vol = -1;` without restoring or capping.

### Conflicts when merged naively

1. `sysc_send("vol %d", target_vol)` hits `volume_set()`, which **persists** the faded level into `state` (`vol.jack35` / `vol.jack44` / `vol.bt.*` / `vol.usb.*`), overwriting the user's real volume.
2. `discsys` handoff events (`!vol pct=0 src=quiet`, `!vol pct=0 src=handoff`, and ramp steps) do not match `st->last_sent_vol`, so v1.1's `sleep_fade_on_external_vol()` falsely marks the fade `aborted = true` and clears `sleep.restore_vol`.
3. On abort or power-off after an output switch, v1.1's `sysc_send("vol %d", restore_vol)` could restore the **old** output's louder volume onto the **new** output.

### Exact merge rule (v1.1 + v1.7)

`discsys` now exposes `voltemp PCT` / `voltemp off` in `src/discsys/server.c`, backed by `volume_temporary(int pct)` in `src/discsys/volume.c` and `sleep_ceiling` in `src/discsys/volume_handoff.c`:

- **Temporary ceiling only**: `volume_temporary(pct >= 0)` never writes to `state`, saves `sleep_restore` on the first fade step, clamps `sleep_ceiling = MIN(sleep_ceiling, pct, sys.volume)`, and can never raise volume.
- **Output switch during a fade**: `volume_route_finish()` sets `sleep_restore` to the **new** output's safe-capped target (not the old output's level) and caps the ramp target at `volume_fade_limit(target)`, so switching during a fade never jumps up.
- **Cancel / restore**: `volume_temporary(-1)` clears `sleep_ceiling` and ramps back to `unplugged() ? 0 : sleep_restore`.
- **User input during a fade**: `volume_set()` / `volume_on_headset()` call `volume_fade_set(-1)` so user input immediately wins and cancels the ceiling.

When merging `wihlarkop/v11-opensky` into `wihlarkop/v17-volume-handoff`, make these 3 small changes in `src/discui/sysc.c`:

1. In `sleep_fade_run()`:
   - `SLEEP_FADE_SET_VOL`: send `sysc_send("voltemp %d", target_vol);` instead of `sysc_send("vol %d", target_vol);`.
   - `SLEEP_FADE_RESTORE_VOL` and `SLEEP_FADE_PRE_POWEROFF`: send `sysc_send("voltemp off");` instead of `sysc_send("vol %d", target_vol);`.
2. In `update_sleep_left()`, `!shutdown`, and reconnect recovery:
   - Replace `sysc_send("vol %d", restore_vol)` / `sysc_send("vol %d", saved)` with `sysc_send("voltemp off")`.
   - (Longer-term follow-up: stop persisting `sleep.restore_vol` in `discui` state once `discsys` owns the fade state.)
3. In the `!vol` handler:
   - Ignore `src=quiet`, `src=handoff`, and `src=temporary` before calling `sleep_fade_on_external_vol()`.

## Known limits and pending test updates

- **Not verified in this coding-only pass**: no build, compiler check, `scripts/host-outputtest`, `scripts/host-test`, Docker UI harness, or real-device listening test was run.
- **Existing pytest expectations affected by `audio.safe_volume=1` (default `30`)**:
  - `test/test_sys.py::test_volume_restored_after_restart`: sets `vol 37` and asserts `37` immediately after restarting `discsys`. With safe volume on (default max `30`), reconnect will ramp to `30` (480 ms). Update the test to disable `audio.safe_volume` or wait for the ramp and assert `30`.
  - `test/test_sys.py::test_spdif_has_its_own_volume`: sets DAC `vol 45` then toggles S/PDIF on and off and expects `45` immediately. With safe volume on, returning to analog DAC ramps to `30`. Update the test accordingly.
- **BT absolute volume D-Bus step 1**: when `av.verified` is true and ramping up from `0`, `volume_apply_level()` calls `set_mpd(100)` before `abs_send(to_avrcp(pct))`. Because `abs_enter()` verified the headset at `0`, step 1 starts quiet and subsequent steps ramp over AVRCP; true synchronous pre-confirmation of each AVRCP step is deferred (would add significant latency per step on slow Bluetooth links).
- **Hardware transients**: physical TRS/TRRRS plug insertion pops, analog CS43131 ramp behavior, and S/PDIF coax switching are outside `discsys` and must be verified on real hardware.

## Pending verification commands

Run these on a Linux host / Docker environment before merging:

1. `scripts/host-build all`
2. `scripts/host-test unit`
3. `scripts/host-outputtest` (now logs the full `!vol`/`!toast`/`!jack` handoff sequence trace)
4. `scripts/host-test ui -- test_sys.py test_sorane_faults.py`

## Safe real-device owner checklist

**Start with headphones OFF your ears and low volume set.**

1. Update and boot the device with no headphones plugged in. Confirm `discfw state` shows `vol=0` and Settings → Audio shows **Safe volume on connect: On**, **Max volume on connect: 30 %**.
2. Start playing a gentle track, plug in **3.5 mm** headphones (off ears). Confirm volume ramps up gently over ~0.5 s to ≤ 30 % and a toast shows `3.5 mm · XX% · EQ ...`.
3. Set 3.5 mm volume to `25 %`, then plug in **4.4 mm** headphones (unplug 3.5 mm first, headphones off ears). Confirm volume starts from `vol.jack44` (default `10 %` on first use), ramps smoothly, and toast shows `4.4 mm · 10% · EQ ...`.
4. Unplug the active jack. Confirm audio mutes immediately and playback pauses (when `audio.pause_jack_out=1`). Re-plug the same jack and confirm it ramps up cleanly rather than staying at `0` or popping.
5. Set volume to `45 %` on 3.5 mm, unplug and re-plug. Confirm safe volume caps it back to `30 %` on connect.
6. With playback active, connect a Bluetooth headset (off ears). Confirm internal DAC powers down, BT ramps up safely to ≤ `30 %`, and toast shows headset name, volume, and EQ. Adjust volume mid-ramp and confirm your button press wins immediately.
7. Disconnect Bluetooth (with `audio.pause_bt_loss=1` and then `0`). Confirm DAC never bursts loud before muting/pausing or ramping.
8. If using a USB DAC, attach and detach while playing (headphones off ears). Confirm HW/SW volume caps at `30 %`, detach falls back cleanly without getting stuck paused/muted on a failed `usbvol` call.
9. Toggle `audio.spdif` on/off (with analog headphones unplugged first per `docs/USAGE.md`). Confirm S/PDIF stays at `100 %` bit-perfect and returning to analog DAC ramps safely capped at `30 %`.
