# Sorane

**A calmer, more personal listening experience for the FiiO SNOWSKY DISC.**

Powered by [diskOS](https://github.com/b0hemia/diskOS).

Sorane is a GPL-licensed, native music-player interface for the Disc's 360 × 360 round touchscreen. It brings original visual themes, a focused listening experience, and practical UX improvements to the device while retaining its existing audio engine, library, controls, and recovery mechanisms.

[![License: GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-459BD5?style=flat-square)](LICENSE) [![Status: In development](https://img.shields.io/badge/status-in%20development-4576B8?style=flat-square)](https://github.com/wihlarkop/sorane/issues/57)

[Open Sky](#open-sky) · [Development status](#development-status) · [Getting started](#getting-started) · [Documentation](#documentation)

## Open Sky

Our first original theme takes its cues from clear skies and the sea: atmospheric gradients, quiet translucent surfaces, and album artwork at the center of the listening experience. Daylight and Night appearances are designed for the round display.

<p align="center">
  <img src="docs/design/r02/open-sky-home-mockups.svg" width="420" alt="Open Sky Home design reference in Daylight and Night, with playing and idle states">
</p>

*Approved Home design reference (mockup, not a device photograph). Explore the [Open Sky design gallery](docs/design/roadmap57/index.html).*

- **Floating Player:** artwork-focused Now Playing, accessible playback controls, and smooth progress.
- **Home:** fixed clock, rotating shortcut selection, and a floating mini-player.
- **Music browsing:** Library, Search, Cover Flow, collections, and grouped Song Info.
- **Screensavers:** an Open Sky appearance alongside the existing styles.
- **Themes:** Open Sky coexists with the eight inherited classic themes; more original themes are planned.

## Development status

Sorane is in active development. The current hardware development target is **FiiO SNOWSKY DISC, firmware V2.57**. The following milestones describe development progress, not public release availability.

| Milestone | Status |
| --- | --- |
| Open Sky Now Playing and Floating Player | Owner-tested on Disc; merged ([#58](https://github.com/wihlarkop/sorane/pull/58), [#59](https://github.com/wihlarkop/sorane/pull/59)) |
| Open Sky Home | Owner-tested; merged ([#60](https://github.com/wihlarkop/sorane/pull/60)) |
| Screensaver, Library, Search, Collections and music Song Info | Reviewed batch and fixes accepted; merged ([#62](https://github.com/wihlarkop/sorane/pull/62)); remaining subview regression coverage is tracked separately |
| Immersive Artwork & Lyrics | Approved design; next implementation ([#61](https://github.com/wihlarkop/sorane/issues/61)) |
| Settings, Apps, connectivity, and remaining surfaces | Planned |
| Battery and unexpected startup selection | Investigations ([#63](https://github.com/wihlarkop/sorane/issues/63), [#64](https://github.com/wihlarkop/sorane/issues/64)) |
| Custom startup and shutdown animations | Planned ([#65](https://github.com/wihlarkop/sorane/issues/65)) |

Follow the [roadmap and detailed acceptance tracker](https://github.com/wihlarkop/sorane/issues/57), [Sorane changelog](docs/SORANE_CHANGELOG.md), and [proposed release plan](docs/RELEASING.md). A merged UI batch is not a public firmware release.

## Getting started

> [!IMPORTANT]
> This is a development repository, not a ready-to-flash Sorane release. The bundled upstream payload is not necessarily the latest Sorane UI. Do not use a stale payload or source checkout as a verified release.

### Developer testing

The current workflow uses the native C/LVGL UI on an already installed diskOS baseline. Start with the [upstream installation guide](docs/INSTALL.md) and [official diskOS v1.2.3 release](https://github.com/b0hemia/diskOS/releases/tag/v1.2.3) if you need to prepare a supported Disc.

1. Build the native MIPS `mq_ui` in Linux or WSL using the [UI build guide](ui/README.md) and [development workflow](docs/DEV_WORKFLOW.md).
2. Verify the source-matching output at `ui/mq_ui`, including its ELF architecture and SHA-256.
3. Enable Debug Mode on the Disc, set the documented local IP and one-time password, and use [the hot-reload script](tools/diskos-deploy.sh):

   ```bash
   ./tools/diskos-deploy.sh ui/mq_ui
   ```

4. Test on the physical device. Hot-reload is temporary; reboot returns to the installed firmware's configured UI. Do not commit credentials or use a flash for ordinary theme iteration.

### Installation and recovery

A permanent install replaces system software. Read the [installation guide](docs/INSTALL.md), [restore and recovery](docs/INSTALL.md#restore-stock-and-recover), and [RECOVERY.txt](RECOVERY.txt) first. Back up the music card and retain the verified stock backup. Keep the device powered and connected while flashing; when the flash result is unknown, follow the documented minimum 25-minute wait before recovery.

Do not distribute generated firmware images or stock root filesystems. They contain FiiO's software and must be constructed locally from the user's official firmware archive.

## Documentation

| I want to… | Start here |
| --- | --- |
| Understand the project | [Roadmap](https://github.com/wihlarkop/sorane/issues/57) · [Changelog](docs/SORANE_CHANGELOG.md) · [Release plan](docs/RELEASING.md) |
| See the designs | [Open Sky design gallery](docs/design/roadmap57/index.html) |
| Build and develop | [Development workflow](docs/DEV_WORKFLOW.md) · [Native UI](ui/README.md) · [Contributor instructions](AGENTS.md) |
| Install, restore, or recover | [Installation guide](docs/INSTALL.md) · [Recovery](RECOVERY.txt) |
| Explore device features | [Screen tour](docs/TOUR.md) |
| Find technical references | [Documentation index](docs/README.md) |
| Contribute or report a problem | [Contributing](CONTRIBUTING.md) · [Issues](https://github.com/wihlarkop/sorane/issues) · [Security](SECURITY.md) |

## Repository layout

| Path | Purpose |
| --- | --- |
| `ui/` | Native C/LVGL interface, theme kits, player IPC, and screen logic |
| `diskos_installer/` | Inherited Python installer and image preparation |
| `payload/` | Inherited boot hook and bundled UI payload; not the canonical development binary |
| `tools/` | Developer deployment and device diagnostic utilities |
| `docs/` | Project documentation, approved design references, and hardware notes |
| `flash/`, `spl-src/`, `src/usbboot/` | Existing low-level installation and recovery components |
| `licenses/`, `NOTICE.md` | Third-party licensing and attribution |

## Acknowledgements and license

Sorane is an independent community project, not affiliated with or endorsed by FiiO, SNOWSKY, or Ingenic.

- **[diskOS](https://github.com/b0hemia/diskOS)** by [b0hemia](https://github.com/b0hemia) and contributors is Sorane's technical foundation. The pinned baseline is [v1.2.3, commit 4f04976](https://github.com/b0hemia/diskOS/tree/4f04976248dcd73c78d77a3d5b3c73307e6a3c51). Its original themes, hardware integration, installer, recovery, documentation, and attribution are retained. [Support upstream development](https://ko-fi.com/b0hemia).
- **[discfw](https://github.com/olegantonyan/discfw)** is an independent community firmware project and a reference for future reliability research. It is not a runtime dependency or an integrated firmware backend of Sorane.

Sorane and its diskOS-derived code are licensed under **GNU GPL v3.0 or later**. See [LICENSE](LICENSE), [NOTICE.md](NOTICE.md), [licenses/](licenses/), and [SPL_SOURCE.md](SPL_SOURCE.md) for licensing, attribution, and corresponding source. Bundled third-party components and artwork retain their respective licenses and rights. The preserved upstream [release history](CHANGELOG.md) is distinct from Sorane's version history.
