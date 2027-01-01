---
title: Updates & Recovery
description: On-device Ed25519 OTA updates, online updates via Sorane Studio, and restoring official stock firmware.
---

Once Sorane is installed, you can keep it up to date over Wi-Fi or USB, or restore your device to a previous backup or official FiiO stock firmware at any time.

## On-device Ed25519 OTA (`Check for updates`)

Starting in Sorane `1.3.0`, verified over-the-air updates run directly on the Disc over Wi-Fi:

1. Connect the Disc to Wi-Fi.
2. Go to **Settings -> About -> Version** and choose **Check for updates**.
3. The updater verifies the firmware manifest and image using **`sorane-verify`** (fail-closed **Ed25519** signature verification against read-only `/usr/share/discfw/ota-keys/`).
4. Plain-HTTP overrides are disabled in release builds; unsigned or tampered images are rejected before flashing.

## Online & cable updates via Sorane Studio

You can also update directly from **[Sorane Studio](/studio/flash-and-backup/)**:

- **Online Ed25519 update:** Fetches the latest verified Sorane release and validates its Ed25519 signature automatically.
- **Wi-Fi SSH update:** Turn on Wi-Fi and SSH on the Disc (`Settings -> Wi-Fi -> SSH password`). After the first connection installs an Ed25519 key under `/usr/data/discfw/ssh/root/authorized_keys`, subsequent updates require no USB cable.
- **USB update:** Connect the Disc in Player mode and push an image directly from Sorane Studio.

## Restore backup or official StockOS

You can return to your backed-up `mtd2` or official FiiO **V2.57 / V2.73** firmware at any time in Mask-ROM mode:

1. Power off the Disc, hold **Volume Down**, and connect USB-C for ~3 seconds to enter Mask-ROM mode.
2. Open **Sorane Studio** and pick either:
   - **Restore from backup** — selects your `mtd2` backup folder (`mtd2.bin` + `manifest.json`).
   - **Restore Stock** — selects your verified official FiiO ZIP (`SNOWSKY_DISC_update_20261216_v273.zip` or `SNOWSKY_DISC_update_20260909_v257.zip`).

CLI equivalents:

```sh
# Restore an exact mtd2 backup
discfw-flasher restore-backup ./backups/disc-mtd2

# Restore official FiiO stock firmware (~3 minutes)
discfw-flasher restore-stock --zip /path/to/SNOWSKY_DISC_update_20261216_v273.zip
```

`restore-stock --zip` verifies the decrypted rootfs against `stock.rs` and refuses mismatched stock versions before erasing anything.

## Power-cut recovery

A power loss while writing `mtd2` can leave the root filesystem incomplete so the player does not boot normally. Because the SoC **Mask-ROM** is independent of NAND contents, you can always recover by entering Mask-ROM mode and running **Restore from backup**, **Restore Stock**, or **Install** in Sorane Studio.
