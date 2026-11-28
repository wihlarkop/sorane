# Installer architecture and migration record

## Current architecture

`diskos_installer.service` remains the shared workflow owner for install, restore, and removal. The non-interactive CLI in `__main__.py` keeps its existing command names and exit behavior. GUI and TUI are presentation adapters that submit operations to the same service and consume reporter events. The deterministic simulator lives separately under `application/simulation.py` and imports no production device, firmware, network, or state adapter.

Production boundaries remain in the existing modules: `flasher.py`, `flash_child.py`, `windows_usb.py`, `platform_probe.py`, `readiness.py`, `state.py`, `firmware_*`, `imagebuild.py`, and `basegate.py`. Their validation, base-version gates, explicit confirmation, backup integrity/atomic promotion, restore checks, and unknown-write recovery behavior remain authoritative.

## Project layout

- `application/`: fixture-only simulation workflow.
- `diskos_installer/`: compatibility package containing the shared installer service, CLI, GUI, TUI, device/firmware adapters, and existing image assets.
- `build/`: native packaging recipes and integrity gates.
- `docs/installer/design/approved/`: owner-approved GUI/TUI SVG design references.
- `docs/installer/screenshots/`: runtime captures from the application.
- `licenses/python/<distribution>/<version>/`: pinned Python dependency notices; exact duplicate upstream texts are kept once under `licenses/python/shared/` and indexed in `licenses/README.md`.

Legacy package names and documented recovery paths remain supported. No device UI, firmware payload, protocol, or internal package path is renamed.

## Dependencies and compatibility

Python 3.10+ is the shared baseline. `pyproject.toml` and `uv.lock` are authoritative; ttkbootstrap and Textual are optional `gui` and `tui` extras. Existing pyusb, pycryptodome, certifi, and platformdirs dependencies and the native PyInstaller packaging gates are retained. `uv sync --locked` and `uv run --locked` use the committed resolution.

## Dry-run isolation

The fixture engine is deterministic and adapter-free. Standalone `dry-run` bypasses the device run lock and calls only the simulator. GUI/TUI `--dry-run` start locked simulation-only sessions with production actions disabled. They do not run USB discovery/readiness, inspect backup or firmware state, acquire a run lock, elevate, use the network, or write user state. A known-unknown simulated writer result stays in recovery-required status and never becomes a real device fact.

## License handling

Project GPL licensing, every bundled Python license and attribution, and upstream firmware/tool attributions are retained. Only byte-identical duplicate Python package license texts are consolidated; the index names every distribution that relies on the shared copy. Other native package and device-related notices remain in their existing locations.

## Verification and acceptance

The Draft PR records source compilation, locked/offline resolution, and deterministic dry-run smoke runs. Full unit/integration coverage remains for stabilization. Native packaging was not run because this Windows checkout lacks the Windows vendor inputs; the packaged build must run with native per-platform inputs. The captures document UI runtime only. No physical Disc was accessed, and Windows/macOS native package acceptance remains owner QA.
