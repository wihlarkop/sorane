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

See the first host-preview Draft PR for runnable code. **No flashing or device writes belong in a host preview.**
