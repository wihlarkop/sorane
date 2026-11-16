# Sorane framebuffer and evdev source adapter

**Issue:** S3-DEV-01 #30. This is an isolated, original Linux source adapter. `platform.h` exposes the explicit `sorane_device_platform_open/pump/close` lifecycle on Linux. UI keyboard grouping now discovers an LVGL keypad generically; the SDL host creates its keypad in `host_sdl.c`, while the device adapter creates a separate evdev keypad. Host navigation behavior and `main.c` remain unchanged. CMake compiles the modules as an unlinked native-Linux object target and runs the portable parser fixture on Windows and Linux. Cross builds exclude the native object check, and no target ABI is claimed; target configuration remains gated on S3-TGT-01 evidence.

## Boundaries and observed status

- No firmware, device node, framebuffer, or input stream was opened while preparing this source. Synthetic records exercise only the pure parser and coordinate helpers.
- The upstream reports of a 360×360 32-bit XRGB panel, 180° orientation, `/dev/fb0`, a `cst816t` type-B input node, and separate physical keys are **unverified reports**, not runtime facts for this adapter.
- No fixed event-node path, axis range, or physical key mapping is assumed. Callers must explicitly provide the framebuffer path, required touch-node path, optional separate key-node path (`NULL` disables hardware keys), calibrated axis min/max, and Linux key-code to LVGL key mapping. Paths are copied into fixed 256-byte buffers. The adapter does not call `EVIOC*`, probe directories, grab an input node, or inject events.
- Display open accepts only a 360×360, 32-bit fbdev mode with XRGB-compatible RGB bitfields, sufficient line stride, and enough virtual/mapped memory. Unsupported modes fail closed. It does not set mode, pan, change power state, or issue sleep/wake ioctls.
- Touch and key endpoints have independent nonblocking descriptors, fixed pending buffers, parsers, state, error codes, and reconnect attempts. A read/open error releases that endpoint and does not stop pumping the other; a later pump retries the failed path. The required touch path can also remain disconnected while the optional key endpoint continues working. Input parsing uses MT type-B slot 0, commits touch state at `SYN_REPORT`, scales configured raw axis ranges to 0–359, and handles `SYN_DROPPED` by releasing that stream. New or released tracking IDs clear their coordinate-valid flags, so a new contact cannot reuse the previous contact's coordinates. Extra slots are bounded and ignored for pointer reporting. Key codes are mapped only from the caller-supplied table (maximum 16 entries); repeat is treated as pressed.
- The framebuffer draw buffer is 360×20×4 = 28,800 bytes. The framebuffer mapping is exactly `smem_len` from the kernel and cannot be budgeted without the target runtime. Each enabled input stream reads at most 16 native `input_event` records per pump. Device memory/resource measurements: **NOT RUN**.
- Power/sleep, wake keys, backlight, and hardware-specific button semantics remain **UNSUPPORTED** pending verified DISC documentation and authorized runtime evidence.
- No GPL-3.0-or-later diskOS code/assets were copied or adapted. This implementation is written independently against Linux fbdev/evdev interfaces and the repository's pinned LVGL API.

## API and lifecycle

Callers zero-initialize `sorane_device_platform_t`, initialize LVGL with a tick source, and provide `sorane_device_platform_config_t` with explicit framebuffer and touch paths, an optional key path, axis calibration, key map, and orientation. A missing/failed endpoint does not make another endpoint fail; the input pump retries disconnected configured paths independently. `sorane_device_platform_open` owns the adapter state; `sorane_device_platform_pump` reads at most one bounded event batch from each endpoint and runs one LVGL timer iteration. The caller paces the loop. Close through `sorane_device_platform_close` before `lv_deinit`; close is safe after failed or successful open. No adapter changes the existing host SDL platform.

The reported panel orientation suggests `rotate_180=true`, but this is not verified. The same transform is applied to display flush pixels and pointer coordinates so they stay aligned. Set false if an authorized device observation establishes native orientation.

## Evidence

- Synthetic parser fixture covers MT slot 0, frame commit, scale endpoints/midpoint, 180° point transform, invalid coordinates/slot, configured key down/repeat/up, dropped-event release, coordinate reset between contacts, and independent touch/key parser state across disconnect releases.
- The portable parser fixture is included in host CMake/CTest on Windows and Linux. The Linux host workflow also compiles the fbdev/evdev/device-platform sources as an unlinked object target. These checks use the native host ABI and synthetic records only; they do not open device nodes or establish the MIPS target ABI.
- Fixture does not open Linux device nodes or test actual fbdev ioctls, `mmap`, native `input_event` ABI, display output, touch calibration, power behavior, or hardware keys.
- Target compiler, ABI, object, and ELF checks: **NOT RUN / BLOCKED** pending verified S3-TGT-01 #29 outputs. No target acceptance is claimed.
- Host native project build/smoke and owner visual/device acceptance are tracked separately from the portable parser fixture.
