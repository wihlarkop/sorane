# Sorane Next contributor instructions (`next` branch)

This file applies to the `next` branch (Sorane Next). For the legacy diskOS-based Sorane codebase, see branch `legacy/diskos` and tag `legacy-v0-opensky` (`fcd7bca`).

## Goal

Sorane Next builds an open-source firmware and UI for the FiiO SNOWSKY DISC on top of [discfw](https://github.com/olegantonyan/discfw), pinned at commit `ce6f6584ee057e477ce34f4bbea04bea9a279827` (post-1.0.2, includes DAC filter register fix `1efa0e9`).

- **Kernel & platform:** FiiO stock Linux 4.4.94 kernel, `MAINLINE=0` (Linux 7.4 mainline is watched only, not adopted yet because OTA and trial boot do not work there).
- **Architecture:** C codebase with `libsorane` (in-process application core, no `lvgl.h`), `soranectl` CLI, and the LVGL 9.6 `discui` base. MPD, `discd`, and `discsys` remain the backend services.
- **Scope for first build:** **English first** (i18n plumbing later for the 10+ non-English languages). DSD playback and Beam (Cast/AirPlay sender) are deferred until after the core and baseline pass.
- **Dual boot:** Not required. Return to stock firmware uses `discfw-flasher restore-stock --zip ...`.
- **Owner device baseline:** Stock **V2.73** (latest) currently running latest diskOS (`1.3.0` baseline).

## Legacy references

- Branch `legacy/diskos` and tag `legacy-v0-opensky` (`fcd7bca`) freeze the diskOS-based Sorane (Open Sky).
- `main` remains on the legacy codebase until the Sorane Next baseline passes on the owner's Disc.
- Archive tags: `archive/pr74-eq` (`286a9f1`, draft PR #74 frozen without merge) and `archive/i65-sunrise` (`9390ab7`, #65 storyboard design).
- See [sorane/docs/LEGACY-ARCHIVE.md](sorane/docs/LEGACY-ARCHIVE.md) for the full archive and issue reclassification table.
- Do **not** carry over compiled binaries from the legacy checkout (e.g., `ui/mq_ui`, which uses MIPS32r2 + stock V2.57 sysroot and is incompatible with `discfw`'s MIPS32r5 + FP64 + NaN2008 + uClibc-ng ABI).

## Safety and licensing rules

1. **No unapproved device writes.** Never flash, update, or write to a Disc without separate explicit owner approval after all gates in [sorane/docs/MIGRATION-AND-RESTORE.md](sorane/docs/MIGRATION-AND-RESTORE.md) pass.
2. **Keep OTA disabled.** `BR2_PACKAGE_DISCFW_OTA` must remain disabled until detached signature verification (#75) and a Sorane-owned release channel exist. Never leave `BR2_DISCFW_REPO` or fallback URLs pointing at `olegantonyan/discfw`.
3. **Never touch `mtd6`.** Only `mtd2` (root filesystem) and `/usr/data/discfw` (on `mtd7`) are written. `mtd0` (bootloader), `mtd1` (kernel), `mtd3`/`mtd4` (recovery), `mtd5` (OTA flag), and especially `mtd6` (per-unit MAC/data) are never written or erased.
4. **Respect DAC sequencing.** Never open, kill, or replace `/dev/cs43131`, `/dev/cs43131c`, or the DAC PCM sequence outside `MPD + libdisc_hook.so + discd`.
5. **Do not re-add deep screen power-off.** Upstream reverted it after shutdowns and Bluetooth distortion on V2.73 (`docs/DEEP_SCREEN_SLEEP.md`).
6. **Memory safety (117.5 MiB usable RAM, no swap).** Never invoke MPD's `sort` command in `libsorane` (known OOM killer trigger on ~54k-track libraries). Keep worker-thread cover/list memory bounded and respect `/usr/data` (83 MiB UBIFS) headroom.
7. **Explicit command outcomes.** Core operations in `libsorane` must return explicit statuses (`DONE`, `PARTIAL`, `REJECTED`, `FAILED`, `UNAVAILABLE`, `UNKNOWN`, `CANCELLED`, `SUPERSEDED`). Timeouts are `UNKNOWN`, never silently `FAILED` or swallowed.
8. **Preserve GPL-3.0-or-later and attribution.** Keep `LICENSE`, upstream `discfw` notices, and corresponding source. Credit `diskOS` for ported code/design. Note the open codec license issue (`libopenaptx` GPL-3 + `fdk-aac`) must be resolved (e.g., evaluate `libfreeaptx` LGPL-2.1 or disable one) before any public binary distribution.
9. **No proprietary blobs in git or images.** FiiO kernel modules and Broadcom radio firmware are loaded at boot from `mtd4` and verified by SHA-256 (`board/disc/rootfs-overlay/etc/fiio/sha256`). Keep `board/disc/post-build.sh` blob checks and `check-abi.sh` intact.
10. **Keep upstream merges easy.** Put Sorane-only docs, specs, and design assets under `sorane/`. Keep changes to upstream files (`src/`, `package/`, `configs/`, `board/`, `flasher-app/`) small and cohesive. Never force-push or delete legacy tags/branches.

## Build and test rules

- **Full Buildroot firmware builds run in GitHub Actions** (private repo `wihlarkop/sorane`), triggered via manual `workflow_dispatch` on `.github/workflows/build.yml` to conserve private Actions minutes. Local Windows disk space is tight (~17 GB free vs ~11 GB Buildroot output) and the WSL `Ubuntu-26.04` disk is missing.
- **Keep `build.yml` lean.** Do not enable `build_mainline` (`MAINLINE=0`), macOS (`10x` minutes), or Windows (`2x` minutes) flasher builds unless explicitly needed. Never auto-publish or delete/recreate a `nightly` release on push.
- **Host tests** (`scripts/host-test --container`, `cargo test -p discfw-flasher-core`, `make -C writer test`) run in Linux/Docker or via `.github/workflows/test.yml` (push/PR on `next`, path-filtered; daily cron disabled to save minutes).
- **Truthful verification.** Clearly distinguish static source checks, host/CI test results, built target artifacts (with SHA-256), and real-device runtime measurements. Never claim unperformed tests passed.

## Owner gates

Full checklists live in [sorane/docs/MIGRATION-AND-RESTORE.md](sorane/docs/MIGRATION-AND-RESTORE.md):

- **Before first device install:** OTA disabled & repo repointed; CI build + host tests passed with recorded image SHA-256; stock V2.73 ZIP verified and stored offline (plus V2.57 fallback); restore-to-stock procedure reviewed by owner; playlists & favorites exported; explicit owner authorization.
- **Before public release:** Detached firmware signing (#75); mid-write power-cut behavior tested or mitigated; hardened defaults (MPD bind/password, SD `SSH/*` auto-import, non-zero `battery.temp_max`); codec license conflict resolved; `spl.bin` DDR block licensing reviewed; explicit owner release approval.
