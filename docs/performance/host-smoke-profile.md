# Host smoke profile

This optional utility records bounded launch and exit observations for a locally built `sorane-preview --smoke` process. It runs the SDL host preview with its deterministic mock player. It does not run firmware, identify a DISC device, exercise stock `mq_player` IPC, or measure target performance.

## Run

From the repository root, point the script at the existing host executable:

```powershell
$env:SDL_VIDEODRIVER = "dummy"
py -3 tools/profile/host_smoke_profile.py --executable .\build-win\Release\sorane-preview.exe --samples 3
```

On Linux, use the equivalent local build path:

```sh
SDL_VIDEODRIVER=dummy python3 tools/profile/host_smoke_profile.py --executable ./build/sorane-preview --samples 3
```

The sample count is bounded to 1–5 and each process has a bounded 1–30 second timeout. The default is three sequential launches with a 30 second timeout. `--build-id` may attach a short operator-supplied label; it accepts only letters, digits, `.`, `_`, `+`, and `-`.

The JSON output contains the executable basename, SHA-256 and file size as the local binary identity, host OS/architecture/Python version, each observed exit code and monotonic elapsed time, plus a summary. A failed launch, nonzero exit, or timeout produces `FAIL` and a nonzero utility exit code. Child stdout/stderr and absolute paths are suppressed; only the basename is emitted. The executable must be named `sorane-preview` or `sorane-preview.exe` and be no larger than 256 MiB.

Process resource counters are explicitly `NOT_COLLECTED`; this tool has no platform-specific sampler or third-party dependency. No pass threshold is applied to elapsed time or resource use.

## Recorded host observation

The utility was run on Windows/AMD64 with Python 3.11.9 against an existing S2 Release executable from a CMake tree configured with Visual Studio 17 2022. Its SHA-256 was `1aac94093c0bd17f4a7107ed2864153b85f6b2bdf8d660b3dd146c36d7299e40` (2,477,056 bytes). Three `--smoke` launches returned exit code 0 (**PASS**): 381.983 ms, 74.591 ms, and 78.411 ms. These are launch-to-exit observations on one host; no timing threshold is implied. The configured source worktree was at `26a7389f8a3636dcd14f59b079837d14c4d759f9`; exact binary-to-source build provenance was not independently recorded. Linux measurement: **NOT RUN**. Resource counters: **NOT COLLECTED**.

## Lifecycle evidence and limits

The observations below are source inspection of [the S2 host entry point](../../src/main.c), not runtime proof that every cleanup path succeeds:

| Path | Source behavior | What this tool observes |
| --- | --- | --- |
| Invalid CLI argument | Prints usage and returns 2 before LVGL/SDL initialization. | Not invoked; the profiler only supplies `--smoke`. |
| SDL display creation fails | Returns 1 after `lv_sdl_window_create` returns null. | A nonzero exit if this failure is reproduced by the local host environment; no internal cleanup assertion. |
| Mock player initialization fails | Calls `lv_deinit()` and returns 1. | A nonzero exit if this failure is reproduced; no injected failure or cleanup instrumentation. |
| Successful smoke | Runs five LVGL timer iterations with short SDL delays, calls `lv_deinit()` and player deinit, then returns 0. | Process exit code and elapsed launch-to-exit time. |
| Interactive close | SDL close removes the default display; main exits the loop, conditionally deinitializes LVGL, and deinitializes the player. | Not measured by `--smoke`; the utility does not open or automate the interactive UI. |

The output is host-only operational evidence. It does not establish leak freedom, DISC heap/stack/CPU budgets, frame timing, input latency, battery use, target lifecycle correctness, or stock-player compatibility. Those remain `UNKNOWN` until separately authorized target evidence is available; stock firmware, QEMU and hardware are outside this issue.
