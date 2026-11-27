# Sorane

A customizable, round-screen music interface for the **FiiO SNOWSKY DISC**, built on [diskOS](https://github.com/b0hemia/diskOS) by [b0hemia](https://github.com/b0hemia) and its contributors.

[![GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-8EAF93?style=flat-square)](LICENSE) [![Roadmap](https://img.shields.io/badge/roadmap-active-459BD5?style=flat-square)](https://github.com/wihlarkop/sorane/issues/57)

## What is Sorane?

Sorane extends diskOS with original, selectable themes and focused improvements to the user experience. The existing player, library, hardware controls, installer and recovery remain the foundation. Themes are developed a screen at a time and tested on a physical Disc.

- **Base:** diskOS v1.2.3 ([pinned upstream source](https://github.com/b0hemia/diskOS/tree/4f04976248dcd73c78d77a3d5b3c73307e6a3c51)).
- **Display:** 360 × 360 round touchscreen.
- **Device development:** FiiO SNOWSKY DISC with stock firmware V2.57.
- **Status:** active development; no independent Sorane firmware release yet.

## Themes

The eight original diskOS themes — Halo, Something, Hi-Fi, Terminal, Bauhaus, Blueprint, Stone and Zine — are retained.

<p align="center">
  <img src="docs/assets/themes-home.png" alt="The eight original diskOS themes (upstream reference)" width="100%">
</p>

*Original diskOS themes, courtesy of the upstream project.*

| Sorane theme | Direction | Status |
| --- | --- | --- |
| Open Sky | Clear daylight and deep-blue night, with atmospheric gradients and translucent controls | Now Playing and Floating Player accepted on device ([PR #58](https://github.com/wihlarkop/sorane/pull/58), [PR #59](https://github.com/wihlarkop/sorane/pull/59)); Home design next |

The existing theme selector and appearance settings are reused; original themes remain available alongside Sorane themes. See the [development roadmap](https://github.com/wihlarkop/sorane/issues/57).

## Installation and development

Sorane is currently being developed on top of the installed diskOS baseline. To prepare a Disc, use the official [diskOS v1.2.3 release](https://github.com/b0hemia/diskOS/releases/tag/v1.2.3) and read the [installation guide](docs/INSTALL.md). The installer replaces the Disc's system software; back up your music and keep a copy of the saved stock image. Keep USB connected and the computer awake until verification completes.

For **theme development on an already installed Disc**, there is no need to flash firmware for every change:

1. Build the native `mq_ui` in Linux/WSL using the [UI build instructions](ui/README.md) and [development workflow](docs/DEV_WORKFLOW.md).
2. Enable Debug Mode on the Disc and connect it to a reachable local network.
3. Hot-reload your built UI using [`tools/diskos-deploy.sh`](tools/diskos-deploy.sh). Follow its documented IP/password setup; do not commit credentials.
4. Validate appearance, controls and theme switching on the physical device. Reboot to return to the flashed build after temporary testing.

Read [RECOVERY.txt](RECOVERY.txt) and [restore and recovery](docs/INSTALL.md#restore-stock-and-recover) before any firmware operation. If a flash result is unknown or timed out, leave the Disc powered and connected for at least 25 minutes after the error and follow the recovery guide.

## Project resources

| Resource | Link |
| --- | --- |
| Sorane roadmap | [Issue #57](https://github.com/wihlarkop/sorane/issues/57) |
| Original diskOS guide and features | [Upstream README, v1.2.3](https://github.com/b0hemia/diskOS/blob/4f04976248dcd73c78d77a3d5b3c73307e6a3c51/README.md) |
| Screen and feature tour | [docs/TOUR.md](docs/TOUR.md) |
| Installation and recovery | [docs/INSTALL.md](docs/INSTALL.md) |
| Native development | [ui/README.md](ui/README.md) · [AGENTS.md](AGENTS.md) |
| All upstream documentation | [docs/README.md](docs/README.md) |
| Contributing and security | [CONTRIBUTING.md](CONTRIBUTING.md) · [SECURITY.md](SECURITY.md) |

Sorane is an independent community modification, not affiliated with or endorsed by FiiO, Snowsky or Ingenic. Original development, documentation and artwork credits remain with diskOS and its respective contributors and rights holders.

## License and support

diskOS is free software under the GNU GPL v3.0 or later; see [LICENSE](LICENSE). This covers the
installer, scripts, documentation, the on-device UI in [ui/](ui/) and the website in [site/](site/).
Third-party components keep their own licences (see [NOTICE.md](NOTICE.md)). Releases up to 1.2.2
published the installer and tools under the MIT licence; see [NOTICE.md](NOTICE.md).
The website grant covers only rights held by diskOS contributors; third-party artwork and
trademarks remain with their respective owners.
Website fonts retain their own licences; see [licenses/README.md](licenses/README.md#website-fonts).
Third-party license details and corresponding source are listed in [NOTICE.md](NOTICE.md),
[SPL_SOURCE.md](SPL_SOURCE.md), and [licenses/](licenses/).

DiskOS is an open-source hobby project maintained by b0hemia, with community contributions.
Tips are optional, but they help keep testing, reverse-engineering, documentation, and release
work moving.

<p align="center">
  <a href="https://ko-fi.com/b0hemia">
    <img alt="Support diskOS on Ko-fi" src="https://img.shields.io/badge/Support%20diskOS%20on%20Ko--fi-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white">
  </a>
</p>

> [!WARNING]
> Do not redistribute generated `diskos_*.bin` images. They contain FiiO's root filesystem.
> Build them locally from firmware you obtained from FiiO and share the installer instead.
