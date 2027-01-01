# Sorane contributor instructions

This file applies to `main`, which holds the discfw-based Sorane (formerly "Sorane Next"). The public repo is `wihlarkop/sorane`.

## Goal

Sorane Next builds an open-source firmware and UI for the FiiO SNOWSKY DISC on top of [discfw](https://github.com/olegantonyan/discfw), pinned at commit `ce6f6584ee057e477ce34f4bbea04bea9a279827` (post-1.0.2, includes DAC filter register fix `1efa0e9`).

- **Kernel & platform:** FiiO stock Linux 4.4.94 kernel, `MAINLINE=0` (Linux 7.4 mainline is watched only, not adopted yet because OTA and trial boot do not work there).
- **Architecture:** C codebase with `libsorane` (in-process application core, no `lvgl.h`), `soranectl` CLI, and the LVGL 9.6 `discui` base. MPD, `discd`, and `discsys` remain the backend services.
- **Language:** English first. DSD playback and Beam (Cast/AirPlay sender) are still deferred.
- **Dual boot:** Not required. Return to stock firmware uses `sorane-studio restore-stock --zip ...`.
- **Releases:** firmware `vX.Y.Z`, Sorane Studio `studio-vX.Y.Z`, website `site-vX.Y.Z` (tag only, no GitHub release).

## Legacy

The diskOS-based Sorane (Open Sky) predates this codebase. Its branches and tags are not in this repo; see [sorane/docs/LEGACY-ARCHIVE.md](sorane/docs/LEGACY-ARCHIVE.md) for the record. Do **not** carry over binaries built from it (e.g. `ui/mq_ui`): the ABI is incompatible with discfw's MIPS32r5 + FP64 + NaN2008 + uClibc-ng.

## Safety and licensing rules

1. **No unapproved device writes.** Never flash, update, or write to a Disc without separate explicit owner approval after all gates in [sorane/docs/MIGRATION-AND-RESTORE.md](sorane/docs/MIGRATION-AND-RESTORE.md) pass.
2. **OTA stays signed.** On-device OTA is enabled since 1.3.0. Every image must be verified with Ed25519 (`sorane-verify`, keys in `board/disc/ota-keys/`) before it is written. Never commit a private key, never ship a build with `SOR_VERIFY_DEV`, and keep `BR2_DISCFW_REPO="wihlarkop/sorane"`.
3. **Never touch `mtd6`.** Only `mtd2` (root filesystem) and `/usr/data/discfw` (on `mtd7`) are written. `mtd0` (bootloader), `mtd1` (kernel), `mtd3`/`mtd4` (recovery), `mtd5` (OTA flag), and especially `mtd6` (per-unit MAC/data) are never written or erased.
4. **Respect DAC sequencing.** Never open, kill, or replace `/dev/cs43131`, `/dev/cs43131c`, or the DAC PCM sequence outside `MPD + libdisc_hook.so + discd`.
5. **Do not re-add deep screen power-off.** Upstream reverted it after shutdowns and Bluetooth distortion on V2.73 (`docs/DEEP_SCREEN_SLEEP.md`).
6. **Memory safety (117.5 MiB usable RAM, no swap).** Never invoke MPD's `sort` command in `libsorane` (known OOM killer trigger on ~54k-track libraries). Keep worker-thread cover/list memory bounded and respect `/usr/data` (83 MiB UBIFS) headroom.
7. **Explicit command outcomes.** Core operations in `libsorane` must return explicit statuses (`DONE`, `PARTIAL`, `REJECTED`, `FAILED`, `UNAVAILABLE`, `UNKNOWN`, `CANCELLED`, `SUPERSEDED`). Timeouts are `UNKNOWN`, never silently `FAILED` or swallowed.
8. **Preserve GPL-3.0-or-later and attribution.** Keep `LICENSE`, upstream `discfw` notices, and corresponding source. Credit `diskOS` for ported code/design. Keep the codec set GPL-compatible: `libfreeaptx` on, `libopenaptx` and `fdk-aac` off.
9. **No proprietary blobs in git or images.** FiiO kernel modules and Broadcom radio firmware are loaded at boot from `mtd4` and verified by SHA-256 (`board/disc/rootfs-overlay/etc/fiio/sha256`). Keep `board/disc/post-build.sh` blob checks and `check-abi.sh` intact.
10. **Keep upstream merges easy.** Put Sorane-only docs, specs, and design assets under `sorane/`. Keep changes to upstream files (`src/`, `package/`, `configs/`, `board/`, `flasher-app/`) small and cohesive. Never force-push or delete legacy tags/branches.

## Build and test rules

- **Full Buildroot firmware builds run in GitHub Actions** (repo `wihlarkop/sorane`), triggered via manual `workflow_dispatch` on `.github/workflows/build.yml`. Local Windows disk space is tight (~17 GB free vs ~11 GB Buildroot output) and the WSL `Ubuntu-26.04` disk is missing.
- **Keep `build.yml` lean.** Do not enable `build_mainline` (`MAINLINE=0`), macOS (`10x` minutes), or Windows (`2x` minutes) flasher builds unless explicitly needed. Never auto-publish or delete/recreate a `nightly` release on push.
- **Host tests** (`scripts/host-test --container`, `cargo test -p discfw-flasher-core`, `make -C writer test`) run in Linux/Docker or via `.github/workflows/test.yml` (push/PR on `main`, path-filtered; daily cron disabled to save minutes).
- **Truthful verification.** Clearly distinguish static source checks, host/CI test results, built target artifacts (with SHA-256), and real-device runtime measurements. Never claim unperformed tests passed.

## Owner gates

Full checklists live in [sorane/docs/MIGRATION-AND-RESTORE.md](sorane/docs/MIGRATION-AND-RESTORE.md).

- **Before any device write:** explicit owner authorization, a stock firmware ZIP stored offline, and a reviewed restore-to-stock procedure.
- **Before each release:** CI build and host tests passed, image SHA-256 recorded, OTA manifest signed, explicit owner approval.
- **Still open from the public-release checklist** (not verified as done): mid-write power-cut test; `spl.bin` DDR block licensing review; review of hardened defaults (MPD bind/password, SD `SSH/*` auto-import, non-zero `battery.temp_max`).
- **Status:** releases up to 1.3.0 are public. The owner reports on-device testing done; power loss during flashing is untested.
