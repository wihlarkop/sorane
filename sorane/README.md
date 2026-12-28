# Sorane Next

Sorane Next is the `next` branch of Sorane, built on [discfw](https://github.com/olegantonyan/discfw) (`ce6f6584ee057e477ce34f4bbea04bea9a279827`, stock FiiO Linux 4.4.94 kernel, `MAINLINE=0`, LVGL 9.6 `discui`, MPD backend).

**Owner decisions (2026-12-28):**
- GO approved following Wave 0 recommendations (conditional on safety gates before hardware flash / public release).
- **English first** for the initial build (i18n plumbing later; DSD and Beam deferred).
- Target hardware baseline: **stock V2.73** (currently running latest diskOS).
- No dual boot required (`discfw-flasher restore-stock --zip ...` restores stock).

## Current status (Wave 1 / Wave 2)

| Area | Status |
|---|---|
| Repo & docs foundation (`AGENTS.md`, `sorane/docs/*`) | In progress (this batch) |
| CI workflows (`.github/workflows/build.yml`, `test.yml`) | Adapted for private repo `wihlarkop/sorane` (manual heavy builds, cron disabled, guarded releases) |
| OTA disable & repo rebrand | Parallel Wave 1 workstream (verify before first device install) |
| Codec licensing (`libopenaptx` vs `libfreeaptx` / `fdk-aac`) | Pending before public release |
| First CI firmware build & host tests | Pending (no image built yet) |
| Device baseline flash & testing (V2.73) | **Blocked** on Wave 0 §8 gates + explicit owner approval |
| `libsorane` + `soranectl` core (Wave 2) | Planning / parallel workstream |

> No firmware image has been built yet and no device flash has been performed from this branch.

## Documentation index

### Sorane Next docs
- [`AGENTS.md`](../AGENTS.md) — contributor, safety, build, and licensing rules for `next`.
- [`docs/V273-NOTES.md`](docs/V273-NOTES.md) — exact V2.73 / V2.57 / Recovery 18 / blob hashes from `stock.rs`, V2.73 risks, and required post-install device checks.
- [`docs/MIGRATION-AND-RESTORE.md`](docs/MIGRATION-AND-RESTORE.md) — Wave 0 §8 gates, pre-switch backup, offline ZIP verification, mask-ROM restore procedure, power-cut warning, and Go/No-Go tables.
- [`docs/LEGACY-ARCHIVE.md`](docs/LEGACY-ARCHIVE.md) — `legacy/diskos` & archive tags, PR #74 static findings, #65 storyboard, root `ui/mq_ui` warning, and issue reclassification table.

### Upstream `discfw` docs (retained intact)
- [`docs/DEVELOPMENT.md`](../docs/DEVELOPMENT.md) — Buildroot layout, flash partitions, architecture, and host tests.
- [`docs/HARDWARE.md`](../docs/HARDWARE.md) — SoC, chips, buses, NAND layout, and mask-ROM mode.
- [`docs/STOCK_KERNEL.md`](../docs/STOCK_KERNEL.md) — stock kernel behavior, workarounds, and FiiO recovery blobs.
- [`docs/USAGE.md`](../docs/USAGE.md) — upstream `discui` controls, settings, EQ, modes, and SSH/MPD usage.
- [`flasher-app/README.md`](../flasher-app/README.md) — `discfw-flasher` GUI/CLI and mask-ROM writer.

### Background research (external archive)
Wave 0 audit reports live outside this repository under `C:\Users\Edo\Project\sorane-research\reports\` (`WAVE0-KEPUTUSAN.md`, `A-system-safety.md`, `E-catalog-repo.md`).

## Layout convention

To keep upstream `discfw` merges straightforward, Sorane-only documentation, specs, and design assets live under `sorane/`. Changes to upstream source files (`src/`, `package/`, `configs/`, `board/`, `flasher-app/`) are kept small and focused.
