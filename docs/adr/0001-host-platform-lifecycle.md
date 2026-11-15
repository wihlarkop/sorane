# ADR 0001: Host platform lifecycle seam

- **Status:** Accepted for S3-B-001 host-only implementation
- **Date:** 2026-11-16
- **Decision owner:** S3-B parent/integrator
- **Scope:** Refactor the existing Windows/Linux SDL preview lifecycle behind a small C interface. This ADR does not authorize a DISC/MIPS backend, firmware access, stock IPC, QEMU, or device work.

## Context

At base `49f2c751159a303f7ed15ab5ffff3d037c794b42`, `src/main.c` owns LVGL startup, SDL tick setup, the 360×360 LVGL SDL window and mouse registration, `lv_timer_handler()` plus a 10 ms delay, and SDL/LVGL shutdown. This composition is host-specific and makes `main.c` depend directly on SDL.

The pinned LVGL 9.2.2 SDL driver at `7f07a129e8d77f4984fff8e623fd5be18ff42e74` also owns lifecycle pieces: `lv_sdl_window_create()` initializes SDL, installs the SDL tick callback, creates an LVGL event timer, and registers a display deletion callback. On SDL `QUIT`, its event handler quits SDL and calls `lv_deinit()`. Its public `lv_sdl_quit()` function is needed before `lv_deinit()` when the SDL window close event has already deleted the display outside LVGL teardown; in that path the display deletion callback does not itself quit SDL. See the pinned upstream [`lv_sdl_window.c`](https://github.com/lvgl/lvgl/blob/7f07a129e8d77f4984fff8e623fd5be18ff42e74/src/drivers/sdl/lv_sdl_window.c) and [`lv_sdl_window.h`](https://github.com/lvgl/lvgl/blob/7f07a129e8d77f4984fff8e623fd5be18ff42e74/src/drivers/sdl/lv_sdl_window.h).

LVGL's public `lv_is_initialized()` allows the host adapter to recognize that the SDL `QUIT` path already deinitialized LVGL. This check prevents another timer/display call or duplicate teardown after the driver has handled that event.

## Decision

Use `src/platform/platform.h` as the shared, LVGL-backend-neutral host lifecycle contract and `src/platform/host_sdl.c` as its sole current implementation. The API is:

```c
typedef struct {
    bool initialized;
} sorane_platform_t;

bool sorane_platform_init(sorane_platform_t *platform);
bool sorane_platform_pump(sorane_platform_t *platform);
void sorane_platform_deinit(sorane_platform_t *platform);
```

- `init` owns LVGL initialization, the existing SDL window/display and mouse setup, and unwind if setup fails. It returns `false` for an invalid/reused platform object or failed setup and leaves it deinitialized.
- `pump` performs one LVGL timer/event iteration and the existing short host delay. It returns `true` while the display remains active, and `false` for invalid/uninitialized state, a closed display, or a driver-handled SDL `QUIT`.
- `deinit` owns LVGL/SDL teardown, is safe for a zeroed or failed object, and does not deinitialize twice after the driver has already handled `QUIT`. If a close event deleted the display while LVGL is still initialized, it calls the SDL driver's `lv_sdl_quit()` before `lv_deinit()` so the driver timer and SDL subsystem are released.

The composition root keeps ownership of argument parsing, the mock player, `sorane_ui_init()`, smoke iteration count, user-facing setup error, player destruction, and sequencing. It calls platform init before player/UI initialization, pumps five iterations for `--smoke`, otherwise pumps until the platform returns `false`, then deinitializes the platform and player in the existing order.

The platform header exposes no SDL types, SDL functions, player operations, device capabilities, IPC details, MIPS ABI values, or guessed target calls. The 360×360 resolution and current window title remain host adapter details. There is no generic device backend, Linux framebuffer backend, touch-controller support, or target cross-build in this change.

## Lifecycle ownership and failure handling

| Stage | Owner | Required behavior |
|---|---|---|
| LVGL init, tick source, display/window, mouse registration | SDL host adapter | Initialize once; preserve the SDL input path and title/resolution; unwind LVGL and SDL setup on failure. |
| Event and timer iteration, host pacing | SDL host adapter | Preserve `lv_timer_handler()` and the existing 10 ms delay. Stop after window close or driver-handled quit. |
| Platform teardown | SDL host adapter | For normal smoke/shutdown, let `lv_deinit()` delete the live display and its callback release SDL. For window-close, call `lv_sdl_quit()` before `lv_deinit()` because the display is already deleted. For SDL `QUIT`, observe `lv_is_initialized() == false` and skip duplicate teardown. |
| Mock player/UI lifetime and process status | `src/main.c` | Keep deterministic mock behavior and current smoke status. Tear down player once after platform lifecycle ends. |

The S2 player contract in `src/player.h` remains backend-neutral and unchanged. UI/screens, Queue, seek, artwork, and gestures do not depend on the platform API.

## Alternatives considered

1. **Leave SDL setup and loop in `main.c`:** rejected because it preserves the current platform coupling.
2. **Expose SDL handles or SDL lifecycle calls from the common header:** rejected because it makes the seam SDL-specific and leaks backend operations to the composition root.
3. **Add a broad device capability table or pretend target implementation:** rejected because display/input/runtime details remain UNKNOWN in the merged S3 readiness research.
4. **Split input, display, timing and target adapters now:** deferred. S3-B-001 only extracts the existing host lifecycle; target driver architecture depends on verified platform evidence and its own owner-approved scope.

## Consequences

- The native Windows/Linux preview remains the only implemented platform.
- Shared contract, `src/main.c`, and build registration have one parent writer; an isolated worker may implement only `src/platform/host_sdl.c` after this contract is frozen.
- `--smoke`, UI/player initialization order, 360×360 UI behavior, mock controls, navigation, queue and gestures remain covered by the existing host checks.
- MIPS toolchain/ABI, DISC display/input/event loop, stock `mq_player` IPC, resource budgets and device acceptance remain UNKNOWN or BLOCKED as documented in S3-PREP-001. Host success cannot upgrade those statuses.

