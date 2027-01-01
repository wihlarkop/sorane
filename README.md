# Sorane

**Open Sky firmware & Sorane Studio companion app for the [FiiO Snowsky Disc](https://www.fiio.com/disc)**, built on [discfw](https://github.com/olegantonyan/discfw) **1.0.2+** (`ce6f6584ee057e477ce34f4bbea04bea9a279827`) and crediting [diskOS](https://github.com/b0hemia/diskOS).

[![Build status](https://img.shields.io/github/actions/workflow/status/wihlarkop/sorane/build.yml?branch=main&label=build)](https://github.com/wihlarkop/sorane/actions/workflows/build.yml?query=branch%3Amain)
[![Test status](https://img.shields.io/github/actions/workflow/status/wihlarkop/sorane/test.yml?branch=main&label=tests)](https://github.com/wihlarkop/sorane/actions/workflows/test.yml?query=branch%3Amain)
[![License](https://img.shields.io/badge/license-GPL--3.0--or--later-blue)](LICENSE)

Runs on the stock FiiO Linux 4.4.94 kernel (`MAINLINE=0`), defaults to the **Open Sky** theme (original **discFW** themes remain available), and keeps **on-device OTA disabled** (`BR2_PACKAGE_DISCFW_OTA` off) until detached firmware signing (`#75`) and public-release gates are complete.

| Base component | Supported / pinned version |
|:---|:---|
| Upstream `discfw` | `1.0.2+` (commit `ce6f658`, includes DAC filter fix `1efa0e9`) |
| FiiO stock firmware | **V2.73** (recommended) · **V2.57** (fallback) |
| Kernel | Stock FiiO Linux `4.4.94` (`MAINLINE=0`) |

## Screenshots

### Open Sky UI
| | | |
|:---:|:---:|:---:|
| <img src="sorane/docs/img/home-day.png" width="220" alt="Home (Day)"> | <img src="sorane/docs/img/home-snow.png" width="220" alt="Home (Snowy night)"> | <img src="sorane/docs/img/lock-sunset.png" width="220" alt="Lock screen (Sunset sleep)"> |
| Home — clear day | Home — snowy night | Lock screen — sunset sleep |
| <img src="sorane/docs/img/splash.png" width="220" alt="Boot splash"> | <img src="sorane/docs/img/eq3.png" width="220" alt="Simple 3-point EQ"> | <img src="sorane/docs/img/settings.png" width="220" alt="Settings"> |
| Boot & shutdown splash | Simple EQ + A/B compare | 9-row Settings |
| <img src="sorane/docs/img/saver.png" width="220" alt="Constellation Clock Screensaver"> | | |
| Constellation Clock Screensaver | | |

### Sorane Studio (`flasher-app/`, Rust + Slint)
| | |
|:---:|:---:|
| <img src="sorane/docs/img/flasher-home.png" width="320" alt="Sorane Studio home"> | <img src="sorane/docs/img/flasher-hotreload.png" width="320" alt="Hot-Reload discui"> |
| Home & companion tools | Developer Hot-Reload (`discui`) |

## Features

### Sorane (Firmware)
- **Open Sky UI:** Bayer 8×8 dithered RGB565 sky gradients (dawn, day, dusk, night), animated Concept A2 boot & reverse shutdown splashes, frosted glass cards, single-column lists, Songs first in Library, A–Z jump strip, **Surprise me**, 9-row Settings, and 2-step first-run welcome.
- **Themes:** **Open Sky** (Auto / Light / Dark), **discFW Dark**, **Vinyl Deck** (turntable Now Playing & brass shelf Home), **Chrono Minimal** (60-tick watch dial), and **Retro Cassette Deck** (dual spinning reels & 4-digit counter).
- **Audio & EQ:** MPD gapless playback, ReplayGain, Crossfade/MixRamp, **USB DAC Audiophile Screen** (sample-rate readout, `USB > CS43131 > 3.5mm/4.4mm` or `S/PDIF` path, quick DAC filter), Bluetooth **Absolute Volume ON by default**, **Safe Volume Handoff** (15% safe cap on switch), **Audio Ring & Stereo VU Meter**, 3-point **Simple EQ** with **A/B** compare, 10-band graphic & 20-band parametric EQ, plus **Crossfeed & Night Mode DSP**.
- **Atmosphere & Screens:** **Constellation Clock Screensaver**, **GIF Idle Screensaver**, **Desk Clock & Weather Station**, **Sunset sleep timer**, **Weather on the sky** (opt-in, Wi-Fi only), and **Sleep Sanctuary** (6-layer ambient mixer).
- **Library, Tools & Daily Use:** **A–B loop & Track Bookmark**, **Smart Playlists**, **Album Roulette Dial**, **Album Booklet Reader**, **Sorane Wrapped** (offline listening recap & SVG/JSON export), **Focus / Study Timer**, **On-Device Backup & Restore** (`.m3u8` export), and **Diagnostics & Bug Report**.

### Sorane Studio (Desktop App)
- **Flash & Restore:** Mask-ROM install, `mtd2` backup & restore, official **Restore Stock (V2.73 / V2.57)**, and Wi-Fi SSH updates (pure-Rust `russh`).
- **Theme Studio:** Live 360×360 circular preview, full 41-field firmware schema, 13 WCAG contrast checks, import/export, and verified SD upload.
- **GIF Asset Studio:** Resize and optimize GIFs to firmware `saver_gif` limits (`360×360`, 256 KiB/frame, 2 MB file) with live circular preview and SHA-256-verified SD upload.
- **Library Doctor & Tag/Cover Fixer:** Read-only library audit, safe PNG/JPEG cover resizing with `.orig` backups, FLAC/ID3 tag preview, mojibake suggestions, and cover sidecars.
- **Sync, Backup & Dev Tools:** **Preset Packs**, Music & Lyrics Sync over SSH, Settings Backup/Restore (secrets excluded), mDNS `.local` scan, and **Hot-Reload (`discui`)**.

## Quick start

**Install** (requires stock FiiO **V2.57** or **V2.73**):
1. Download **Sorane Studio** (`sorane-studio`) and the firmware image from [Releases](https://github.com/wihlarkop/sorane/releases).
2. Back up `mtd2` first (mask-ROM mode: power off → hold **Volume Down** → plug USB):
   ```sh
   sorane-studio backup ./backup-mtd2
   ```
3. Flash the image in mask-ROM mode via the GUI (**Install**), or CLI:
   ```sh
   sorane-studio install --allow-unverified sorane-VERSION.squashfs
   ```
4. Unplug USB and hold **Power** for ~6 s to boot.

**Update:**
- **Over Wi-Fi or USB (PC):** open **Sorane Studio** → **Update** (CLI: `sorane-studio update --host <IP>` or `--port <PORT>`).
- **On-device OTA:** intentionally **disabled** (`BR2_PACKAGE_DISCFW_OTA` off) until `#75` detached signing and a Sorane-owned release channel are ready.

**Restore stock / backup:**
- GUI: **Restore from backup** or **Restore stock firmware**.
- CLI: `sorane-studio restore-backup ./backup-mtd2` or `sorane-studio restore-stock --zip <FIIO_ZIP>`.

> Sorane only writes `mtd2` (rootfs) and `/usr/data/discfw` (`mtd7`). Bootloader (`mtd0`), kernel (`mtd1`), recovery (`mtd3`/`mtd4`), OTA flag (`mtd5`), and unit data (`mtd6`) are never modified.

## Credits & Upstream

Sorane is a downstream fork of **[discfw](https://github.com/olegantonyan/discfw)** by Oleg Antonyan, which provides the Buildroot base, MPD/discd/discsys architecture, `discui` foundation, `discflash` updater, and companion app core. Both projects build on early hardware research, SPL, and mask-ROM documentation from **[diskOS](https://github.com/b0hemia/diskOS)**.

All upstream **discfw** documentation remains in this repo:
- [docs/USAGE.md](docs/USAGE.md) — UI, buttons, settings, Wi-Fi, Bluetooth, modes
- [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) — buildroot, host tests, design, partitions
- [docs/HARDWARE.md](docs/HARDWARE.md) — chips, buses, pins, NAND, mask-ROM
- [docs/STOCK_KERNEL.md](docs/STOCK_KERNEL.md) — stock kernel workarounds & SHA-256-verified blobs loaded from `mtd4`
- [docs/BATTERY.md](docs/BATTERY.md) — battery current analysis
- [docs/MAINLINE.md](docs/MAINLINE.md) — experimental Linux 7.4 port
- [flasher-app/README.md](flasher-app/README.md) — PC companion app & mask-ROM writer

## License

GPL-3.0-or-later ([LICENSE](LICENSE)). Patches in `patches/` keep the license of the upstream projects they patch; downloaded Buildroot packages keep their own licenses (`make br-legal-info`).
