# Focus / Study Timer (Pomodoro) — `scr_focus`

> **Status:** Implemented (coding only; host build, UI harness, and real-device verification pending).

## Overview

`src/discui/scr_focus.{h,c}` adds an offline Pomodoro / Focus Timer screen (`scr_focus`, nav name `"focus"`) tailored to the 360×360 circular display, styled for both **Open Sky** (light/dark frosted) and **discFW** (dark) themes.

- **Entry point:** **Settings → Playback → Focus timer** (both themes), with a live status summary subtitle (`25/5`, `24:59 · FOCUS`, `Done`).
- **Presets:** `25/5`, `50/10`, `15/3` (work/break minutes), cycled via the bottom-left pill and persisted in `focus.preset`.
- **Session counter:** Tracks completed focus intervals in memory across screen navigation.
- **Visual alert:** Ring and phase badge transition colors (`accent` for Focus/Ready, `ok` for Break/Done, `warning` for Paused) plus a non-blocking `ui_toast()` notification at phase boundaries.

## State Machine

```text
  [IDLE] --(Play)--> [FOCUS] --(timer=0)--> [BREAK] --(timer=0)--> [DONE]
    ^                   |                      |                      |
    |                (Pause/Resume)         (Pause/Resume)            |
    |<----(Reset)-------+----------------------+-----(Play: next)---->|
```

- **Pause / Resume:** Freezing `FOCUS` or `BREAK` captures remaining milliseconds (`rem_ms`); resuming recomputes `end_ms = mono_ms() + rem_ms`.
- **Reset:** Cancels any active volume fade (restoring original volume), clears `paused_by_focus`, and returns to `IDLE`.
- **Skip:** Advances `FOCUS -> BREAK`, `BREAK -> DONE`, or `DONE -> IDLE` without incrementing the completed session counter.

## Volume Fade / Restore & DAC Safety

- **No DAC hijacking:** Never opens `/dev/cs43131*`, never touches `disc_hook.c` or ALSA directly, and never kills MPD. All playback and volume changes go strictly through `mpdc_toggle()` and `sysc_send("vol %d", ...)`.
- **Opt-in auto-pause (`focus.autopause`, default `0`):**
  1. When `FOCUS` completes and transitions to `BREAK`, if `auto_pause` is enabled and `app.mpd.state == PS_PLAY`, `fade_start()` records `app.sys.volume` (`saved_vol`, `vol_saved = true`).
  2. If `saved_vol > 5`, a 5-step `lv_timer_t` (`150 ms` per step) ramps volume down to `0`, then calls `mpdc_toggle()` to pause MPD (`paused_by_focus = true`), and on the following `150 ms` tick restores `sysc_send("vol %d", saved_vol)` so MPD is already paused before volume returns.
  3. If `saved_vol <= 5`, it pauses MPD directly without ramping.
- **Abort / cancel guarantee:** `fade_abort_restore()` is invoked on Reset, Skip, toggling `auto_pause` off, starting a new Focus interval, or if MPD is manually paused/stopped mid-fade. It deletes `fade_timer` and immediately sends `sysc_send("vol %d", saved_vol)` if `vol_saved` is true.
- **Opt-in auto-resume:** Starting the next `FOCUS` interval from `DONE` resumes MPD via `mpdc_toggle()` only if `auto_pause && paused_by_focus && app.mpd.state == PS_PAUSE`. If the user manually resumes playback during a break (`EV_STATUS` with `PS_PLAY`), `paused_by_focus` is cleared.

## Screen-Off & Battery Safety

- **Monotonic clock:** All countdown deadlines use `mono_ms()` (`CLOCK_MONOTONIC`), so screen-off or background navigation never causes timer drift.
- **Minimal wake work:** A single background listener on `lv_layer_top()` checks `mono_ms() >= end_ms` on `EV_SECOND | EV_SYS`. Widget updates (`ui_sync()`) run only when `app.sys.screen_on && lv_screen_active() == u->scr`.
- **Zero per-frame heap allocations:** `ui_sync()` formats into fixed stack buffers (`tbuf`, `sbuf`, `mbuf`).

## Pending Verification

Run the following in Linux/Docker or CI before merging/flashing:

```sh
# 1. Host build & unit/host tests
./scripts/host-test --container

# 2. UI harness screenshots (verify 360x360 circular layout in Open Sky & discFW themes)
#    Navigate to Settings -> Playback -> Focus timer and capture idle, running, paused, break states.

# 3. Real-device check (after owner gates in sorane/docs/MIGRATION-AND-RESTORE.md)
#    Verify screen-off monotonic accuracy and auto-pause volume fade + restore with MPD playing.
```
