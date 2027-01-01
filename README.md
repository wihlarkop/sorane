# Sorane

**Open Sky firmware & Sorane Studio companion app for the [FiiO Snowsky Disc](https://www.fiio.com/disc)**, built on [discfw](https://github.com/olegantonyan/discfw) (`ce6f6584ee057e477ce34f4bbea04bea9a279827`) and crediting [diskOS](https://github.com/b0hemia/diskOS).

[![Build status](https://img.shields.io/github/actions/workflow/status/wihlarkop/sorane/build.yml?branch=main&label=build)](https://github.com/wihlarkop/sorane/actions/workflows/build.yml?query=branch%3Amain)
[![Test status](https://img.shields.io/github/actions/workflow/status/wihlarkop/sorane/test.yml?branch=main&label=tests)](https://github.com/wihlarkop/sorane/actions/workflows/test.yml?query=branch%3Amain)
[![License](https://img.shields.io/github/license/wihlarkop/sorane)](LICENSE)

Runs on the stock FiiO Linux 4.4.94 kernel (`MAINLINE=0`), defaults to the **Open Sky** theme (original **discFW** themes remain available), and keeps **on-device OTA disabled** (`BR2_PACKAGE_DISCFW_OTA` off) until detached firmware signing (`#75`) and public-release gates are complete.

## Release Waves

| Tag | Branch | Status | Summary |
|---|---|---|---|
| `v1.0.0` | `main` | Published (`Latest`) | Base Open Sky UI, A2 boot/shutdown splashes, 3-point Simple EQ, Weather, Constellation screensaver |
| `studio-v1.0.0` | `wihlarkop/v137-sorane-studio-rebrand` | Draft Pre-release | Unified **Sorane Studio** desktop app (`cargo test` 95/95, Theme Studio, GIF Studio, Library Doctor, Tag & Cover Fixer, UX revamp) |
| `v1.1.0` | `sorane/v1.1.0` | Draft Pre-release (CI building) | Hardening (`v1.19`), Living Open Sky (`v1.1`+`v1.2`), **Vinyl Deck**, **Chrono Minimal**, **Cassette Deck**, **USB DAC Screen**, GIF Idle Saver, Safe Volume Handoff, Audio Ring / VU |
| `v1.2.0` | `sorane/v1.2.0` | Tagged (ready after `v1.1.0`) | Crossfeed & Night Mode DSP, Focus Timer, On-Device Backup, Sorane Wrapped, Smart Playlists, Diagnostics, Sleep Sanctuary, Desk Clock, Album Roulette, Album Booklet |

> **Safety notice:** Pre-release waves (`studio-v1.0.0`, `v1.1.0`, `v1.2.0`) are for owner hardware verification on stock **V2.73** (with **V2.57** fallback). Public binary release remains gated on detached signing (`#75`), `battery.temp_max` thermal measurement, codec license review (`fdk-aac` / `libfreeaptx`), `spl.bin` review, and mid-write power-cut mitigation.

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

## Highlights

- **Open Sky UI:** Bayer 8×8 dithered RGB565 sky gradients (dawn/day/dusk/night), animated Concept A2 boot & reverse shutdown splashes, frosted glass cards, fixed centered single-column lists, Songs first in Library, evenly spaced A–Z strip, **Surprise me**, 9-row Settings, and 2-step first-run welcome.
- **Additional Themes (`v1.1.0`):** **Vinyl Deck**, **Chrono Minimal**, and **Retro Cassette Deck**, all built on the shared `ui_theme` registry with pure LVGL heart icons and clean focus rings.
- **Audio & EQ:** MPD gapless playback, ReplayGain, Crossfade/MixRamp, USB DAC (upgraded audiophile view in `v1.1.0`), Bluetooth **Absolute Volume ON by default**, 3-point **Simple EQ** (`Bass / Vocal / Treble`) with hold **A/B** (`Flat`) compare, plus 10-band graphic & 20-band parametric EQ.
- **Atmosphere (opt-in):** **Constellation Clock Screensaver** (`saver.idle`), **GIF Idle Screensaver** (`v1.1.0`), **Sunset sleep timer** (`☾ 15m`), and **Weather on the sky** (auto-city from `time.zone` + Region→City picker, `wttr.in` over HTTPS on Wi-Fi only, off by default).
- **Sorane Studio (`flasher-app/`):** Lightweight pure-Slint desktop companion (`sorane-studio`, keeping legacy `discfw-flasher` entry point compatibility): **Flash & Restore Stock (V2.73 / V2.57)**, **Wi-Fi SSH updates**, **Theme Studio** (41 fields, 13 WCAG checks, live circular preview), **GIF Asset Studio** (`360×360` optimizer), **Library Doctor**, **Tag & Cover Fixer**, **Preset Packs**, **Music/Lyrics Sync**, **Settings Backup/Restore** (secrets excluded), and **Hot-Reload (`discui`)**.

## Quick start

**Install** (requires stock FiiO **V2.57** or **V2.73**):
1. Download **Sorane Studio** (`sorane-studio`) and the firmware image from [Releases](https://github.com/wihlarkop/sorane/releases).
2. Back up `mtd2` first (mask-ROM mode: power off → hold **Volume Down** → plug USB):
   ```sh
   sorane-studio backup ./backup-mtd2
   ```
3. Flash the image in mask-ROM mode via the GUI (**Install**), or CLI:
   ```sh
   sorane-studio install --allow-unverified discfw-VERSION.squashfs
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
