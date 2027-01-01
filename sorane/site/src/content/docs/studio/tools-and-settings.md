---
title: Studio Tools & Settings
description: Guides for Theme Studio, GIF Asset Studio, Library Doctor, Tag & Cover Fixer, Preset Packs, Sync, Backup/Restore, Hot-Reload, and Settings.
---

Beyond flashing and updates, **Sorane Studio** (`1.2.0`) includes a full suite of creative, library, and developer tools plus clean desktop preferences.

## Creative & Customization Tools

### Theme Studio
Customize Sorane's look and feel directly from your desktop:
- Preview colors, accents, and layout tokens before pushing changes to your Snowsky Disc.
- Package and reuse visual configurations across profiles.

### GIF Asset Studio
Prepare animated GIFs for Sorane's **GIF idle screensaver** (`CustomCover` on microSD):
- Resize, crop, and optimize GIF animations for the `360x360` round display.
- Keep file sizes and frame budgets friendly to the Disc's `117.5 MiB` RAM envelope.

### Preset Packs
Import, export, and apply curated bundles of EQ curves and visual presets so you can share setups or switch between headphone profiles quickly.

## Library & Player Maintenance

### Library Doctor
Scan your music library for common issues before syncing to microSD:
- Detect broken or mismatched playlists, problematic filenames, and inconsistent directory layouts.
- Catch library anomalies early to keep MPD indexing fast and reliable.

### Tag & Cover Fixer
Clean up metadata and artwork across albums:
- Repair missing or inconsistent ID3/FLAC tags.
- Resize or embed album cover art cleanly so covers display sharply on the `360x360` screen without bloating memory usage.

### Music / Lyrics Sync
Sync audio tracks and matching `.lrc` synced lyric files to your Snowsky Disc's microSD card cleanly over your connected workflow without manually hunting down changed folders.

### Settings Backup / Restore
Back up and restore your Sorane player configuration (secrets excluded) so switching images or recovering from a reset takes seconds.

## Developer Tools

### Hot-Reload (`discui`)
Push rebuilt `discui` binaries over SSH directly to a running Disc to preview UI changes rapidly during theme or firmware development without performing a full firmware flash.

## Studio Settings

Sorane Studio (`1.2.0`) includes thoughtful desktop defaults inside **Settings**:

- **Dark / Light theme** — Switch Studio's interface between Dark and Light modes.
- **Auto-check update toast** — Automatically checks for newer Sorane Studio releases and shows a non-intrusive toast notification when an update is available.
- **Centered window** — Launches cleanly centered on your primary display for comfortable navigation across all tools.
