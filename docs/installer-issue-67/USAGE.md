# Sorane Installer (issue #67)

Sorane Installer retains the verified diskOS install, stock restore, backup, and
recovery workflows. GUI and TUI use the same service workflows and Reporter
events. Offline simulation uses deterministic fixtures and never calls production
adapters.

## Setup and launch

Requires Python 3.10 or newer, uv, and the OS Tk package for the GUI.

```sh
uv sync --locked --extra gui --extra tui
uv run --locked --extra gui -- python -m diskos_installer
uv run --locked --extra tui -- python -m diskos_installer tui
```

The existing `./install.sh` and `./diskos-installer` source wrappers use uv.
The non-interactive CLI remains available as
`uv run --locked -- python -m diskos_installer --help`.

## Fully offline dry-run

Install the locked environment once. Then run with uv offline and syncing disabled:

```sh
uv run --locked --offline --no-sync -- python -m diskos_installer dry-run --scenario install-success
```

Choose any deterministic fixture with `--scenario`:

| Scenario | Expected outcome |
| --- | --- |
| `install-success`, `restore-success` | Validation, backup, simulated write, and verification complete |
| `disconnected`, `disconnect-before-write` | Refusal before a simulated write |
| `firmware-mismatch`, `corrupt-firmware`, `missing-tool`, `invalid-backup` | Deterministic validation or preflight failure |
| `unknown-write-result` | Recovery-required state; no success claim |
| `cancelled` | Cancellation before a simulated write |

Every run reports **SIMULATION ONLY - OFFLINE - NO USB - NO NETWORK - NO REAL
WRITES**. Simulation needs no Disc, firmware files, USB access, network,
elevated privileges, or persistent user state. The current simulation engine
writes no files and creates no temporary workspace.

## Packaging and verification

Build PyInstaller artifacts natively on each target operating system using the
locked GUI, TUI, and build dependencies. Do not cross-compile. Keep the existing
explicit native-tool, payload, asset, and license allowlists. Windows and macOS
release recipes retain their native-runtime and integrity gates; those
platform-specific packages must update their authenticated dependency inputs
when the frontend stack changes. Physical Disc install and restore acceptance is
a separate owner-run step.

Rendered mockup screenshots are in screenshots/. They are captured from the approved SVG design references and do not claim native GUI runtime acceptance.
