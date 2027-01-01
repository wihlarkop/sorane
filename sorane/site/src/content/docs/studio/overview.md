---
title: Overview & Download
description: Sorane Studio desktop companion app (current version 1.2.0) for flashing, updating, customizing, and managing your FiiO Snowsky Disc.
---

**Sorane Studio** (current version **`1.2.0`**) is the official desktop companion app for the FiiO Snowsky Disc. Built with Rust and Slint (`discfw-flasher`), it brings flashing, verified updates, backups, theme/GIF authoring, and library maintenance into one clean, centered desktop window.

## Download Sorane Studio

Download the latest release for your platform from GitHub Releases:

- **[Download Sorane Studio 1.2.0 on GitHub Releases](https://github.com/wihlarkop/sorane/releases)**

### Platform notes

- **Windows:** Full support for Mask-ROM flashing (automatically prompts to install Microsoft's WinUSB driver with administrator rights), Wi-Fi SSH, and all Studio tools.
- **Linux:** Full support. Run `discfw-flasher udev --install` once for non-root Mask-ROM USB access.
- **macOS:** Supported for companion management, Wi-Fi SSH updates, and Studio tools; prefer Windows or Linux for Mask-ROM flashing.

## What Sorane Studio covers

- **[Flash, Update & Backup](/studio/flash-and-backup/)** — Mask-ROM install, Online Ed25519 / Wi-Fi SSH / USB updates, `mtd2` backups, and **Restore Stock** with official V2.57/V2.73 ZIPs.
- **[Studio Tools & Settings](/studio/tools-and-settings/)** — Theme Studio, GIF Asset Studio, Library Doctor, Tag & Cover Fixer, Preset Packs, Music/Lyrics Sync, Settings Backup/Restore, Hot-Reload (`discui`), and Studio Settings (Dark/Light theme, auto-check update toast, centered window).
