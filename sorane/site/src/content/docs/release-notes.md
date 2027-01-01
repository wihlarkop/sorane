---
title: Changelog / Release Notes
description: Official release history for Sorane firmware (1.3.1, 1.3.0, 1.2.0, 1.1.0, and 1.0.0).
---

:::tip[Standalone Changelog]
For the dedicated release timeline view, see the **[Changelog](/changelog/)** page. This page remains available as the documentation companion and full text reference.
:::

All Sorane releases are built on top of `discfw` `1.0.2+` (commit `ce6f658`, FiiO stock Linux `4.4.94` kernel) and licensed under **GNU GPL-3.0-or-later**. Downloads are published on [GitHub Releases](https://github.com/wihlarkop/sorane/releases).

## [1.3.1] - 2027-01-01

Bug fixes on top of 1.3.0.

### Changed

- Updated user-facing firmware and Studio naming to Sorane.

### Fixed

- Retried missing current-song and thumbnail cover art after an SD card mount or MPD database update completes.
- Reduced the boot wait for an absent SD card while preserving the retry window when its block device is present.
- Suppressed UI toasts while the boot splash is active.
- Moved Open Sky Now Playing A-B and bookmark controls into the side pills.

### Known issue

- A brief garbled frame can appear when the panel first lights up, during the stock boot stage before Sorane starts.

## [1.3.0] - 2027-01-01

### Added

- **On-device Check for Updates (Ed25519 Verified OTA)** — Enabled verified firmware updates over Wi-Fi directly from Settings → About → Version using `sorane-verify` (fail-closed Ed25519 against read-only `/usr/share/discfw/ota-keys/`, plain-HTTP override disabled in release builds).
- **Base Firmware Info in About** — Displays `Base firmware: discfw 1.0.2+ (ce6f658)` under the Sorane section.
- **Scrobbler** — Offline listening log and scrobble export.
- **Pocket Radio** — Internet radio player over Wi-Fi with favorites.
- **Golden Ears** — Built-in ear-training EQ quiz.
- **Web Remote, Lyric Studio & DiscWeb Drop** — Local Wi-Fi browser remote, lyrics editor, and wireless file drop uploader.

## [1.2.0] - 2027-01-01

### Added

- Crossfeed and Night Mode DSP options in Audio settings
- Focus / Study Timer with Keep/Auto screen modes
- On-device backup and `.m3u8` playlist export to SD card (up to 10 backups)
- Sorane Wrapped listening summary
- Smart Playlists generator
- System Diagnostics screen
- Sleep Sanctuary ambient sleep tools
- Desk Clock view
- Album Roulette dial for discovering albums
- Album Booklet reader from the Now Playing menu

### Fixed

- Guarded `lv_image_cache_drop` calls for Buildroot LVGL configs with `LV_CACHE_DEF_SIZE == 0`
- Fixed Focus Timer routing inside Settings
- Updated About screen header, embedded version label, and Changelog to Sorane

## [1.1.0] - 2027-01-01

### Added

- Living Open Sky adaptive sky gradients, personal accents, and A-B / Mark loop controls
- Vinyl Deck, Chrono Minimal, and Retro Cassette Deck themes
- Upgraded USB DAC audiophile view (auto-detects 3.5 mm and 4.4 mm balanced outputs)
- GIF idle screensaver (reads GIFs from `CustomCover` on SD card)
- Safe Volume Handoff when switching outputs and Bluetooth devices
- Audio Ring and Stereo VU visualizers

### Fixed

- Hardened defaults with OTA disabled until detached firmware signing is ready
- Pure LVGL heart icons and clean focus rings across custom themes
- Adjusted A-B and Mark pill placement to avoid overlapping the status clock

## [1.0.0] - 2026-12-31

Initial Sorane release for the FiiO SNOWSKY DISC.

### Added

- Open Sky UI with Bayer 8x8 dithered RGB565 sky gradients, frosted glass cards, and animated Concept A2 boot and shutdown splashes
- Straight single-column Library, Settings, Queue, Playlists, and Folders lists with Songs first and evenly spaced A-Z jump strip
- Reorganized 9-row Settings menu and 2-step first-run welcome
- 3-point Simple EQ (Bass / Vocal / Treble) with hold A/B compare
- Constellation Clock screensaver, Sunset sleep timer, and opt-in Weather on the sky (Wi-Fi only, off by default)

### Credits

- Built on discfw (commit ce6f658, FiiO stock Linux 4.4.94 kernel) and inspired by diskOS
- Licensed under GNU GPL v3.0 or later
