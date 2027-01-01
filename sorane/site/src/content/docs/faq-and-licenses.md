---
title: FAQ & Licenses
description: Frequently asked questions, safety boundaries, and open-source licensing.
---

## Frequently Asked Questions

### Is dual boot required?
No. Sorane replaces `mtd2` (rootfs) only. Returning to official stock firmware or a previous `mtd2` backup uses **Restore Stock** or **Restore from backup** in **[Sorane Studio](/studio/flash-and-backup/)**.

### Can flashing brick my Snowsky Disc?
Sorane never touches `mtd0` (bootloader), `mtd1` (kernel), `mtd3`/`mtd4` (recovery), `mtd5` (OTA flag), or `mtd6` (per-unit MAC/data). Even if power is lost mid-write on `mtd2`, the SoC Mask-ROM mode remains intact so you can recover via Sorane Studio over USB.

### Can I migrate from `diskOS` / `disco!` or `discfw`?
Yes, as long as your player has a **V2.57** or **V2.73** kernel and unmodified **Recovery 18** (`mtd3`/`mtd4`). Export your playlists first when migrating from `diskOS` / `disco!`, because the database and data format differ. See **[Install & Migrate](/install-and-restore/)**.

### How do updates work?
You can update directly on the Disc via **Settings -> About -> Version -> Check for updates** (fail-closed **Ed25519** OTA verified by `sorane-verify`), or through **Sorane Studio** via Online Ed25519, Wi-Fi SSH, or USB.

### What languages are supported?
Sorane is currently **English-first**. Additional languages are planned after the core baseline.

---

## Licensing & Attribution

Sorane is free software licensed under **GNU GPL-3.0-or-later** (`LICENSE`).

- **Upstream firmware:** Built on **[discfw](https://github.com/olegantonyan/discfw)** (`1.0.2+`, commit `ce6f658`) by Oleg Antonyan (GPL-3.0-or-later).
- **Hardware & early research:** Credits **[diskOS](https://github.com/b0hemia/diskOS)** for early Snowsky Disc hardware research, SPL, and mask-ROM documentation.
- **Web Demo components:**
  - LVGL 9.6.0 — **MIT License**
  - IBM Plex Sans (`IBMPlexSans-Regular.ttf`) — **SIL Open Font License 1.1**
  - `jsmn` — **MIT License**
  - Emscripten / musl libc / dlmalloc — **MIT / NCSA**
- **Proprietary blobs:** No FiiO kernel modules or Broadcom radio firmware are stored in git or firmware images; they are loaded at boot from `mtd4` and verified by SHA-256.
- **Codec licensing notice:** Resolving the `libopenaptx` (GPL-3) + `fdk-aac` licensing conflict is a tracked gate before any public binary distribution.
