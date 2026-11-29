# Sorane Installer

The installer retains the existing Python workflow engine, CLI commands, verified firmware and backup checks, restore/recovery safeguards, and upstream diskOS attribution. The desktop app uses ttkbootstrap; the interactive terminal app uses Textual. Both call the same installer service.

## Launch

```powershell
uv sync --locked --extra gui --extra tui
uv run --locked --extra gui -- python -m diskos_installer gui
uv run --locked --extra tui -- python -m diskos_installer tui
```

Legacy wrappers and the `diskos-installer` package/CLI name remain for compatibility.

## Offline simulation

Install the locked environment once, then launch any of these without network, a Disc, USB, elevation, firmware files, or production-state access:

```powershell
uv run --locked --offline --no-sync -- python -m diskos_installer dry-run --scenario install-success
uv run --locked --offline --no-sync --extra gui -- python -m diskos_installer gui --dry-run
uv run --locked --offline --no-sync --extra tui -- python -m diskos_installer tui --dry-run
```

GUI and TUI `--dry-run` are simulation-only sessions: real-device navigation and operations are disabled for the session. The standalone CLI accepts `install-success`, `restore-success`, `disconnected`, `firmware-mismatch`, `corrupt-firmware`, `missing-tool`, `invalid-backup`, `disconnect-before-write`, `unknown-write-result`, and `cancelled`. Failure and recovery outcomes are fixture results, not command errors. Each reports `SIMULATION ONLY - OFFLINE - NO USB - NO NETWORK - NO REAL WRITES`.

## Runtime screenshots

These PNG captures come from the running ttkbootstrap and Textual interfaces. Readiness and operation outcomes are deterministic fixture data. Every simulation screen is clearly marked; no Disc or USB probe ran during capture.

Desktop GUI:

- First-run connection guide: [Dark](screenshots/desktop-connection-welcome-dark.png) · [Light](screenshots/desktop-connection-welcome-light.png)
- [Disconnected Device Overview](screenshots/desktop-device-overview.png)
- [Install Sorane](screenshots/desktop-install-workflow.png) · [Update Sorane](screenshots/desktop-update-workflow.png)
- [Backup & Restore](screenshots/desktop-backup-restore.png) · [Diagnostics](screenshots/desktop-diagnostics.png)
- Settings: [Light](screenshots/desktop-settings-light.png) · [Dark](screenshots/desktop-settings-dark.png)
- Dry-run selector: [Light](screenshots/desktop-dry-run-selector-light.png) · [Dark](screenshots/desktop-dry-run-selector-dark.png)
- [Installation progress](screenshots/desktop-install-progress.png) · [Install complete](screenshots/desktop-install-complete.png) · [Restore complete](screenshots/desktop-restore-complete.png)
- [Validation error](screenshots/desktop-validation-error.png) · [Recovery required](screenshots/desktop-recovery-required.png)

Keyboard-only TUI at 80×24:

- Dry-run selector: [Dark](screenshots/terminal-dry-run-dark.png) · [Light](screenshots/terminal-dry-run-light.png)
- [Installation progress](screenshots/terminal-install-progress.png) · [Install complete](screenshots/terminal-install-complete.png) · [Restore complete](screenshots/terminal-restore-complete.png)
- [Validation error](screenshots/terminal-validation-error.png) · [Recovery required](screenshots/terminal-recovery-required.png)

## Native packaging

Build PyInstaller artifacts on their target OS with the locked GUI, TUI, and build dependencies. Keep the native-tool, payload, asset and license allowlists. Platform package recipes retain native-runtime and integrity gates. Physical install/restore acceptance is a separate owner-run step.
