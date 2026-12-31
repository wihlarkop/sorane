# Sorane Flasher UI/UX Revamp (`v1.26`)

## Overview

The desktop companion and flasher (`flasher-app`) has been reorganized into a calm, modular, **pure-Slint** shell that unifies all features from `v1.3`, `v1.12`, `v1.14`, `v1.24`, and `v1.25` without altering any validation or flashing logic in `discfw-flasher-core`.

- **Zero new dependencies:** `flasher-app/crates/app/Cargo.toml` is unchanged (pure `slint ~1.19` with the existing software renderer and bundled IBM Plex Sans fonts).
- **Zero WebView / Electron / heavy assets:** navigation icons are inline vector `Path` commands.
- **Zero continuous animations or idle redraw timers:** all surfaces, borders, and focus rings are static flat vector shapes.
- **Dynamic versioning:** the app version displayed in the navigation rail, window title, and footer comes dynamically from `Cargo.toml` via `crate::VERSION` (`env!("CARGO_PKG_VERSION")` + short commit hash), with no hardcoded version strings.

## Modular Slint layout

All UI files live under `flasher-app/crates/app/ui/`:

| File | Responsibility |
|---|---|
| `theme.slint` | Shared enums/structs (`Screen`, `NavSection`, `Action`, `Tone`, etc.) and `global Theme` Open Sky dark tokens, spacing, and radii |
| `components.slint` | Reusable accessible primitives (`Btn` roles, `SubTabBar`, `SafetyStrip`, `EmptyState`, `AlertBox`, `WifiTargetBox`, `LogPanel`, `ThemeDisc`, etc.) |
| `nav.slint` | Collapsible left `NavRail` (inline vector icons + labels) and calm `HeaderBar` (section title, Disc connection pill, 4-step guided flow strip) |
| `flasher.slint` | Root `AppWindow` shell composing the rail, header, contextual sub-tabs, and all 14 screens |

## Navigation information architecture

Five calm top-level sections group every existing feature:

| Rail section | Screens / Sub-tabs | Notes |
|---|---|---|
| **Install & Restore** | Guided flow: `Home` → `Source` → `Connect` → `Run` → `Done` | Explicit `SafetyStrip` (`mtd2` only, `mtd6` untouched, verified offline ZIP required), 4-step progress strip, single primary CTA (`Start Update`), collapsible technical log drawer collapsed by default |
| **Sync & Update** | `Sync Music & Lyrics` \| `Firmware Update` | One-click access to drag-and-drop music/lyrics sync or USB/Wi-Fi firmware updates |
| **Personalize** | `Sky Presets` \| `Preset Packs` \| `Theme Studio` | Combines `v1.3` Sky gradients, `v1.12` `.sorane-pack` export/import/diff/apply/rollback, and `v1.24` live circular Theme Studio |
| **Library Tools** | `Library Doctor` \| `Tag & Cover Fixer` | Combines `v1.14` read-only auditor & dry-run cover resizer with `v1.25` FLAC/MP3 tag editor and folder cover fixer |
| **Backup & Device** | `Device & Logs` \| `Settings Backup` \| `Hot-Reload UI` | Connection status, mDNS scan, saved Disc profile, recent history, collapsible technical logs, settings archive/restore, and `discui` hot-reload |

### Responsive & keyboard polish

- **Responsive window sizing:** `preferred-width: 980px`, `preferred-height: 680px`, `min-width: 640px`, `min-height: 520px`. At compact laptop sizes (`880x600`) the full rail stays readable; below `860px` width (or when toggled via `«`/`»`) the rail compacts to `60px` icon mode.
- **Button roles:** `primary` (one unmistakable primary CTA per screen state), secondary (default bordered surface), `danger`, and `ghost`.
- **Keyboard focus & accessibility:** interactive custom controls (`Btn`, `Segment`, `SubTab`, `NavItem`, `ActionCard`, `OptionCard`, `LogPanel` toggle, header Disc pill, Wi-Fi chips) wrap `FocusScope` with Enter/Space activation and a visible `2px` `Theme.focus` (`#78b4ff`) ring plus `accessible-role` / `accessible-label`.
- **Explicit outcomes & empty states:** non-blocking inline `AlertBox` banners convey `ok`, `warn`, `danger`, and `muted` states, and `EmptyState` cards explain empty folder/selection/profile states clearly.

## Design tokens & WCAG AA contrast ratios

Verified mathematically via sRGB relative luminance formula (`(L1 + 0.05) / (L2 + 0.05)`):

| Token | Hex | Against | Contrast | Requirement |
|---|---|---|---|---|
| `text` | `#ecf1f8` | `bg` (`#0f141d`) | `16.26:1` | >= 4.5:1 (PASS) |
| `text` | `#ecf1f8` | `panel` (`#192231`) | `14.08:1` | >= 4.5:1 (PASS) |
| `text` | `#ecf1f8` | `rail` (`#121824`) | `15.66:1` | >= 4.5:1 (PASS) |
| `text` | `#ecf1f8` | `header` (`#141b28`) | `15.20:1` | >= 4.5:1 (PASS) |
| `muted` | `#a9b7cc` | `bg` (`#0f141d`) | `9.08:1` | >= 4.5:1 (PASS) |
| `muted` | `#a9b7cc` | `panel` (`#192231`) | `7.86:1` | >= 4.5:1 (PASS) |
| `dim` | `#8d9db5` | `bg` (`#0f141d`) | `6.70:1` | >= 4.5:1 (PASS) |
| `dim` | `#8d9db5` | `panel` (`#192231`) | `5.80:1` | >= 4.5:1 (PASS) |
| `on-accent` | `#ffffff` | `accent` (`#2465d8`) | `5.35:1` | >= 4.5:1 (PASS) |
| `on-accent` | `#ffffff` | `accent-hover` (`#2b6ee6`) | `4.69:1` | >= 4.5:1 (PASS) |
| `on-accent` | `#ffffff` | `danger-btn` (`#b83543`) | `5.79:1` | >= 4.5:1 (PASS) |
| `accent-text` | `#8fc0ff` | `accent-soft` (`#192c4a`) | `7.43:1` | >= 4.5:1 (PASS) |
| `ok` | `#55d187` | `ok-soft` (`#142920`) | `7.94:1` | >= 4.5:1 (PASS) |
| `warn` | `#f0be5b` | `warn-soft` (`#2c2313`) | `9.01:1` | >= 4.5:1 (PASS) |
| `danger` | `#ff8585` | `danger-soft` (`#311920`) | `6.93:1` | >= 4.5:1 (PASS) |
| `border` | `#5d7294` | `bg` (`#0f141d`) | `3.78:1` | >= 3.0:1 (PASS) |
| `border` | `#5d7294` | `panel` (`#192231`) | `3.27:1` | >= 3.0:1 (PASS) |
| `focus` | `#78b4ff` | `panel` (`#192231`) | `7.43:1` | >= 3.0:1 (PASS) |

## Separate release-tagging convention (`flasher-vX.Y.Z`)

The desktop flasher/companion app evolves on its own cadence independent of Disc firmware builds:

- **Firmware tags:** `vX.Y.Z` (e.g., `v1.0.0`)
- **Flasher/companion tags:** `flasher-vX.Y.Z` (e.g., `flasher-v0.2.0`, and `flasher-v1.0.0` only after explicit release approval)
- No git tag is created and `flasher-app/Cargo.toml` stays at `0.1.0` until release approval.

## Pending verification commands

This branch was prepared as coding-only (no `cargo`, `rustc`, Docker, or screenshot commands were executed locally). Run on a Linux/CI host or workstation with Rust 1.95+:

```sh
cd flasher-app

# 1. Unit tests & core/app compile check
cargo test --workspace

# 2. Release builds (GUI + headless CLI)
cargo build --release
cargo build --release --no-default-features

# 3. Render updated Slint UI screenshots (includes home_desktop, home_compact_laptop, device_screen)
DISCFW_SCREENSHOT_DIR=/tmp/sorane-flasher-shots \
  cargo test -p discfw-flasher -- render_ui_screenshots --ignored --exact

# 4. Measure binary size & idle RSS before vs after revamp
ls -lh target/release/discfw-flasher
size target/release/discfw-flasher   # or Get-Item on Windows
/usr/bin/time -v target/release/discfw-flasher --help
```

Check manually on the rendered screenshots and live window:
- Left rail expanded at `980x680` and `880x600`, auto-compact at `< 860px` (`680x740` legacy shots)
- All 5 rail sections and contextual sub-tab bars (`Sync & Update`, `Personalize`, `Library Tools`, `Backup & Device`)
- `Theme Studio` circular 360×360 preview layout at desktop width
- `Tab` / `Shift+Tab` focus rings and `Enter` / `Space` activation on buttons, sub-tabs, nav items, and cards
- Zero clipped text, zero unexpected horizontal scrollbars, and collapsed technical log drawer on initial open
