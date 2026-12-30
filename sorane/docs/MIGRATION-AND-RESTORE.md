# Migration, Restore, and Go/No-Go Gates

This document implements the **Wave 0 §8** safety gates for moving the owner's Disc from stock V2.73 + diskOS 1.3.0 to Sorane Next (`discfw` base), and for restoring stock firmware.

> [!CAUTION]
> **Do not flash or write to the Disc** until every gate in the First Device Install table below is checked and the owner gives explicit written authorization.

## 1. Pre-switch backup (before leaving diskOS / stock)

`discfw` does **not** read stock/diskOS databases, playlists, or favorites. Before switching:

1. **Back up the current `mtd2` over mask-ROM (read-only)** using `discfw-flasher backup <dir>` (see §3 below) — this captures your exact diskOS/stock `mtd2` plus `manifest.json` (`size`, `sha256`, `chip_id`, `mtd1` kernel version, `date`) without erasing or writing anything on the Disc.
2. **Export playlists and favorites** from diskOS/stock (e.g., export M3U playlists onto the microSD card and save a copy on PC).
3. **Keep any existing diskOS stock backup** safely offline on PC (do not delete or overwrite it).
4. Record current diskOS settings/notes if needed for the #63 battery baseline comparison (brightness, BT codec, Wi-Fi state, library size).
5. Note the microSD card state (filesystem exFAT/FAT32, approximate track count). `discfw` mounts the SD card read-only in Player mode.
6. **Note on `userdata` (`mtd7`):** `discfw` mounts `mtd7` at `/usr/data` and writes only inside `/usr/data/discfw/` (plus syncing the hardware RTC via `hwclock -w -u`). Existing diskOS and stock files on `mtd7` are left untouched, though `/usr/data/discfw/` shares the 83 MiB UBIFS space.

## 2. Offline FiiO stock ZIP verification

Never rely solely on `fiio-firmware.fiio.net` remaining reachable. Keep verified offline copies of the official V2.73 ZIP (owner's device) and V2.57 (optional fallback).

| Version | Filename | Official URL | Expected SHA-256 |
|---|---|---|---|
| **V2.73** (required) | `SNOWSKY_DISC_update_20261216_v273.zip` | `https://fiio-firmware.fiio.net/DISC/SNOWSKY_DISC_update_20261216_v273.zip` | `ea48a14a4867495ed0867ce7c123819b64db42a98fbe29f5a36c097cf5cd8b63` |
| V2.57 (fallback) | `SNOWSKY_DISC_update_20260909_v257.zip` | `https://fiio-firmware.fiio.net/DISC/SNOWSKY_DISC_update_20260909_v257.zip` | `2bfad000609440bcbf492468e9e5f8f3d5e0bade797323431a15b5755688bfcf` |

Verify on Windows (PowerShell):

```powershell
Get-FileHash -Algorithm SHA256 .\SNOWSKY_DISC_update_20261216_v273.zip
```

Verify on Linux / WSL:

```sh
sha256sum SNOWSKY_DISC_update_20261216_v273.zip
```

The digest must match **character for character** before storing or passing the ZIP to `discfw-flasher`.

## 3. Mask-ROM entry, probe, and restore-to-stock procedure

### Mask-ROM entry

1. Power off the player completely.
2. Hold **Volume Down**.
3. Connect the USB-C data cable to the PC.
4. Keep holding **Volume Down** for ~3 seconds, then release. The screen stays **black**.

> **PC USB notes:**
> - **Windows:** install Microsoft's WinUSB driver when prompted by `discfw-flasher` (requires administrator rights).
> - **Linux:** install the udev rule once with `discfw-flasher udev --install` (or run with appropriate permissions).
> - **macOS:** note upstream issue #3 (flashing from macOS can stop responding); prefer Windows or Linux.

### Read-only pre-check and full `mtd2` backup (writes nothing)

```sh
discfw-flasher probe
discfw-flasher backup ./backups/diskos-v273
```

1. `probe` confirms it detects the X2000 chip, FiiO **V2.73** kernel (`mtd1`), and **Recovery 18** (`mtd3`, `mtd4`). If `probe` refuses the player (for example due to a modified `mtd4` from a third-party V2.73 SD app), **stop immediately**.
2. `backup <dir>` dumps all good blocks of `mtd2` (handling bad blocks and ECC identically to the writer), verifies the device-side SHA-256, and writes `mtd2.bin` + `manifest.json` atomically.
3. After `probe` or `backup`, disconnect USB and hold **Power** for ~6 seconds (then re-enter mask-ROM mode cleanly before running `install`, so SPL does not need to be re-loaded in the same mask-ROM session).

### Restore from a saved `mtd2` backup (returns to exact diskOS / stock `mtd2`)

With the player in mask-ROM mode:

```sh
discfw-flasher restore-backup ./backups/diskos-v273
```

- Or open `discfw-flasher` GUI, select **Restore from backup**, and choose the backup folder.
- Checks `manifest.json` and `mtd2.bin` SHA-256, verifies the Disc's NAND chip ID, `mtd1` kernel, and Recovery 18 match the manifest, prompts for the same typed `flash` confirmation as `install`, and writes **only `mtd2`** through the verified write path.

### Restore stock firmware via offline ZIP

With the player in mask-ROM mode:

```sh
discfw-flasher restore-stock --zip /path/to/SNOWSKY_DISC_update_20261216_v273.zip
```

- Or open `discfw-flasher` GUI, select **Restore stock firmware**, and choose the offline ZIP file.
- `restore-stock --zip` decrypts and checks the rootfs hash against `stock.rs`, verifies it matches the player's installed kernel (`mtd1`), writes **only `mtd2`**, and reads back the entire image to verify SHA-256.
- A ZIP for the wrong stock version (e.g., V2.57 on a V2.73 kernel) is refused before any erase occurs.
- Estimated time: ~3 minutes.

### Exit mask-ROM / reboot after a full write

1. Disconnect the USB cable.
2. Hold **Power** for ~6 seconds to boot the player.

> **Fallback note:** Because only `mtd2` is overwritten by both diskOS and `discfw`, keeping the legacy diskOS installer + saved diskOS stock backup remains an additional offline recovery option.

## 4. Power-cut during NAND write warning

> [!WARNING]
> **Always keep the player above 40% battery AND/OR connected to a charger / powered PC USB port during any NAND write.**

Upstream documentation (`docs/DEVELOPMENT.md`) claims that a power cut during an OTA write boots the trial copy again. Source inspection (`src/discd/discflash.c:266-293` and `board/disc/rootfs-overlay/linuxrc`) indicates this fallback **probably does not work**:

- `discflash` rewrites `mtd2` in place in ascending order, overwriting block 0 (the squashfs superblock) first.
- `/linuxrc`, BusyBox, and libc — the code that reads `boot/try` and switches to the trial image on `mtd7` — live inside that same `mtd2` squashfs.
- A half-written `mtd2` therefore likely cannot mount or execute `/linuxrc`. The write window is ~8.4 s measured for 20.6 MB (up to ~20 s worst case), or 1–3 min for a full mask-ROM write.
- **Not a brick:** the SoC Mask-ROM operates independently of NAND contents. Recovery from a power cut during a write is simply a **PC mask-ROM reflash** using `discfw-flasher install --allow-unverified <image>` (with typed `flash` confirmation), `discfw-flasher restore-backup <dir>`, or `discfw-flasher restore-stock --zip ...`.
- This behavior has **not yet been tested** on hardware.

## 5. Go/No-Go checklists (Wave 0 §8)

### (a) First Device Install (Owner Disc — V2.73)

| # | Gate | Status | Evidence / Notes |
|---|---|---|---|
| 1 | OTA disabled (`BR2_PACKAGE_DISCFW_OTA` off) and repo URLs repointed away from `olegantonyan/discfw` | Pending | Verify in `configs/disc_defconfig` and built image |
| 2 | CI build passes, host tests pass, exact image SHA-256 recorded | Pending | Run `.github/workflows/build.yml` + `test.yml` on `next` |
| 3 | Stock firmware version confirmed (**V2.73**); official V2.73 ZIP stored offline and SHA-256 verified (V2.57 optional fallback) | Partial | Owner confirmed V2.73; offline ZIP download/hash still to verify |
| 4 | Restore-to-stock procedure written, read, and acknowledged by owner (`discfw-flasher probe` ready) | Ready for review | This document + `V273-NOTES.md` |
| 5 | `discfw-flasher backup <dir>` completed; playlists and favorites exported from diskOS/stock; diskOS stock backup retained | Pending | Owner action before flash |
| 6 | Explicit owner authorization for first flash on Disc | Pending | Separate approval required; battery >40% + USB power during write |

### (b) Public Release

| # | Gate | Status | Evidence / Notes |
|---|---|---|---|
| 1 | Detached firmware signature verification with offline private key (#75) | Not started | Upstream checks SHA-256 only |
| 2 | Mid-write power-cut behavior tested or mitigated (e.g., immutable boot stub + A/B) | Not started | See §4 above |
| 3 | Hardened defaults: MPD network bind/password, SD `SSH/*` key auto-import review, non-zero `battery.temp_max` | Not started | See Wave 0 report A §5.6–5.7 |
| 4 | Codec & payload licensing resolved: `libopenaptx` (GPL-3) + `fdk-aac` conflict (evaluate `libfreeaptx` LGPL-2.1 or disable one); `spl.bin` DDR block licensing reviewed | Not started | Required before redistributing binaries (not legal advice) |
| 5 | Explicit owner authorization for public release | Pending | Separate approval required |
