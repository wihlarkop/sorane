# Sorane Next — Public-Release Hardening & License Gate Status (v1.19)

Branch: `wihlarkop/v119-release-hardening` (based on `main` commit `7a387fb`).
Scope: **Coding and static source audit only.** No builds, compilers, test suites, Docker commands, UI harness runs, or device flashes were executed in this pass.

---

## 1. Public-Release Gate Matrix

Status legend:
- `ALREADY DONE ON MAIN` — verified present in `main` (`7a387fb`) via source inspection.
- `FIXED IN CODE` — changed in this branch (`wihlarkop/v119-release-hardening`).
- `PENDING CI/DEVICE TEST` — code is in place, awaiting Linux/CI Buildroot/test run or real V2.73 hardware verification.
- `BLOCKED ON OWNER DECISION/KEY/LEGAL` — requires explicit owner decision, offline signing key lifecycle, real-device measurement, or legal review.

| Gate / Control | Status | Details & Exact Locations |
|---|---|---|
| OTA disabled in defconfig (`AGENTS.md` rule 2) | `FIXED IN CODE` | `configs/disc_defconfig:61` reverted from `BR2_PACKAGE_DISCFW_OTA=y` (commit `78547d7`) to `# BR2_PACKAGE_DISCFW_OTA is not set` until a Sorane-owned release channel, hardware-tested signing flow, and owner authorization are ready. |
| `BR2_DISCFW_REPO` / fallback URLs repointed away from `olegantonyan/discfw` | `ALREADY DONE ON MAIN` | `Config.in:4`, `configs/disc_defconfig:60`, `board/disc/post-build.sh:35`, `src/discui/ui.h:12`, and `flasher-app/crates/core/src/release.rs:13` all point to `wihlarkop/sorane`. Audit found **zero** code/config/packaging fallback URL leaks (remaining `olegantonyan/discfw` hits are attribution/provenance links in `AGENTS.md`, `README.md`, and `sorane/README.md`). |
| `post-build.sh` blob checks, shadow lock & `check-abi.sh` | `ALREADY DONE ON MAIN` | `board/disc/post-build.sh:41-44` locks `root::` to `root:*:` (`0600`); lines `58-63` block proprietary `.ko`/radio blobs; line `67` runs `board/disc/check-abi.sh` (MIPS, `nan2008`, FP64). Neither script was weakened or modified. |
| Detached Ed25519 verification (#75) — on-device verifier & `ota` script | `ALREADY DONE ON MAIN` | `src/ota/verify/sorane-verify.c` verifies Ed25519 signatures over `sorane-ota-v1` canonical payload using `src/sorane/ota_manifest.c` and read-only `/usr/share/discfw/ota-keys/<keyid>.pub` (`errno == EROFS` enforced in release builds; `/run/ota.url` HTTP override allowed only when compiled with `SOR_VERIFY_DEV`). `src/ota/ota` verifies before downloading/mounting squashfs and re-verifies `$B/ota.txt` in `cmd_finish()` before invoking `discflash`. |
| Detached Ed25519 verification (#75) — `flasher-app` & Rust `sign-ota` CLI | `ALREADY DONE ON MAIN` | `flasher-app/crates/core/src/manifest.rs` pins `ed25519-dalek = "=2.2.0"`, embeds public key `63e583268ac1fd2b` (`TRUSTED_KEYS`), and implements strict parsing, verification, and `sign()`; `flasher-app/crates/app/src/cli.rs` exposes the Rust `sign-ota` CLI (added in `7a387fb`, removing `scripts/sign-ota.py`). |
| **Bug fix:** `post-build.sh` wiping Ed25519 public key from overlay | `FIXED IN CODE` | Commit `78547d7` placed `63e583268ac1fd2b.pub` at `board/disc/rootfs-overlay/usr/share/discfw/ota-keys/63e583268ac1fd2b.pub`, but `board/disc/post-build.sh:9-13` runs `rm -rf "$TARGET/usr/share/discfw/ota-keys"` and copies exclusively from `board/disc/ota-keys/*.pub`. Moved key via `git mv` to `board/disc/ota-keys/63e583268ac1fd2b.pub` (matching `post-build.sh` and `tools/sorane-sign.py`). Verified SPKI DER (44 bytes, prefix `302a300506032b6570032100`), SHA-256 prefix `63e583268ac1fd2b`, and raw 32-byte key match `flasher-app/crates/core/src/manifest.rs:10-13` byte-for-byte. |
| `src/ota/ota` download size bounds | `FIXED IN CODE` | Tightened manifest fetch `LIMIT` from `4096` to `1024` (matching `SOR_OTA_MANIFEST_MAX_BYTES` and `flasher-app/crates/core/src/release.rs`) and wrapped the image download loop in `cmd_download()` with `LIMIT=$SIZE` (cleared after loop and in `cleanup_download()`) to prevent unbounded streaming past the signed size. |
| `net.mpd` default off (`"0"`) | `ALREADY DONE ON MAIN` | `src/common/settings_schema.c:159` defaults `net.mpd` to `"0"` (local `/run/mpd.sock` only). |
| Refuse unauthenticated MPD LAN bind (`net.mpd=1` with empty password) | `FIXED IN CODE` | `board/disc/rootfs-overlay/usr/libexec/discfw/mpd-run:27-30` now refuses TCP port `6600` (`net_mpd=0`) and logs a clear syslog warning when `net.mpd=1` and `net.mpd_password` is empty, while keeping `/run/mpd.sock` active. `board/disc/rootfs-overlay/usr/libexec/discfw/mdns:11-17` only advertises `_mpd._tcp` when `net.mpd=1` and `net.mpd_password` is non-empty and valid (no `@`). `board/disc/rootfs-overlay/usr/libexec/discfw/apply:11` restarts `mdns` on `net.mpd_password` changes as well. `docs/USAGE.md:317` updated to match. |
| SD `SSH/*` auto-import opt-in gate | `ALREADY DONE ON MAIN` | `board/disc/rootfs-overlay/usr/libexec/discfw/ssh-import` requires `/usr/data/discfw/ssh/allow-sd-import` (or `--force`) and logs a notice to syslog when `/media/sd/SSH` is ignored. |
| SD `SSH/*` symlink & local-permission hardening | `FIXED IN CODE` | `board/disc/rootfs-overlay/usr/libexec/discfw/ssh-import` now rejects symlinked `$OPTIN`, group/world-writable `$OPTIN` or `$A` (via POSIX/BusyBox `ls -ldn`, failing closed if empty), symlinked `/usr/data/discfw/ssh`, `/usr/data/discfw/ssh/root`, or `authorized_keys` paths, and skips symlinks and non-regular files under `/media/sd/SSH/*` with syslog notices. SD files are not mode-checked because `/media/sd` is mounted read-only FAT32/exFAT with synthetic modes. |
| `battery.temp_max` non-zero safe default | `BLOCKED ON OWNER DECISION/KEY/LEGAL` | Kept at `"0"` in `src/common/settings_schema.c:139` per coordinator decision. Verified code path: schema stores whole °C (`0..60`), `src/discd/power.c:109` multiplies by `10` to match `/sys/class/power_supply/cw221X-bat/temp` tenths of °C (`docs/STOCK_KERNEL.md:155`), with `TEMP_HYST = 30` (3.0 °C hysteresis). Actual charging temperature at 1.3 A / 0.6 A inside the V2.73 enclosure has **not** been measured yet (`sorane/docs/DISKOS-TO-NEXT-TEST-PLAYBOOK.md:287-292`). Do not ship an unverified cutoff threshold. |
| Codec license migration: `libopenaptx` (GPL-3.0+) → `libfreeaptx` (LGPL-2.1+) | `ALREADY DONE ON MAIN` | `configs/disc_defconfig:98-99` disables `BR2_PACKAGE_LIBOPENAPTX` and enables `BR2_PACKAGE_LIBFREEAPTX=y`; `package/libfreeaptx/libfreeaptx.mk` builds `libfreeaptx-0.1.1` as a shared library (`libfreeaptx.so.0`, `LGPL-2.1+`); `package/libfreeaptx/libfreeaptx.hash` has SHA-256 entries for both tarball and `COPYING`; `patches/buildroot/0003-package-bluez-alsa-freeaptx.patch` configures `bluez-alsa` with `--with-libfreeaptx --enable-aptx --enable-aptx-hd`. |
| Codec build/runtime verification (`bluealsa`, `packages.tsv`, RX decode) | `PENDING CI/DEVICE TEST` | Confirm on Buildroot CI: `readelf -d output/target/usr/bin/bluealsa` links `libfreeaptx.so.0` (not `libopenaptx.so`), `output/target/usr/share/discfw/packages.tsv` matches inventory, `HAVE_APTX_DECODE` / `HAVE_APTX_HD_DECODE` enabled in `bluez-alsa` `config.h`, `S35radio` starts cleanly in both TX and `btrx` modes, and `FFMPEG_GPL`/`FFMPEG_NONFREE` remain off. Note: `libfreeaptx.hash` SHA-256 values were not re-downloaded/re-verified in this offline pass. |
| `fdk-aac` license & AAC patent review | `BLOCKED ON OWNER DECISION/KEY/LEGAL` | `BR2_PACKAGE_FDK_AAC=y` remains enabled in `configs/disc_defconfig:100`. Switching `libopenaptx` → `libfreeaptx` removes the GPL-3.0+ vs Fraunhofer FDK AAC copyleft conflict in `bluealsa`, **not** Fraunhofer license or AAC patent review obligations. Decide whether to keep or disable `BR2_PACKAGE_FDK_AAC` before public binary redistribution. |
| `spl.bin` DDR parameter block licensing review | `BLOCKED ON OWNER DECISION/KEY/LEGAL` | `flasher-app/crates/core/payload/README.md` notes `spl.bin` (SHA-256 `907f4c924d5d5a733e532cd07efec58f24baa566f104ab058f59686808579fb9`) is GPL-2.0 U-Boot plus a ~332-byte DDR parameter block captured from FiiO's factory configuration (inherited open compliance item from diskOS). Legal review required before redistributing flasher binaries containing `spl.bin`. |
| Offline Ed25519 key custody, rotation & backup key | `BLOCKED ON OWNER DECISION/KEY/LEGAL` | Primary public key `63e583268ac1fd2b` is committed; verify private key is stored offline (never in git/CI secrets) and confirm whether a secondary offline backup/rotation key is pre-positioned in `board/disc/ota-keys/` and `manifest.rs` per `sorane/docs/SIGNING-AND-OTA.md` §6 before re-enabling OTA. |
| Mid-write NAND power-cut mitigation / test | `PENDING CI/DEVICE TEST` / `BLOCKED ON OWNER DECISION/KEY/LEGAL` | `src/discd/discflash.c` overwrites `mtd2` in ascending order starting at block 0, so a mid-write power cut requires PC mask-ROM recovery (`sorane/docs/MIGRATION-AND-RESTORE.md` §4). Not yet tested on hardware; either mitigate (immutable boot stub + A/B) or formally accept/test mask-ROM recovery and document warning clearly. |
| `discui` memory/OOM/watchdog hardening (`HARDENING-PLAN.md`) | `PENDING CI/DEVICE TEST` | Out of scope for this v1.19 config/security pass; track `mpdc.c`, `pager.c`, and `cover.c` fixes and Wave 4 soak/fault matrix separately before public release. |
| Plaintext `net.mpd_password` / `net.ssh_password` & UART/USB root shell (`etc/inittab`) | `BLOCKED ON OWNER DECISION/KEY/LEGAL` | Known inherited behaviors (`board/disc/rootfs-overlay/etc/inittab:10-11` spawns `/sbin/getty -n -l /bin/sh` on `ttyS3` and `usb-getty`; `settings` stores passwords in `0600` plaintext). Owner decision needed on whether to restrict serial/USB shells or hash/warn on passwords for public release. |
| Flasher `.omnipackage/config.yml` maintainer field | `BLOCKED ON OWNER DECISION/KEY/LEGAL` | `flasher-app/.omnipackage/config.yml:16-19` already has `homepage: https://github.com/wihlarkop/sorane` and disabled publishing; line `18` still carries upstream `maintainer: "Oleg Antonyan <oleg.b.antonyan@gmail.com>"`. Update maintainer before any Sorane package repo publication (keeping attribution in `README.md`/docs). |
| Explicit owner authorization for public release | `BLOCKED ON OWNER DECISION/KEY/LEGAL` | Required before enabling `BR2_PACKAGE_DISCFW_OTA=y`, setting `vars.ENABLE_RELEASE`, or publishing binaries. |

---

## 2. Audit Summary (`olegantonyan`, OTA Flag, `post-build.sh`, `check-abi.sh`)

- **Command:** `git grep -in "olegantonyan" -- ':!sorane/docs/'`
  - **Hits:** Only documentation/attribution lines in `AGENTS.md` (lines 7, 26), `README.md` (lines 3, 68), and `sorane/README.md` (line 3). Zero hits in `configs/`, `Config.in`, `board/`, `package/`, `src/`, or `flasher-app/`.
- **Command:** `git grep -n "BR2_PACKAGE_DISCFW_OTA\|BR2_DISCFW_REPO\|DISCFW_REPO" configs/ Config.in board/ package/ src/ flasher-app/`
  - `configs/disc_defconfig:60` = `BR2_DISCFW_REPO="wihlarkop/sorane"`
  - `configs/disc_defconfig:61` = `# BR2_PACKAGE_DISCFW_OTA is not set`
  - `Config.in:4` = `default "wihlarkop/sorane"`
  - `src/discui/ui.h:12` = `"github.com/wihlarkop/sorane"`
  - `flasher-app/crates/core/src/release.rs:13` = `"wihlarkop/sorane"`
- **`board/disc/post-build.sh`:** Unchanged; keeps `root:*:` shadow lock, FiiO `.ko`/radio blob rejection gate, `ota-keys/*.pub` installation from `board/disc/ota-keys/`, `ota-seq` emission into `/etc/discfw-release`, and `check-abi.sh` invocation.
- **`board/disc/check-abi.sh`:** Unchanged; verifies MIPS machine type, `nan2008`, and FP64 ABI on every non-`.ko`/non-firmware ELF binary.
- **Line endings:** Verified LF (`\n`) only on all modified config/script files.

---

## 3. Exact Pending Verification Commands

### Static & Host Verification (Linux / Docker or Windows where supported)

```sh
# 1. Repository policy/invariant checks (expects exit 0 now that OTA is disabled)
python3 tools/sorane-verify-repo.py
python3 tools/sorane-verify-repo.py --self-test

# 2. Shell syntax checks for edited scripts
sh -n board/disc/rootfs-overlay/usr/libexec/discfw/mpd-run
sh -n board/disc/rootfs-overlay/usr/libexec/discfw/mdns
sh -n board/disc/rootfs-overlay/usr/libexec/discfw/apply
sh -n board/disc/rootfs-overlay/usr/libexec/discfw/ssh-import
sh -n src/ota/ota

# 3. Host C / Python / OTA vector tests (in Linux/Docker)
scripts/host-test --container

# 4. Flasher core & manifest/sign-ota tests (Rust)
cargo test --manifest-path flasher-app/Cargo.toml -p discfw-flasher-core

# 5. NAND writer unit tests (Linux/Docker)
make -C writer test
```

### CI Build & Artifact Checks (GitHub Actions — manual dispatch to save minutes)

```sh
# Run test workflow (push/PR or manual dispatch) and manual firmware build:
#   .github/workflows/build.yml (MAINLINE=0, build_flasher=false, publish_nightly=false)
#
# Post-build checks on CI output:
readelf -d output/target/usr/bin/bluealsa | grep -i aptx
# Expect libfreeaptx.so.0, NOT libopenaptx.so
grep -E 'libfreeaptx|libopenaptx|fdk-aac|libldac' output/target/usr/share/discfw/packages.tsv
grep -E 'ENABLE_APTX|HAVE_APTX_DECODE|HAVE_APTX_HD_DECODE' output/build/bluez-alsa-4.3.1/config.h
grep -E 'FFMPEG_GPL|FFMPEG_NONFREE' output/build/buildroot-config/.config || true
test -f output/target/usr/share/discfw/ota-keys/63e583268ac1fd2b.pub
test ! -e output/target/usr/libexec/discfw/ota
test ! -e output/target/usr/share/discfw/ota.conf
sha256sum output/images/rootfs.squashfs
```

### Real-Device V2.73 Tests (only AFTER separate owner authorization to flash)

1. **MPD network hardening:** Set `net.mpd=1` with empty `net.mpd_password`, restart MPD, confirm TCP `6600` is **not** listening, `logread | grep mpd-run` logs the refusal warning, `_mpd._tcp` is **not** advertised, and `mpc -h /run/mpd.sock status` still works. Repeat with a valid password and confirm TCP `6600` binds with auth required and `_mpd._tcp` advertises.
2. **SD `SSH/*` opt-in & symlink guard:** Confirm `/media/sd/SSH/` is ignored without `/usr/data/discfw/ssh/allow-sd-import` (and logged). Confirm a symlink or group/world-writable `allow-sd-import` is refused.
3. **Thermal charging measurement (`battery.temp_max`):** Follow `sorane/docs/DISKOS-TO-NEXT-TEST-PLAYBOOK.md` §4.3 — monitor `/sys/class/power_supply/cw221X-bat/temp` during 1.3 A and 0.6 A charging to steady state, then decide a safe non-zero `battery.temp_max` default (whole °C; `discd` multiplies by 10 with 3.0 °C hysteresis).
4. **OTA negative tests (only in a dedicated test build before ever re-enabling `BR2_PACKAGE_DISCFW_OTA=y`):** Test unsigned manifest, wrong `keyid`, tampered signature, `-dirty` commit, downgraded `seq`, oversized response (`> $SIZE`), and `/run/ota.url` ignored in release `sorane-verify`.
5. **Power-cut recovery plan:** Do **not** run unscheduled mid-flash power-cut tests on the owner's primary Disc; verify battery >40% + USB power warning and mask-ROM recovery (`discfw-flasher restore-backup` / `restore-stock --zip`) readiness per `sorane/docs/MIGRATION-AND-RESTORE.md` §3–4.
