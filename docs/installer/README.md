# Sorane Installer

The desktop application is a guided ttkbootstrap installer over the existing Python installation services. It preserves the installer CLI and its firmware validation, backup, restore, confirmation, and recovery safeguards. The Textual terminal application remains unchanged in this GUI redesign.

## Launch

```powershell
uv sync --locked --extra gui
uv run --locked --extra gui -- python -m diskos_installer gui
```

Legacy wrappers and the `diskos-installer` package and CLI names remain available for compatibility.

## Offline Dry Run

After installing the locked environment, launch the simulation without network access:

```powershell
uv run --locked --offline --no-sync --extra gui -- python -m diskos_installer gui --dry-run
```

Choose an install, update, restore, connection, validation, tool, backup, disconnect, unknown-write, or cancellation fixture. The guided Connect, Readiness, Action, Preparation, Review, Progress, and Result pages are the same pages used by the desktop installer. Simulation mode is clearly marked, uses deterministic fixtures, and cannot access USB, the network, production state, elevation, or real device writes.

The standalone CLI simulation remains available:

```powershell
uv run --locked --offline --no-sync -- python -m diskos_installer dry-run --scenario install-success
```

## Runtime GUI Captures

These PNGs were captured from the running Windows desktop application. Simulated outcomes are fixture-driven; no physical Disc or USB device was accessed.

- Welcome and connection guide at [800 x 600](screenshots/gui-redesign/welcome-800x600-light.png) and [1024 x 768](screenshots/gui-redesign/connect-1024x768-dark.png)
- [Dark 1280 x 800 Welcome](screenshots/gui-redesign/welcome-1280x800-dark.png)
- [Install Sorane](screenshots/gui-redesign/install-prepare-1024x768-light.png), [Update Sorane](screenshots/gui-redesign/update-prepare-1024x768-light.png), and [Restore stock firmware](screenshots/gui-redesign/restore-prepare-1024x768-light.png)
- Compact task pages: [Install](screenshots/gui-redesign/install-prepare-800x600-light.png), [Update](screenshots/gui-redesign/update-prepare-800x600-light.png), and [Restore](screenshots/gui-redesign/restore-prepare-800x600-light.png) at 800 x 600; [Install](screenshots/gui-redesign/install-prepare-1280x800-light.png) at 1280 x 800
- [Light Settings](screenshots/gui-redesign/settings-800x600-light.png), [Dark Settings](screenshots/gui-redesign/settings-1024x768-dark.png), [Diagnostics](screenshots/gui-redesign/diagnostics-1024x768-light.png), and [Dry Run scenario selection](screenshots/gui-redesign/dry-run-selector-800x600-light.png)
- [Installation review](screenshots/gui-redesign/install-success-review-1024x768-light.png), [Progress](screenshots/gui-redesign/install-success-progress-1024x768-light.png), and [Completion](screenshots/gui-redesign/install-success-1024x768-light.png)
- [Update completion](screenshots/gui-redesign/update-success-1024x768-light.png) and [Restore completion](screenshots/gui-redesign/restore-success-1024x768-light.png)
- [Firmware validation error](screenshots/gui-redesign/corrupt-firmware-1024x768-light.png), [Disconnected Disc](screenshots/gui-redesign/disconnected-1024x768-light.png), and [Unknown write outcome / recovery guidance](screenshots/gui-redesign/unknown-write-result-1024x768-light.png)
- [All fixture outcomes](screenshots/gui-redesign/)

TUI runtime evidence from the earlier implementation remains in [`screenshots/`](screenshots/); the TUI was frozen for this iteration and its design was not changed.

## Manual GUI Acceptance

- Launch in Light, Dark, and Follow System modes. Confirm text, selectors, semantic warning/error/success colors, and logs remain readable.
- Resize through 800 x 600, 1024 x 768, and 1280 x 800. Confirm page content and footer actions remain visible and no prior page widgets persist.
- Walk Back and Continue through Install Sorane, Update Sorane, and Restore. Confirm each has its own preparation and review, and destructive actions remain behind the installer's existing final confirmation.
- Use every Dry Run fixture. Confirm the scenario is named, the result states what happened and whether any device changed, and unknown outcomes retain recovery guidance.
- On a Windows machine with the Disc attached, owner acceptance should separately verify readiness and recovery safeguards. This change did not probe or write a physical device.

No unit or integration tests were added or run, per owner direction. GUI runtime capture and deterministic fixture journeys were used as manual visual and workflow checks.

## Packaging

Build PyInstaller artifacts on their target OS with the locked GUI and build dependencies. Keep the native-tool, payload, asset, and license allowlists. Platform packaging and physical install/restore acceptance remain separate owner-run checks.

## GUI repair runtime captures

The following are actual stable Windows runtime screenshots from the focused GUI repair. They show the persistent header/footer, constrained task column, fixture-driven journeys, and both themes. They do not represent physical Disc operations. The full manual walkthrough and source-level isolation review are in [manual-walkthrough.md](screenshots/gui-repair/manual-walkthrough.md).

- [Welcome, Light, 1280 × 800](screenshots/gui-repair/welcome-1280x800-light.png), [Welcome, Dark, 1280 × 800](screenshots/gui-repair/welcome-1280x800-dark.png), [Welcome, Light, 800 × 600](screenshots/gui-repair/welcome-800x600-light.png), [Welcome, Light, 1024 × 768](screenshots/gui-repair/welcome-1024x768-light.png)
- [Direct offline Dry Run startup](screenshots/gui-repair/direct-cli-dry-run-1280x800.png), [Dry Run scenarios, Light, 800 × 600](screenshots/gui-repair/dry-run-scenarios-800x600-light.png), [Dry Run scenarios, Dark, 1280 × 800](screenshots/gui-repair/dry-run-scenarios-1280x800-dark.png)
- [Action selection, Light, 1024 × 768](screenshots/gui-repair/install-action-1024x768-light.png), [Restore selection](screenshots/gui-repair/action-selection-restore-1024x768-light.png), [Preparation footer, 1280 × 800](screenshots/gui-repair/install-prepare-1280x800-light-footer.png), [Advanced Options, 800 × 600](screenshots/gui-repair/install-prepare-800x600-light-advanced-expanded.png)
- [Settings, Light](screenshots/gui-repair/settings-light.png), [Settings, Dark](screenshots/gui-repair/settings-dark.png), [Diagnostics, Light](screenshots/gui-repair/diagnostics-light.png), [Diagnostics, Dark](screenshots/gui-repair/diagnostics-dark.png), [Settings in simulation](screenshots/gui-repair/settings-simulation-light.png)
- [Installation progress with expanded details, Dark, 800 × 600](screenshots/gui-repair/install-progress-800x600-dark-details.png), [Firmware error with expanded details, Dark, 800 × 600](screenshots/gui-repair/firmware-error-800x600-dark-details.png), [Simulated recovery-required state, Dark](screenshots/gui-repair/simulated-recovery-required-1280x800-dark-details.png)
- [Install completion, Dark](screenshots/gui-repair/install-complete-1280x800-dark.png), [Update completion, Dark](screenshots/gui-repair/update-complete-1280x800-dark.png), [Restore completion, Dark](screenshots/gui-repair/restore-complete-1280x800-dark.png)
- [Clear Installer Data preparation](screenshots/gui-repair/clear-data-prepare-1280x800-light.png) and [review](screenshots/gui-repair/clear-data-review-1280x800-light.png); removal was not confirmed or executed.
