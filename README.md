# Sorane

**Open Sky firmware & companion flasher for the [FiiO Snowsky Disc](https://www.fiio.com/disc)**, based on [discfw](https://github.com/olegantonyan/discfw) (`ce6f658`).

[![Build status](https://img.shields.io/github/actions/workflow/status/wihlarkop/sorane/build.yml?branch=main&label=build)](https://github.com/wihlarkop/sorane/actions/workflows/build.yml?query=branch%3Amain)
[![Test status](https://img.shields.io/github/actions/workflow/status/wihlarkop/sorane/test.yml?branch=main&label=tests)](https://github.com/wihlarkop/sorane/actions/workflows/test.yml?query=branch%3Amain)
[![License](https://img.shields.io/github/license/wihlarkop/sorane)](LICENSE)

Runs on the stock FiiO Linux 4.4.94 kernel (`MAINLINE=0`), defaults to the **Open Sky** theme (original **discFW** themes remain available), and uses **Ed25519-signed OTA** pointing at [`wihlarkop/sorane`](https://github.com/wihlarkop/sorane).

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

### Companion Flasher (`flasher-app/`, Rust + Slint)
| | |
|:---:|:---:|
| <img src="sorane/docs/img/flasher-home.png" width="320" alt="Flasher home"> | <img src="sorane/docs/img/flasher-hotreload.png" width="320" alt="Hot-Reload discui"> |
| Home & companion tools | Developer Hot-Reload (`discui`) |

## Highlights

- **Open Sky UI:** Bayer 8×8 dithered RGB565 sky gradients (dawn/day/dusk/night), animated Concept A2 boot & reverse shutdown splashes, frosted glass cards, fixed centered single-column lists, Songs first in Library, evenly spaced A–Z strip, **Surprise me**, 9-row Settings, and 2-step first-run welcome.
- **Audio & EQ:** MPD gapless playback, ReplayGain, Crossfade/MixRamp, USB DAC, Bluetooth **Absolute Volume ON by default**, 3-point **Simple EQ** (`Bass / Vocal / Treble`) with hold **A/B** (`Flat`) compare, plus 10-band graphic & 20-band parametric EQ.
- **Atmosphere (opt-in):** **Constellation Clock Screensaver** (`saver.idle`), **Sunset sleep timer** (`☾ 15m`), and **Weather on the sky** (auto-city from `time.zone` + Region→City picker, `wttr.in` over HTTPS on Wi-Fi only, off by default).
- **Companion Flasher (`flasher-app/`):** centered Slint UI, Wi-Fi SSH updates (no USB cable needed after setup), mDNS `.local` scan, saved Disc profile, Music/Lyrics Sync, Settings Backup/Restore (secrets excluded), developer Hot-Reload (`discui`), and `discfw-flasher sign-ota` CLI (`clap`).
- **Signed OTA:** Ed25519 manifest verification (`keyid: 63e583268ac1fd2b`) in both `flasher-app` and on-device `sorane-verify`.

## Quick start

**Install** (requires stock FiiO **V2.57** or **V2.73**):
1. Download `discfw-flasher` and the firmware image from [Releases](https://github.com/wihlarkop/sorane/releases).
2. Back up `mtd2` first (mask-ROM mode: power off → hold **Volume Down** → plug USB):
   ```sh
   discfw-flasher backup ./backup-mtd2
   ```
3. Flash the image in mask-ROM mode via the GUI (**Install**), or CLI:
   ```sh
   discfw-flasher install --allow-unverified discfw-VERSION.squashfs
   ```
4. Unplug USB and hold **Power** for ~6 s to boot.

**Update:**
- **Over Wi-Fi (on Disc):** Settings → About → Version → **Check for updates**.
- **Over Wi-Fi or USB (PC):** open `discfw-flasher` → **Update** (CLI: `discfw-flasher update --host <IP>` or `--port <PORT>`).

**Restore stock / backup:**
- GUI: **Restore from backup** or **Restore stock firmware**.
- CLI: `discfw-flasher restore-backup ./backup-mtd2` or `discfw-flasher restore-stock --zip <FIIO_ZIP>`.

**Sign an OTA manifest (maintainers):**
```sh
discfw-flasher sign-ota --key ~/.ssh/sorane_release_ed25519 --image discfw-VERSION.squashfs --version 1.0.0 --commit <SHA> --seq 1 --out ota.txt
```

> Sorane only writes `mtd2` (rootfs) and `/usr/data/discfw` (`mtd7`). Bootloader (`mtd0`), kernel (`mtd1`), recovery (`mtd3`/`mtd4`), OTA flag (`mtd5`), and unit data (`mtd6`) are never modified.

## Credits & Upstream

Sorane is a downstream fork of **[discfw](https://github.com/olegantonyan/discfw)** by Oleg Antonyan, which provides the Buildroot base, MPD/discd/discsys architecture, `discui` foundation, `discflash` updater, and `flasher-app` core. Both projects build on early hardware research, SPL, and mask-ROM documentation from **[diskOS](https://github.com/b0hemia/diskOS)**.

All upstream **discfw** documentation remains in this repo:
- [docs/USAGE.md](docs/USAGE.md) — UI, buttons, settings, Wi-Fi, Bluetooth, modes, OTA
- [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) — buildroot, host tests, design, partitions
- [docs/HARDWARE.md](docs/HARDWARE.md) — chips, buses, pins, NAND, mask-ROM
- [docs/STOCK_KERNEL.md](docs/STOCK_KERNEL.md) — stock kernel workarounds & SHA-256-verified blobs loaded from `mtd4`
- [docs/BATTERY.md](docs/BATTERY.md) — battery current analysis
- [docs/MAINLINE.md](docs/MAINLINE.md) — experimental Linux 7.4 port
- [flasher-app/README.md](flasher-app/README.md) — PC flasher & mask-ROM writer

## License

GPL-3.0-or-later ([LICENSE](LICENSE)). Patches in `patches/` keep the license of the upstream projects they patch; downloaded Buildroot packages keep their own licenses (`make br-legal-info`).
