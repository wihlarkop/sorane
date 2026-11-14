# Sorane

Sorane is an independent, round-screen music-player UI project for the FiiO / SNOWSKY DISC.

**Current state: early development, host preview only.** Sorane does not yet boot on DISC hardware, talk to the stock `mq_player`, produce a reviewed MIPS `mq_ui` binary, install or update a device. No firmware or physical-device compatibility is claimed.

## Fast path

Sorane's **UI development can start before the full SNOWSKY DISC Lab QEMU stock acceptance is complete**. Build a native LVGL preview with mock tracks, gestures/buttons and clear host/device backend boundaries. Add stock-player IPC, reviewed MIPS toolchain, hardware support and installation in independently verified stages.

The SNOWSKY DISC Lab remains the optional deep firmware-backed integration/compatibility platform; it must not block source-only mock UI development.

## Foundation

- Original Sorane screens, navigation and visual identity: **new code, not a wholesale diskOS fork**.
- UI framework: LVGL 9.2.x, subject to source/dependency pinning.
- Target hardware: 360×360 circular display, Ingenic X2000/MIPS32.
- Initial backend: deterministic synthetic/mock player state, no audio output.
- Later backend: separately reviewed POSIX message-queue integration with the stock `mq_player`; no unreviewed direct NAND/driver changes.
- Dependencies, licenses, upstream acknowledgments and shipping scope must be documented before a binary is distributed.

## Run the first native UI preview (no firmware needed)

This experimental preview is built with C + [LVGL 9.2.2](https://github.com/lvgl/lvgl/tree/7f07a129e8d77f4984fff8e623fd5be18ff42e74) + SDL2, using mock music metadata and controls. It does **not** decode/play audio, connect to `mq_player`, or access the DISC.

In Ubuntu/WSL2 with a graphical desktop/WSLg:

```sh
sudo apt-get update
sudo apt-get install -y build-essential cmake git pkg-config libsdl2-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
./build/sorane-preview
```

On a headless Linux machine, verify startup without a display (not a visual acceptance):

```sh
SDL_VIDEODRIVER=dummy ./build/sorane-preview --smoke
```

The first source-backed LVGL screen includes a circular Now Playing mock, transport controls, a sample library and demo volume. Clicks update synthetic state only. It intentionally uses **no** stock firmware, runtime VM, proprietary assets, SSH, USB passthrough or external UI binary.

## Next implementation slices

1. Make the original Sorane navigation and visual language compelling (interactive host UI), adding generated mock artwork and touch/gesture behavior.
2. Extract a versioned player-backend interface; keep host mock separate from future POSIX-mqueue `mq_player` adapter.
3. Independently review/pin MIPS32r2 FP64/NaN2008 toolchain and select a production UI build without conflating a host preview with a device build.
4. Validate a stock player integration in a trusted controlled runtime/hardware path, then research first-install/update compatibility and signing only with explicit owner approval.
5. Register accepted Sorane combinations with SNOWSKY DISC Lab once that platform's corresponding firmware/adapter gates pass.

**No flashing or device writes belong in a host preview.**
