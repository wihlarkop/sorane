# Sorane Installer — issue #67 design proposal

**Status:** Approval gate; audit and mockups only. No installer, build, or on-device code changed.
**Source:** `main` at `5c6fe53` (`docs: establish Sorane README and proposed release milestones (#66)`).
**Worktree:** `C:\Users\Edo\Project\sorane-installer-issue-67`, branch `issue-67-installer`.

## Intent, scope, and safety boundaries

Modernize the host installer around the existing Python installer engine. The desktop GUI remains primary, using ttkbootstrap; Textual supplies an alternate interactive terminal UI. The existing non-interactive CLI remains stable for scripts and headless recovery. GUI, TUI, and CLI must call the same application workflow. Do not edit device UI, firmware payloads, installer flashing internals in the design phase, or release tooling behavior before approval.

Dry-run is a first-class simulation of user workflows, not device verification. It must run offline and unprivileged with deterministic fixture scenarios. A simulation run must never enumerate/open USB, invoke flash/driver tools, invoke elevation, access the network, touch user state/cache/backups, or write outside a dedicated temporary sandbox. Label every view and report `SIMULATION — NO DEVICE WRITES`; simulated outcomes never become detected hardware facts.

## Audit findings

- `diskos_installer/service.py` is already the shared workflow owner (`do_install`, `do_restore`, `do_remove`) and sequences prepare, firmware/image checks, backup staging, explicit confirmation, flash and state settlement. `__main__.py` routes argparse commands to those workflows; no-subcommand launches the GUI. Existing CLI surface includes `doctor`, `setup-driver`, `install`, `restore-stock`, and `remove`, with safety confirmations and recovery behavior. Preserve syntax, exit codes, and automation semantics.
- `reporter.py` is an existing front-end seam: CLIReporter renders to the terminal; QueueReporter emits events for the GUI worker and GUI-thread queue drain. Reuse this contract where adequate; evolve event schema only with compatibility review.
- `gui.py` is a large stateful Tk/ttk application with worker threads, queue events, readiness checks, firmware selection/download, install/restore, progress, confirmation, cancellation and error/recovery screens. `gui_theme.py` and `assets/` hold existing Sorane branding and layout tokens. ttkbootstrap should modernize styling without discarding the current tested flows wholesale.
- `state.py` owns per-user persistent state and crash-durable stock backup generations, manifests, checksums, atomic promotion and recovery. `flasher.py`, `flash_child.py`, `windows_usb.py`, `platform_probe.py`, `bundle.py`, `firmware_catalogue.py`, `firmware_download.py`, `firmware_local.py`, `imagebuild.py`, `basegate.py` and `readiness.py` contain host/device effects and safety gates. Keep their validation/refusal semantics intact.
- There is no `--dry-run`/simulation implementation under `diskos_installer/`. Existing test fixtures simulate some failures in narrow tests, but do not provide an end-to-end offline installer mode.
- `requirements.txt` pins the four current runtime packages: pyusb 1.3.1, pycryptodome 3.23.0, certifi 2026.2.25 and platformdirs 4.2.2. The PyInstaller spec explicitly packages resources, assets, license notices and native tools; Windows emits GUI and CLI executables, macOS emits an app bundle, and Linux emits a console executable. Build and dependency changes must preserve those explicit allowlists and notices.
- Existing tests include firmware catalogue/download/local resolution, image building and validation, state/flash lifecycle, GUI entry/readiness/theme/firmware/OTA, Windows USB/driver/flash, macOS build/runtime and packaging. Preserve them; add focused existing-test smoke runs to feature batches and broader coverage in stabilization.
- Host requirements currently document Python 3.8+, Windows 10/11 x64, macOS (Apple Silicon and Intel packaging paths), and Linux source use. Existing packaging targets are host-native PyInstaller builds, not cross-compilation.

## Proposed architecture

Use an incremental modular split, retaining `diskos_installer` imports and CLI entry points while introducing small seams where real effects currently enter the shared service. Avoid a rewrite and avoid making every module an interface.

```text
pyproject.toml                 # package metadata, supported Python, extras/groups
uv.lock                        # universal resolved lock
 diskos_installer/
   __main__.py                  # CLI compatibility + mode selection only
   cli.py                       # existing parser/command bindings (move in a later slice)
   application/
     workflows.py               # install/restore/remove orchestration; transition ownership
     events.py                  # typed progress, status, warning, failure, recovery events
     ports.py                   # only needed boundary protocols/callback contracts
   adapters/
     production/                # existing state, firmware, USB, build and flash calls
     simulation/                # fixture-backed in-memory effects; filesystem jail
   gui/                         # ttkbootstrap widgets/adapters; main-thread event rendering
   tui/                         # Textual screens/key bindings; same workflow/events
   ...                          # existing modules retained until safely migrated
 tests/
   fixtures/installer_scenarios/ # deterministic firmware/device/outcome fixtures
 docs/installer-issue-67/       # approved design, rendered mockups, QA scenarios
```

The initial implementation should likely leave `service.py` as the workflow owner and introduce injectable collaborators at its boundaries before moving code into `application/`. Proposed transition model: `idle → preflight → firmware-validated → image-built → backup-staged → awaiting-confirmation → writing → verifying → complete`; fail/cancel before writes settles as `failed`/`cancelled`; any uncertain writer outcome transitions to `recovery-required`, never to success. Keep transitions explicit in the owner workflow and publish immutable semantic events to frontends. Inject a `RunContext`/dependency set selected once at entry: production ports for actual operations, simulation ports for offline scenarios. Do not let UI code select individual fake methods or silently fall back from simulation into production.

Simulation adapters implement the same narrow operation boundaries but use only fixture values and a per-run temporary root. Inject a deterministic clock, canned progress sequence, `Scenario` identifier and cancellation token. Make hardware/network/process boundaries fail-fast in simulation (including USB enumeration/open, HTTP, subprocess, driver/elevation, real state/cache roots and real flash). Use an allowlisted temporary filesystem port for simulated output; verify writes resolve under the run sandbox. Dispose it on exit unless an explicit user-selected simulation report export is supported. Keep firmware validation logic shared for fixture bytes/metadata; use malformed/missing fixture variants to exercise refusals. Simulation success means only “workflow simulation completed.”

## Folder migration sequence

1. Add packaging metadata and lock from the current exact pins; preserve requirements export/wrapper only if needed by release builders. No mass upgrades.
2. Add workflow/event contracts and production/simulation context injection around `service.py`; keep public service functions and parser behavior as compatibility facades.
3. Add deterministic simulation scenario CLI entry without device reads; prove fail-fast isolation before exposing UI controls.
4. Implement GUI as a presentation adapter using existing design assets and event model; migrate one workflow at a time.
5. Add Textual presentation over the same services/events; keep the TUI an optional dependency and do not introduce a second installer engine.
6. Consolidate module locations only after behavior is covered and stable; keep thin import/CLI wrappers for compatibility.
7. Update native packaging, license notices, release docs and stabilization coverage after the workflow and both frontends work.

## Dependencies and Python recommendation

- Recommend **Python >=3.10** for the new shared source workflow. Current ttkbootstrap requires Python >=3.10; Textual requires >=3.9. This intentionally raises the current documented 3.8 source baseline. Before implementation, verify each packaged host's bundled Python and PyInstaller combination and establish whether 3.10 or a newer common baseline best fits the existing platform build matrix. Do not change device runtime requirements.
- Keep current four pinned runtime dependencies at first. Add ttkbootstrap in a `gui` extra and Textual in a `tui` extra so headless CLI users do not import/install frontend stacks unnecessarily. Add Pillow transitively for ttkbootstrap; pin resolved versions through `uv.lock`. Keep pytest and any packaging/lint tools in development groups; preserve all current supported workflows before pruning old requirements inputs.
- Adopt `pyproject.toml` plus committed `uv.lock` as dependency authority. Prefer `uv sync --locked` / `uv run --locked` and named extras/groups for CLI, GUI, TUI and packaging; ensure a headless install does not pull tkinter (stdlib/system Tcl/Tk remains a platform prerequisite for GUI). Avoid floating resolution during CI/package builds.
- Lock all extras together and verify cross-platform markers/wheels on Windows, macOS arm64/x86_64 and Linux. Existing pinned license texts and `NOTICE.md` need reconciliation for ttkbootstrap, Textual and Pillow; preserve GPL-3.0-or-later project licensing and third-party source/notice obligations.

## Cross-platform package and test strategy

- Build PyInstaller outputs on each target OS/architecture. Keep current Windows GUI+CLI artifacts, macOS app/console command compatibility, and Linux console source distribution behavior unless the approved design explicitly changes them. No cross-compiled bundles.
- GUI builds need Tk/Tcl and ttkbootstrap assets; headless CLI and TUI builds must remain usable where Tk is absent. TUI packaging must retain terminal/color capability fallbacks. Verify macOS universal/native architectures only where existing packaging inputs support them.
- Preserve native USB binaries, firmware assets, clean-source checks, Windows driver helper boundaries, explicit PyInstaller `datas`/`binaries` lists, license sidecars, and upstream GPL attribution. Keep bundled user firmware/rootfs out of releases.
- During feature work: smoke existing parser/service/GUI entry tests plus the changed workflow; dry-run isolation checks and safety gate regressions happen early. At stabilization: add focused unit/integration coverage for states/events, all deterministic scenarios, no-write/no-network/no-USB/no-subprocess isolation, GUI main-thread event handling and Textual keyboard/navigation flows. Package and launch each OS artifact on its native host; report unavailable host checks as NOT RUN. Do not set a coverage percentage.

## Offline scenario matrix

| Scenario | Expected terminal workflow and evidence |
|---|---|
| install success | fixture validates, build/backup steps report progress, simulated write/verify phases complete, outcome explicitly marked simulated |
| restore success | valid backup manifest/hash and matching firmware fixture accepted, simulated restore finishes, no production state touched |
| no device | simulated disconnected status shown; no real enumeration attempted; workflow refuses install before simulated write |
| model/version mismatch | same base gate refusal and error code/message category as production; no write phase |
| missing/corrupt firmware/hash | validation failure, actionable next step, no image/write phase |
| missing native tool/driver | simulated preflight failure without launching tools or admin path |
| invalid backup | manifest/path/hash refusal; prior committed backup fixture preserved |
| pre-write disconnect | cancelled/failed before write, backup remains valid, state transition explicit |
| disconnect after potential write / timeout | `recovery-required` and unknown outcome, no success claim, recovery guidance preserved |
| safe cancellation | cancellation at allowed checkpoints; once write may have started, explain safe-stop limits and preserve recovery state |

At startup, simulation should assert its adapter profile is complete and production effects are unreachable. Negative tests should patch/spy USB, sockets/HTTP, subprocess, elevation, `flasher`, real state/cache roots and filesystem writes; any attempted call fails the run. These checks complement, not replace, actual install/restore acceptance on hardware.

## Mockups

'Rendered approval package:

- [`mockups.svg`](mockups.svg) — ten dark desktop screens: live-device overview, disconnected state, install/update, backup/restore, diagnostics, settings, progress, completion, recovery-required, and simulation scenario selection.
- [`mockups-light.svg`](mockups-light.svg) — light-theme overview and settings showing Light, Dark and Follow System.
- [`mockups-tui.svg`](mockups-tui.svg) — Textual wide and narrow terminal screens for live-device overview, offline scenario selection, progress and recovery-required.

The overviews distinguish a mask-ROM device from reported installed software; mask-ROM does not report the active UI version. Firmware and host facts use illustrative values. Light, Dark and Follow System share the same structure and accent/status language. Real-device pages use persistent `REAL DEVICE` labels; simulation pages keep `SIMULATION · OFFLINE · NO USB · NO NETWORK · NO REAL WRITES` visible, with deterministic scenario selection. The mockups are approval artifacts and do not imply implementation or physical acceptance. Keep existing assets/upstream attributions in future production UI; all new layout/icon art must be original or correctly licensed.'

## Staged roadmap

1. **Approval:** owner reviews architecture, Python floor, interface/navigation and mockups.
2. **Foundation:** uv metadata/lock and compatibility wrappers; keep existing source install and CLI commands viable.
3. **Shared workflow/simulation:** inject production vs simulation once, define transitions/events, expose non-interactive dry-run, deterministic fixture scenarios, prove effect isolation.
4. **Desktop:** ttkbootstrap GUI for dashboard, install/update, backup/restore/recovery, diagnostics, settings; keyboard/accessibility, worker-safe updates, clear confirmations and simulation banner.
5. **TUI:** Textual alternative with narrow terminal behavior and keyboard navigation; reuse workflows and events, no duplicate business rules.
6. **Packaging/docs:** native bundles, license inventory/upstream credit, platform setup and safety/recovery documentation.
7. **Stabilization:** comprehensive focused unit/integration regressions, regression suite, offline checks and host-native package smoke; manual owner-approved physical install/restore separately recorded before release.

## Approval requested

Review the proposed incremental workflow seam, `Python >=3.10` source minimum, optional GUI/TUI dependencies, simulation isolation contract, folder map and visual direction. No product implementation is authorized until architecture and mockups are approved.
