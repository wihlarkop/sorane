---
title: Overview & Highlights
description: What Sorane firmware is, its architecture, and key highlights for the FiiO Snowsky Disc.
---

**Sorane** is an open-source firmware and user interface for the **FiiO Snowsky Disc**, built on top of [discfw](https://github.com/olegantonyan/discfw) `1.0.2+` (commit `ce6f658`, including the CS43131 DAC filter register fix `1efa0e9`).

## Key highlights

- **Kernel & platform:** Runs on the FiiO stock Linux `4.4.94` kernel (`MAINLINE=0`). FiiO kernel modules and Broadcom radio firmware are loaded at boot from `mtd4` and verified by SHA-256 — no proprietary blobs are stored in git or firmware images.
- **Audio & services:** MPD handles gapless music playback and library indexing alongside `discd` and `discsys`.
- **Open Sky UI:** LVGL 9.6 `discui` built for the `360x360` round display, defaulting to the **Open Sky** theme with custom themes and classic **discFW** themes selectable.
- **Safe upgrades & recovery:** All installs go through **[Sorane Studio](/studio/overview/)**, writing only `mtd2` (rootfs). Bootloaders, kernel, Recovery 18, and per-unit `mtd6` data are never touched.
- **Verified OTA updates:** On-device **Check for updates** (`Settings -> About -> Version`) verifies firmware images over Wi-Fi using fail-closed Ed25519 signature checks via `sorane-verify`.
- **Open source & attribution:** Licensed under **GNU GPL-3.0-or-later**. Built on [discfw](https://github.com/olegantonyan/discfw) and inspired by [diskOS](https://github.com/b0hemia/diskOS).

## Where to go next

- **[Features](/features/)** — Explore every theme, DSP mode, utility, and Wi-Fi tool included in Sorane.
- **[Install & Migrate](/install-and-restore/)** — Step-by-step migration from StockOS (V2.57 / V2.73), `diskOS` / `disco!`, or `discfw`.
- **[Updates & Recovery](/updates-and-recovery/)** — On-device Ed25519 OTA, online updates via Sorane Studio, and restoring stock firmware.
- **[Changelog / Release Notes](/release-notes/)** — Full release history for `1.3.1`, `1.3.0`, `1.2.0`, `1.1.0`, and `1.0.0`.
- **[Sorane Studio (Desktop App)](/studio/overview/)** — Flash, update, back up, customize themes/GIFs, and manage your library.

## Scope notes

- **Language:** English-first. Additional languages are planned after the core baseline.
- **Deferred items:** DSD playback and Beam (Cast/AirPlay sender) are deferred past the current baseline.
- **No dual boot needed:** Returning to official stock firmware uses **Restore Stock** in Sorane Studio with a verified V2.57 or V2.73 ZIP.
