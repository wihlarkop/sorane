---
title: Flash, Update & Backup
description: Flash Sorane, install Online Ed25519 / Wi-Fi SSH / USB updates, back up mtd2, and restore stock firmware with Sorane Studio.
---

Sorane Studio keeps all NAND and firmware maintenance inside safe, hash-verified workflows. Only **`mtd2`** (rootfs) is ever written during firmware install or restore; **`mtd6`** (per-unit calibration/MAC data), bootloader, kernel, and Recovery 18 are never modified.

## Flash (Mask-ROM Install)

Use **Flash / Install** when migrating from StockOS (V2.57 / V2.73), `diskOS` / `disco!`, or `discfw`:

1. Power off the Disc, hold **Volume Down**, and connect USB-C for ~3 seconds to enter Mask-ROM mode (black screen).
2. Run **Probe** to verify the X2000 chip, supported kernel (`mtd1`), and unmodified Recovery 18 (`mtd3`/`mtd4`).
3. Create an **`mtd2` backup** before making changes.
4. Select your Sorane firmware image (`sorane-VERSION.squashfs`) and type `flash` to confirm. Writing takes ~1–2 minutes.
5. Disconnect USB and hold **Power** for ~6 seconds to boot.

CLI equivalent:

```sh
discfw-flasher probe
discfw-flasher backup ./backups/disc-mtd2
discfw-flasher install --allow-unverified sorane-VERSION.squashfs
```

## Update (Three Supported Paths)

Once Sorane is running in Player mode, you can update using any of these methods in Sorane Studio:

- **Online Ed25519 Update** — Fetches the latest Sorane release directly and validates the detached **Ed25519** signature before applying the update.
- **Wi-Fi SSH Update** — Enable Wi-Fi and SSH on the Disc (`Settings -> Wi-Fi -> SSH password`). Sorane Studio discovers your player over mDNS (`.local`) or saved Disc profiles, installs an Ed25519 key in `/usr/data/discfw/ssh/root/authorized_keys` on first connect, and updates wirelessly thereafter.
- **USB Update** — Connect the Disc in Player mode via USB-C and push a firmware image directly.

## `mtd2` Backup

Always keep a read-only backup of your current `mtd2` before major migrations or firmware experiments:

- Writes `mtd2.bin` plus a SHA-256 `manifest.json`.
- Verifies integrity before declaring the backup complete.
- Does not write anything to NAND.

## Restore Backup & Restore Stock

In Mask-ROM mode, Sorane Studio provides two recovery options:

- **Restore from backup** — Restores an exact previously saved `mtd2` backup folder (`mtd2.bin` + `manifest.json`).
- **Restore Stock** — Restores official FiiO StockOS using a verified offline **V2.57** or **V2.73** update ZIP (`~3 minutes`). Studio checks the decrypted rootfs digest against `stock.rs` and refuses mismatched versions before any erase occurs.

CLI equivalents:

```sh
discfw-flasher restore-backup ./backups/disc-mtd2
discfw-flasher restore-stock --zip /path/to/SNOWSKY_DISC_update_20261216_v273.zip
```
