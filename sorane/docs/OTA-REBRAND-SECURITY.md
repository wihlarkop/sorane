# Sorane Next — OTA Disablement, Rebrand Redirect & Security Defaults

Baseline: discfw commit `ce6f658` (`next` worktree).
Reference: `sorane-research/reports/A-system-safety.md` (sections 5.5, 5.6, 5.7, 8).

## 1. Files Changed

| File | Change |
|---|---|
| `configs/disc_defconfig` | `BR2_DISCFW_REPO` changed to `"wihlarkop/sorane"`; `BR2_PACKAGE_DISCFW_OTA` set to `# BR2_PACKAGE_DISCFW_OTA is not set`. |
| `Config.in` | Default for `BR2_DISCFW_REPO` changed to `"wihlarkop/sorane"`. |
| `board/disc/post-build.sh` | Fallback `HOME_URL` repo changed from `olegantonyan/discfw` to `wihlarkop/sorane`. |
| `src/discui/ui.h` | Fallback `DISCFW_REPO` macro changed from `"github.com/olegantonyan/discfw"` to `"github.com/wihlarkop/sorane"`. |
| `flasher-app/crates/core/src/release.rs` | Fallback `REPO` constant (when `DISCFW_REPO` env var is unset at compile time) changed from `"olegantonyan/discfw"` to `"wihlarkop/sorane"`. |
| `src/common/settings_schema.c` | Default for `net.mpd` changed from `"1"` to `"0"` (MPD listens on `/run/mpd.sock` only unless the user enables network access). |
| `board/disc/rootfs-overlay/usr/libexec/discfw/ssh-import` | Automatic SD-card SSH key import gated behind opt-in marker `/usr/data/discfw/ssh/allow-sd-import` (or explicit `--force` argument). Logs to syslog if `/media/sd/SSH` is present while disabled. |

No changes were needed in:
- `package/discfw-ota/Config.in` (no hardcoded upstream repo; already references `BR2_DISCFW_REPO`).
- `board/disc/rootfs-overlay/usr/libexec/discfw/mpd-run` (already binds `/run/mpd.sock` unconditionally and adds `bind_to_address "any"` / `port "6600"` only when `net.mpd` is `1`).

## 2. OTA Disablement Verification

Disabling `BR2_PACKAGE_DISCFW_OTA` omits `/usr/libexec/discfw/ota`, `/etc/init.d/S99ota`, `/usr/share/discfw/ota.conf`, `curl`, and `ca-certificates` from the target image.

Checked consumers — no additional code guards required:
- `board/disc/post-build.sh`: does not reference `ota.conf`, `ota`, `S99ota`, or `curl`.
- `src/discsys/ota.c:482`: `ota_init()` checks `access(disc_share_path("ota.conf"), F_OK)` and sets `o.st = O_OFF`, returning early. `ota_channel_changed()` (line 419) is a no-op when `O_OFF`; `ota_command()` (line 432) returns error `"updates are off in this build"`.
- `src/discui/scr_settings.c:331-334,488-493`: `ota_on()` returns `false` when state is `"off"`, so Settings → About → Version opens `A_CHANGELOG` instead of `A_UPDATE`.
- `configs/disc_defconfig:60-63`: `BR2_PACKAGE_LIBCURL_OPENSSL=y` and related libcurl flags remain in place so re-enabling OTA later preserves upstream defaults; they are inactive while `BR2_PACKAGE_LIBCURL` is unselected.

Note for future OTA re-enablement:
- `src/ota/ota` still supports checksum-only verification (no cryptographic signature) and allows `/run/ota.url` to override the base URL including plain HTTP (`src/ota/ota:22,49`). Do not re-enable `BR2_PACKAGE_DISCFW_OTA` for public Sorane releases until Sorane hosts its own release channel and implements detached signature verification.

## 3. Rebrand Redirect & Intentionally Preserved Identifiers

All `BR2_DISCFW_REPO` / `DISCFW_REPO` defaults in build/UI/flasher code now point to `wihlarkop/sorane`.

Per Report A section 8, internal formats and paths were left intact to keep upstream merges small and preserve flasher compatibility:
- `/etc/discfw-release` format (`discfw <version> <commit> [release]`)
- Release asset naming (`discfw-*.squashfs`)
- Internal paths (`/usr/libexec/discfw`, `/usr/data/discfw`, `/usr/share/discfw`)
- `os-release` `NAME=discfw` / `ID=discfw` and mDNS/Avahi service type `_discfw._tcp`
- USB serial identity (`discfw`), D-Bus paths (`/org/discfw`)

## 4. Security Defaults: Changed vs Deferred

### Changed
1. **`net.mpd` default `"1"` → `"0"`** (`src/common/settings_schema.c:148`):
   - Previously, enabling Wi-Fi immediately exposed unauthenticated MPD on TCP port 6600 across all interfaces (`bind_to_address "any"` in `mpd-run:66`).
   - Now MPD binds only to `/run/mpd.sock` by default (`mpd-run:44`), with `local_permissions "read,add,control,admin"` (`mpd-run:51`).
   - Users who want LAN MPD control can enable Settings → Wi-Fi → "MPD over network" (and optionally set `net.mpd_password`).
   - `src/discsys/power.c:159` already gates Wi-Fi idle keepalive on `set_get_bool("net.mpd")`.
2. **`ssh-import` opt-in gate** (`board/disc/rootfs-overlay/usr/libexec/discfw/ssh-import`):
   - Previously, mounting any microSD card containing `SSH/*` silently appended matching lines to root's `/usr/data/discfw/ssh/root/authorized_keys` (called from `S20sdcard` at boot and `usr/libexec/discfw/sdcard` on hotplug).
   - Now it exits 0 unless `/usr/data/discfw/ssh/allow-sd-import` exists or `--force` is passed on the command line. When `/media/sd/SSH` exists while disabled, it logs a notice via `logger -t ssh` explaining the opt-in file.
   - `scripts/disc-ssh-key` and `net.ssh_password` remain unaffected.

### Deferred (Owner Confirmation Needed)
1. **`battery.temp_max` left at `"0"` (disabled)** (`src/common/settings_schema.c:128`):
   - **Verified units:** `settings_schema.c:128` stores whole degrees Celsius (`min = 0, max = 60, step = 1, unit = "°C"`).
   - `src/discd/power.c:108` multiplies by 10: `temp_max = set_get_int("battery.temp_max") * 10;`
   - `bat.temp` is read from `/sys/class/power_supply/cw221X-bat/temp` in **tenths of °C** (confirmed by `docs/STOCK_KERNEL.md:155`, `power.c:171` formatting `bat.temp / 10, bat.temp % 10`, and `TEMP_HYST 30` = 3.0 °C hysteresis).
   - Read failure in `power.c:155` falls back to `0` (0.0 °C, treated as cool). `fscanf("%d", &v)` parses signed `int`.
   - **Why deferred:** A conservative default such as `"45"` (45.0 °C cutoff, 42.0 °C resume) matches typical Li-ion charge limits, **but** the actual CW2217 reading during 1.3 A charging inside the Snowsky Disc enclosure has not been measured here. Confirm real charging temperatures on hardware before enabling a non-zero default (or confirm `"45"` / `"50"` explicitly).
   - Note: setting `"450"` would be wrong — the schema range is `[0, 60]` and `power.c` already multiplies by 10.
2. **`net.ssh` left at `"1"`**:
   - Already key-only (`dropbear -R -s` in `S50dropbear:20`) unless `net.ssh_password` is explicitly set. With `ssh-import` gated off by default, SSH cannot be entered without deliberate key authorization or password setup.
3. **USB serial / UART root shell (`etc/inittab`)**:
   - Outside assigned scope; unchanged. Keep in mind for future hardening if desired.
4. **Plaintext `net.mpd_password` / `net.ssh_password` storage**:
   - Inherited from upstream `settings` schema; outside assigned scope.

## 5. Remaining References to `olegantonyan/discfw` (Outside Owned Files)

Case-insensitive `git grep -in "olegantonyan"` across the worktree after these edits:

| File | Line | Content |
|---|---|---|
| `README.md` | 3–6, 67 | Upstream CI badges, license badge, and latest-release link |
| `docs/DEVELOPMENT.md` | 75, 158, 200 | Upstream clone URL and nightly release links |
| `flasher-app/.omnipackage/config.yml` | 16 | `homepage: https://github.com/olegantonyan/discfw` |
| `flasher-app/README.md` | 32 | Upstream latest release link |
| `flasher-app/packaging/Info.plist` | 10 | macOS bundle ID `io.github.olegantonyan.discfw-flasher` |

## 6. Test Impact & Validation Status

### Tests checked (static inspection only — no host/target build or tests executed on Windows)
- `src/common/test/test_settings.c`: tests `net.mpd_password` validation/persistence (lines 45–52), not the default value of `net.mpd` or `battery.temp_max`. No breakage expected.
- `test/harness/stack.py:48`, `scripts/host-foldertest:121`, `scripts/host-lyricstest:165`, `scripts/host-outputtest:64`: all generate their own `mpd.conf` binding to `{run}/mpd.sock` / `$R/mpd.sock`. No breakage expected from `net.mpd="0"`.
- `test/harness/stack.py:234` / `test/test_ota.py`: the test harness creates its own `ota.conf` when `self.ota` is enabled, so OTA tests still exercise `src/discsys/ota.c` and `src/ota/ota` regardless of `configs/disc_defconfig`.
- `flasher-app/crates/core/src/release.rs` unit tests: assert on URL suffixes and asset parsing, not the hardcoded `REPO` constant.
- `ssh-import`: not referenced by any test in `test/`, `scripts/`, or `src/common/test/`.

### Documentation follow-up (outside owned files)
- `docs/USAGE.md:307` still documents automatic SD-card `SSH/` import without the new opt-in marker file `/usr/data/discfw/ssh/allow-sd-import`.
- `docs/USAGE.md:315` implies TCP 6600 listens by default; `net.mpd` now defaults to `"0"`.
- `README.md`, `docs/DEVELOPMENT.md`, `flasher-app/.omnipackage/config.yml`, `flasher-app/README.md`, and `flasher-app/packaging/Info.plist` still contain upstream `olegantonyan` URLs / bundle ID (see section 5).

### Verification not performed
- No Buildroot/MIPS target build, no host C tests, no pytest suite, no `cargo test`, no device runtime test.
