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

The PNG captures below come from the running ttkbootstrap and Textual applications in simulation-only sessions. The completed captures show the `install-success` fixture result; no physical device was accessed.

- [GUI dry-run selector](screenshots/desktop-dry-run.png)
- [GUI simulated completion](screenshots/desktop-dry-run-complete.png)
- [TUI dry-run selector](screenshots/terminal-dry-run.png)
- [TUI simulated completion](screenshots/terminal-dry-run-complete.png)

## Native packaging

Build PyInstaller artifacts on their target OS with the locked GUI, TUI, and build dependencies. Keep the native-tool, payload, asset and license allowlists. Platform package recipes retain native-runtime and integrity gates. Physical install/restore acceptance is a separate owner-run step.
