# Sorane Next

Sorane Next is the `next` branch of Sorane, built on [discfw](https://github.com/olegantonyan/discfw) (`ce6f6584ee057e477ce34f4bbea04bea9a279827`, stock FiiO Linux 4.4.94 kernel, `MAINLINE=0`, LVGL 9.6 `discui`, MPD backend).

**Owner decisions (2026-12-28):**
- GO approved following Wave 0 recommendations (conditional on safety gates before hardware flash / public release).
- **English first** for the initial build (i18n plumbing included; non-English packs, DSD, and Beam deferred).
- Target hardware baseline: **stock V2.73** (currently running latest diskOS).
- No dual boot required (`discfw-flasher restore-stock --zip ...` restores stock).

## Wave status

| Wave | Scope | Status |
|---|---|---|
| **0** | Research & GO/NO-GO decision | Done (`WAVE0-KEPUTUSAN.md`) |
| **1** | Repo migration, OTA off, rebrand, CI, V2.73 docs, `libfreeaptx` package scaffold | Done (Linux/CI `libfreeaptx` hash + `0003` patch pending) |
| **2** | `libsorane` contract, `ops`, `events`, `caps`, `soranectl`, Step 1 `core_types.h` split, fault tests | Host modules & unit tests passing; Linux/MIPS build pending |
| **3** | `dts_detect`, `store` (favorites/history/bookmarks), `m3u_export`, `ota_manifest` + `sorane-sign.py` (#75), `sorane-migrate.py` | Host modules & unit tests passing; DSD/Beam deferred |
| **4** | `membudget` (`HighAtomic`), `sorane-bench.py`, `HARDENING-PLAN.md`, `discui` OOM/leak fixes | Tooling & audit complete; soak/device tests pending |
| **5** | Backend acceptance on owner's V2.73 Disc | Pending (`DISKOS-TO-NEXT-TEST-PLAYBOOK.md` ready) |
| **6** | `theme.c` (Open Sky light/dark + round-screen safe-area), `OPENSKY-LVGL96-SPEC.md` | In progress |
| **7** | `i18n` English-first plumbing, future themes/DSD/Beam | In progress (plumbing only) |
| **8** | Offline signing key (#75), codec licensing finalized, public release | Pending owner gates |

> No firmware image has been built yet and no device flash has been performed from this branch.

## Documentation index

### Sorane Next docs
- [`AGENTS.md`](../AGENTS.md) — contributor, safety, build, and licensing rules for `next`.
- [`docs/V273-NOTES.md`](docs/V273-NOTES.md) — exact V2.73 / V2.57 / Recovery 18 / blob hashes from `stock.rs`, V2.73 risks, and required post-install device checks.
- [`docs/MIGRATION-AND-RESTORE.md`](docs/MIGRATION-AND-RESTORE.md) — Wave 0 §8 gates, pre-switch backup, offline ZIP verification, mask-ROM restore procedure, power-cut warning, and Go/No-Go tables.
- [`docs/DISKOS-TO-NEXT-TEST-PLAYBOOK.md`](docs/DISKOS-TO-NEXT-TEST-PLAYBOOK.md) — step-by-step Indonesian hardware test guide for a Disc on stock V2.73 + latest diskOS.
- [`docs/LEGACY-ARCHIVE.md`](docs/LEGACY-ARCHIVE.md) — `legacy/diskos` & archive tags, PR #74 static findings, #65 storyboard, root `ui/mq_ui` warning, and issue reclassification table.
- [`docs/OTA-REBRAND-SECURITY.md`](docs/OTA-REBRAND-SECURITY.md) — OTA disablement, `wihlarkop/sorane` redirection, `net.mpd=0`, gated `ssh-import`, `battery.temp_max` units.
- [`docs/CODEC-LICENSE-MIGRATION.md`](docs/CODEC-LICENSE-MIGRATION.md) — `libopenaptx` → `libfreeaptx` (LGPL-2.1) migration plan & license inventory.
- [`docs/LIBSORANE-STEP1-PLAN.md`](docs/LIBSORANE-STEP1-PLAN.md) — Step 1–2 extraction plan (`src/discui/` → `libsorane`), coupling audit, watchdog hazard.
- [`docs/SORANECTL-SPEC.md`](docs/SORANECTL-SPEC.md) — headless CLI protocol (`hello`, never `hello ui`), exit codes, JSON schema.
- [`docs/DTS-SAFETY-AUDIT.md`](docs/DTS-SAFETY-AUDIT.md) — DTS-CD-in-WAV full-scale noise hazard, `1efa0e9` filter fix check, safe verification protocol.
- [`docs/DSD-AND-GAIN-PLAN.md`](docs/DSD-AND-GAIN-PLAN.md) — DSD-to-PCM, DoP safety gates, and high/low gain investigation plan.
- [`docs/SIGNING-AND-OTA.md`](docs/SIGNING-AND-OTA.md) — Ed25519 canonical signing spec (#75), `src/ota/ota` & `flasher-app` plans, key management.
- [`docs/DATA-MIGRATION-TOOL.md`](docs/DATA-MIGRATION-TOOL.md) — `tools/sorane-migrate.py` guide (legacy playlists, favorites, EQ notes).
- [`docs/HARDENING-PLAN.md`](docs/HARDENING-PLAN.md) — line-numbered `mpdc.c` / `pager.c` / `cover.c` OOM & leak audit and Wave 4 soak matrix.
- [`docs/OPENSKY-LVGL96-SPEC.md`](docs/OPENSKY-LVGL96-SPEC.md) — mapping all 16 `discui` screens to Open Sky tokens on LVGL 9.6.

### Tools
- [`tools/sorane-sign.py`](../tools/sorane-sign.py) — OpenSSL Ed25519 keygen / sign / verify helper (#75).
- [`tools/sorane-migrate.py`](../tools/sorane-migrate.py) — diskOS/stock playlist & favorites migrator (dry-run default).
- [`tools/sorane-bench.py`](../tools/sorane-bench.py) — synthetic 1k–60k library generator, `/proc` telemetry parser, read-only device probe snippet.

### Upstream `discfw` docs (retained intact)
- [`docs/DEVELOPMENT.md`](../docs/DEVELOPMENT.md) — Buildroot layout, flash partitions, architecture, and host tests.
- [`docs/HARDWARE.md`](../docs/HARDWARE.md) — SoC, chips, buses, NAND layout, and mask-ROM mode.
- [`docs/STOCK_KERNEL.md`](../docs/STOCK_KERNEL.md) — stock kernel behavior, workarounds, and FiiO recovery blobs.
- [`docs/USAGE.md`](../docs/USAGE.md) — upstream `discui` controls, settings, EQ, modes, and SSH/MPD usage.
- [`flasher-app/README.md`](../flasher-app/README.md) — `discfw-flasher` GUI/CLI and mask-ROM writer.

## Layout convention

To keep upstream `discfw` merges straightforward, Sorane-only documentation, specs, and design assets live under `sorane/`. Changes to upstream source files (`src/`, `package/`, `configs/`, `board/`, `flasher-app/`) are kept small and focused.
