# Sorane Next — Release Checklist & Wave Completion Matrix

Branch: `next` (baseline `discfw` commit `ce6f658`, stock FiiO Linux 4.4.94 kernel, `MAINLINE=0`, LVGL 9.6 `discui`, MPD backend).
Target hardware baseline: **Snowsky Disc on stock V2.73** (currently running latest diskOS).

> [!NOTE]
> **Status honesty:** No firmware image has been built from `next`, no Linux/CI Buildroot or host-test run has completed yet, and **no device flash has been performed**.

---

## 1. Wave 0–8 Completion Matrix

Columns strictly separate verified local source/host-test state from remaining Linux/CI, V2.73 hardware, and owner decision/key gates.

| Wave | Scope | Done in code / host tests | Needs Linux / CI | Needs V2.73 hardware | Needs owner decision / key |
|---|---|---|---|---|---|
| **0** | Research & GO/NO-GO | GO recommendations, V2.73/V2.57/Recovery 18 hash inventory, safety & architecture specs consolidated under [`sorane/docs/`](.) | — | — | Conditional GO approved (2026-12-28); English-first; no dual boot |
| **1** | Repo migration, OTA off, rebrand, CI, V2.73 docs, `libfreeaptx` scaffold | `BR2_PACKAGE_DISCFW_OTA` disabled; `BR2_DISCFW_REPO="wihlarkop/sorane"` in `configs/disc_defconfig` & `Config.in`; `net.mpd="0"`; `ssh-import` gated behind `allow-sd-import`; CI adapted for private repo (no unguarded `push` to `master`); `package/libfreeaptx/` scaffold created; `V273-NOTES.md`, `MIGRATION-AND-RESTORE.md`, `CODEC-LICENSE-MIGRATION.md`, `OTA-REBRAND-SECURITY.md` written | Fetch `libfreeaptx-0.1.1.tar.gz`, verify & populate `package/libfreeaptx/libfreeaptx.hash`, inspect `bluez-alsa` 4.3.1 `configure.ac`, write `patches/buildroot/0003-package-bluez-alsa-freeaptx.patch`; run first Buildroot build + `check-abi.sh` + `packages.tsv` license audit | Confirm offline V2.73 ZIP hash & `discfw-flasher probe` detects V2.73 `mtd1` + Recovery 18 `mtd3`/`mtd4` | Confirm `battery.temp_max` default (currently `"0"`); decide Option A (`libfreeaptx`) vs Option B/C; review remaining `olegantonyan` URLs in `README.md` / `flasher-app` packaging |
| **2** | `libsorane` contract, `ops`, `events`, `caps`, `soranectl`, Step 1 `core_types.h` split, fault tests | Pure C11, zero-`lvgl.h` modules under `src/sorane/` (`ops.c`, `events.c`, `caps.c`, `result.c`, `include/sorane/*`); `src/soranectl/main.c` (`hello` only, `is_forbidden_hello_ui()` guard); Step 1 `core_types.h` split (`baf615e`); `test/test_sorane_faults.py`; `src/sorane/Makefile` & C unit tests | Cross-compile `libsorane` & `soranectl` for MIPS target; run `src/sorane` host unit tests & `.github/workflows/test.yml` (`unit-shell`, `ui`, `crawl`, `monkey`, `flasher`) | Verify `soranectl status/doctor/watch/caps` against live `discsys` on V2.73 (confirm no watchdog hijack) | — |
| **3** | `dts_detect`, `store`, `m3u_export`, `ota_manifest` + `sorane-sign.py` (#75), `sorane-migrate.py` | `src/sorane/dts_detect.{h,c}`, `store.c`, `m3u_export.c`, `ota_manifest.c` + unit tests; `tools/sorane-sign.py` (OpenSSL Ed25519); `tools/sorane-migrate.py` (dry-run default); `DTS-SAFETY-AUDIT.md`, `DSD-AND-GAIN-PLAN.md`, `SIGNING-AND-OTA.md`, `DATA-MIGRATION-TOOL.md` | Run C unit tests + Python tests on Linux/CI; wire `sorane-ota-verify` helper & `ed25519-dalek` in `flasher-app` before re-enabling OTA; integrate `dts_detect` pre-flight check into playback path | Safe DTS-in-WAV check (**no earphones!**); verify `1efa0e9` DAC filter mapping & `dre` behavior; test migration output on SD card | DSD/DoP & high/low gain deferred; approve #75 key policy |
| **4** | `membudget` (`HighAtomic`), `sorane-bench.py`, `HARDENING-PLAN.md`, `discui` OOM/leak audit | `src/sorane/membudget.c` + `test_membudget.c`; `tools/sorane-bench.py`; full line-numbered audit of `mpdc.c`, `pager.c`, `cover.c` in [`HARDENING-PLAN.md`](HARDENING-PLAN.md) | Implement code fixes for `mpdc.c` (unchecked `realloc`/`strdup`, `mpdc_playlists()` leak, async playlist load vs ~20 s watchdog), `pager.c` (bounded LRU eviction, `strdup` check), `cover.c` (streaming row-by-row PNG + `membudget` gate); run soak/fault harness in CI | Run Wave 4 soak matrix (S1–S8), card-pull (C1–C5), BT-drop (B1–B5), `SIGSTOP`/watchdog (P2), capture `/proc/meminfo` & `/proc/pagetypeinfo` (`HighAtomic`) baselines | — |
| **5** | Backend acceptance on owner's V2.73 Disc | [`DISKOS-TO-NEXT-TEST-PLAYBOOK.md`](DISKOS-TO-NEXT-TEST-PLAYBOOK.md) & [`V273-NOTES.md`](V273-NOTES.md) checklist ready | First CI image + SHA-256 + `flasher-check` validation | Full V2.73 acceptance: boot/dmesg/blobs, 3.5/4.4 mm audio, 6 DAC filters, gapless/rates, S/PDIF, USB DAC, BT codecs, Wi-Fi/SSH/mDNS, OTA-off check, battery drain baseline (#63), charge limit/temp, SD RO/unmount, clean reboot | Pre-switch backup & playlist export; explicit written authorization before first flash |
| **6** | `theme.c` (Open Sky light/dark + round-screen safe-area), `OPENSKY-LVGL96-SPEC.md` | `src/sorane/theme.c` + `test_theme.c` (tokens, WCAG ≥ 4.5:1 contrast, `sor_rect_in_round_screen()` incl. PR #74 regression); [`OPENSKY-LVGL96-SPEC.md`](OPENSKY-LVGL96-SPEC.md) covering all 16 `discui` screens | Wire `theme.c` into LVGL 9.6 `src/discui/*` while keeping `discfw-dark` selectable; verify UI tests/screenshots on CI | Visual, touch-target (≥ 44 px), safe-area, and FPS/motion review on physical `360×360` round panel | Visual sign-off per screen / batch |
| **7** | `i18n` English-first plumbing, future themes/DSD/Beam | English-first scope locked (2026-12-28) | Add `i18n` plumbing (string table / lookup) in `discui` / `libsorane` without non-English packs | Smoke-test English copy & CJK/TinyTTF metadata fallback on device | Defer non-English packs, DSD, and Beam past v1 |
| **8** | Offline signing key (#75), codec licensing finalized, public release | Threat model, canonical payload spec, rotation/revocation plan in [`SIGNING-AND-OTA.md`](SIGNING-AND-OTA.md); license inventory in [`CODEC-LICENSE-MIGRATION.md`](CODEC-LICENSE-MIGRATION.md) | Disable `/run/ota.url` HTTP override in release builds; wire `ota.txt` Ed25519 verification in `src/ota/ota` & `flasher-app` (`ed25519-dalek`); cross-language test vector (C/Python/sh/Rust); publish corresponding source for GPL/LGPL packages | End-to-end negative OTA tests (unsigned, bad sig, wrong `keyid`, `-dirty`, downgrade `seq`, corrupt image); power-cut test or immutable boot-stub mitigation | Generate offline Ed25519 primary + backup keys (#75); legal review of `fdk-aac` & `spl.bin` DDR block; explicit authorization for public release & setting `vars.ENABLE_RELEASE` |

---

## 2. Remaining Blockers by Milestone

### (a) Before First CI Build

- [ ] **Populate `package/libfreeaptx/libfreeaptx.hash`** — currently contains `TODO` placeholders (verified as `WARN` by `tools/sorane-verify-repo.py`). Download `libfreeaptx-0.1.1.tar.gz` on Linux/WSL2/CI and fill in verified SHA-256 values for tarball and `COPYING`.
- [ ] **Inspect Buildroot 2026.02.3 `bluez-alsa` 4.3.1 & finalize codec choice** — verify the exact `libfreeaptx` configure flag (`--with-libfreeaptx` vs A2 compat shim) and add `patches/buildroot/0003-package-bluez-alsa-freeaptx.patch` (plus `source` in `Config.in` and toggle in `configs/disc_defconfig`), or temporarily take Option B (disable `libopenaptx` and drop `-c aptx -c aptx-hd` in `S35radio`).
- [ ] **Trigger `.github/workflows/test.yml` & `.github/workflows/build.yml`** (manual `workflow_dispatch` on `next`, `MAINLINE=0`, `build_flasher=false`, `publish_nightly=false` to conserve Actions minutes) and confirm:
  - `libsorane`, `soranectl`, and `discui` build cleanly for MIPS (`check-abi.sh` passes FP64/NaN2008).
  - `flasher-check` (`cargo build --release --locked -p discfw-flasher --no-default-features`) and `flasher-app` tests pass.
  - `output/target/usr/share/discfw/packages.tsv` confirms expected packages/licenses and absence of `libopenaptx.so` if Option A/B is active.
  - Artifact SHA-256 is recorded.
- [ ] **Verify repo invariants clean** — run `python tools/sorane-verify-repo.py` (expect exit 0; only `libfreeaptx.hash` TODO warning expected before Linux verification).

### (b) Before First V2.73 Device Install

- [ ] **Milestone (a) complete** — passing CI build, passing host tests, recorded squashfs SHA-256.
- [ ] **OTA confirmed off & repo repointed** — `BR2_PACKAGE_DISCFW_OTA` unselected in `configs/disc_defconfig` and omitted from built image (`ota`, `S99ota`, `ota.conf` absent).
- [ ] **Offline V2.73 stock ZIP verified** — download/locate `SNOWSKY_DISC_update_20261216_v273.zip` and verify exact SHA-256 `ea48a14a4867495ed0867ce7c123819b64db42a98fbe29f5a36c097cf5cd8b63` (keep V2.57 optional fallback).
- [ ] **Read-only mask-ROM pre-check** — run `discfw-flasher probe` on the Disc and verify exact V2.73 `mtd1` + unmodified Recovery 18 `mtd3`/`mtd4` (abort immediately if `mtd4` fails hash check).
- [ ] **Pre-switch owner backup** — export diskOS/stock playlists & favorites (optionally run `tools/sorane-migrate.py` dry-run then `--apply`), retain existing diskOS stock backup offline, note #63 battery baseline conditions.
- [ ] **Restore-to-stock procedure acknowledged** — [`MIGRATION-AND-RESTORE.md`](MIGRATION-AND-RESTORE.md) reviewed; battery >40% and/or USB power connected during write.
- [ ] **Explicit written owner authorization** to flash the first Sorane Next image to the V2.73 Disc.

### (c) Before Public Release

- [ ] **#75 Offline Ed25519 signing key & end-to-end verification** — generate offline primary + backup Ed25519 keypairs via `tools/sorane-sign.py keygen` (never commit private keys or store stable key in CI secrets); embed public keys in `/usr/share/discfw/ota-keys/` and `flasher-app` (`ed25519-dalek`); disable `/run/ota.url` plain-HTTP override in release builds; verify canonical payload + anti-rollback `seq` in `/etc/discfw-release` **before** downloading/mounting squashfs or arming `try`; pass all negative tests on hardware.
- [ ] **`libfreeaptx` hash + `0003` patch finalized** — `libfreeaptx-0.1.1` verified SHA-256s in `package/libfreeaptx/libfreeaptx.hash`, `patches/buildroot/0003-package-bluez-alsa-freeaptx.patch` merged, `bluealsa` dynamically links `libfreeaptx.so.0` (not `libopenaptx.so`), `HAVE_APTX_DECODE` / `HAVE_APTX_HD_DECODE` confirmed, LGPL-2.1 `COPYING` & corresponding source published.
- [ ] **`fdk-aac` review** — complete legal/patent review of shipping `fdk-aac` 2.0.3 (Fraunhofer FDK AAC license) in `bluealsa` (Option A removes GPL-3.0+ conflict, **not** AAC patent/license obligations; otherwise disable `BR2_PACKAGE_FDK_AAC`).
- [ ] **`spl.bin` DDR block compliance review** — review licensing of the ~332-byte FiiO factory DDR parameter block in `flasher-app/crates/core/payload/spl.bin` before redistributing flasher binaries.
- [ ] **`battery.temp_max` non-zero default** — measure actual `cw221X-bat` temperature during 1.3 A charging on V2.73 hardware, confirm unit handling (`settings_schema.c` whole °C, `power.c` ×10), and set an agreed safe cutoff (e.g., `"45"` or `"50"` instead of `"0"`).
- [ ] **Power-cut mitigation / test** — `discflash` currently overwrites `mtd2` from block 0 in place ([`MIGRATION-AND-RESTORE.md`](MIGRATION-AND-RESTORE.md) §4). Either implement/verify an immutable boot-stub + A/B fallback or explicitly document and test PC mask-ROM recovery behavior and warn users clearly.
- [ ] **Hardening fixes landed & soaked** — `HARDENING-PLAN.md` fixes for `mpdc.c` (unchecked allocs, leak, async playlist load vs ~20 s watchdog), `pager.c` (LRU eviction), and `cover.c` (streaming PNG + `membudget` gate) passing Wave 4 soak/fault matrix.
- [ ] **Remaining security/rebrand polish** — review `net.ssh_password` / `net.mpd_password` storage, UART/USB serial root shell (`etc/inittab`), remaining upstream `olegantonyan/discfw` URLs & macOS bundle ID (`flasher-app/packaging/Info.plist`), and update `docs/USAGE.md` for `net.mpd="0"` and `allow-sd-import`.
- [ ] **Corresponding source, notices & owner release authorization** — publish GPL/LGPL source & third-party notices; confirm `vars.ENABLE_RELEASE` stays unset until owner explicitly approves public release.

---

## 3. Automated Repository Verification

Run locally (Windows or Linux, Python 3 stdlib only; uses PyYAML automatically when installed):

```sh
python tools/sorane-verify-repo.py
python tools/sorane-verify-repo.py --json
python tools/sorane-verify-repo.py --self-test
```
