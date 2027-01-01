---
title: Install & Migrate
description: Install Sorane firmware via Sorane Studio from StockOS (V2.57/V2.73), diskOS / disco!, or discfw.
---

All Sorane firmware installs go through **[Sorane Studio](/studio/overview/)**. During installation, only **`mtd2`** (the root filesystem) is written, and user state is stored under **`/usr/data/discfw`** (inside `mtd7`).

:::caution[Hardware safety guarantees]
The bootloader (`mtd0`), stock kernel (`mtd1`), recovery partitions (`mtd3`, `mtd4`), OTA flag (`mtd5`), and especially per-unit calibration/MAC data (`mtd6`) are **never written or erased**. Keep battery above **40%** and connect powered PC USB during any NAND write.
:::

## Supported starting points

Source of truth for stock partition lengths and SHA-256 digests: `flasher-app/crates/core/src/stock.rs`.

| Starting Firmware | Requirements | Migration Notes |
|---|---|---|
| **StockOS V2.73** | Unmodified Recovery 18 (`mtd3`/`mtd4`) | Recommended hash-verified baseline (`mtd1` kernel `74c021b7...`, `mtd2` rootfs `a6d97396...`). |
| **StockOS V2.57** | Unmodified Recovery 18 (`mtd3`/`mtd4`) | Hash-verified fallback baseline (`mtd1` kernel `1a9484ef...`, `mtd2` rootfs `111e4dd7...`). |
| **`diskOS` / `disco!`** | **Must have V2.57 or V2.73 kernel + unmodified Recovery 18** | **Export playlists first** — database and data format differ from Sorane. Sorane Studio overwrites only `mtd2`. |
| **`discfw`** | V2.57 or V2.73 kernel + unmodified Recovery 18 | Back up your current `mtd2` first via Sorane Studio, then install Sorane (`mtd2`-only overwrite). |
| **Older stock (< V2.57)** | Not directly verified | Update to official **V2.57** or **V2.73** first before installing Sorane. |
| **Newer stock (> V2.73)** | Refused by Sorane Studio | Studio refuses unrecognized `mtd1` kernels before any erase occurs. |

### Shared Recovery 18 (`mtd3` & `mtd4`)

Both V2.57 and V2.73 require unmodified Recovery 18 partitions:

- **`mtd3`** (recovery kernel): `4,051,008` bytes — SHA-256 `9561ccb7ad1bd752eb421509847760a5a88d4ccb49c8a75eb6710b1e9aaf9113`
- **`mtd4`** (recovery rootfs): `16,527,360` bytes — SHA-256 `73b0f8e834d36c0fae9b23f8832df9195bd0f4252a42a1afe4dd15ce0898780`

If a third-party app modified `mtd4`, Sorane Studio refuses the player before touching NAND — **stop immediately** if the probe fails.

## 1. Before you install

1. **Export playlists & favorites:** Sorane does not import StockOS or `diskOS` / `disco!` databases because the data format differs. Export `.m3u`/`.m3u8` playlists to your microSD card and copy them to your PC before migrating.
2. **Keep a verified official stock ZIP offline:**

| Version | Filename | Expected SHA-256 |
|---|---|---|
| **V2.73** | `SNOWSKY_DISC_update_20261216_v273.zip` | `ea48a14a4867495ed0867ce7c123819b64db42a98fbe29f5a36c097cf5cd8b63` |
| **V2.57** | `SNOWSKY_DISC_update_20260909_v257.zip` | `2bfad000609440bcbf492468e9e5f8f3d5e0bade797323431a15b5755688bfcf` |

3. **Prepare USB access on your PC:**
   - **Windows:** Sorane Studio prompts to install Microsoft's WinUSB driver for mask-ROM mode (administrator rights required).
   - **Linux:** Install the udev rule once (`discfw-flasher udev --install`) for non-root USB access.
   - **macOS:** Prefer Windows or Linux for mask-ROM flashing.

## 2. Enter Mask-ROM mode

1. Power off your Snowsky Disc completely.
2. Hold **Volume Down** and connect the USB-C data cable to your PC.
3. Keep holding **Volume Down** for ~3 seconds, then release (the screen remains black).

## 3. Back up `mtd2` & install via Sorane Studio

1. Open **[Sorane Studio](/studio/overview/)** (`1.2.0`).
2. Run **Probe** and verify the X2000 chip, supported FiiO kernel (`mtd1`), and unmodified Recovery 18 (`mtd3`/`mtd4`).
3. Create a read-only **`mtd2` backup** (`mtd2.bin` + SHA-256 `manifest.json`) before making any changes.
4. Select **Install / Flash**, choose the Sorane firmware image (`discfw-VERSION.squashfs`), and confirm by typing `flash` when prompted. Only **`mtd2`** is written (~1–2 minutes).
5. Unplug USB and hold **Power** for ~6 seconds to boot into Sorane.

See [Updates & Recovery](/updates-and-recovery/) for ongoing updates and restoring stock firmware.
