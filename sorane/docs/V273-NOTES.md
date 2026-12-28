# FiiO Stock V2.73 (and V2.57) Notes

Source of truth for all partition lengths and SHA-256 digests: [`flasher-app/crates/core/src/stock.rs`](../../flasher-app/crates/core/src/stock.rs) and [`board/disc/rootfs-overlay/etc/fiio/sha256`](../../board/disc/rootfs-overlay/etc/fiio/sha256).

The owner's Disc is on **stock V2.73** (latest) currently running latest **diskOS** (`1.3.0` baseline).

## Verified stock hashes (`stock.rs`)

### Shared Recovery 18 (`mtd3` and `mtd4`)

Both V2.57 and V2.73 require the exact same Recovery 18 partitions. `discfw-flasher` verifies these before erasing anything.

| Partition | Role | Length (bytes) | SHA-256 |
|---|---|---|---|
| `mtd3` | Recovery kernel (`kernel2`) | `4,051,008` | `9561ccb7ad1bd752eb421509847760a5a88d4ccb49c8a75eb6710b1e9aaf9113` |
| `mtd4` | Recovery rootfs (`rootfs2`) | `16,527,360` | `73b0f8e834d36c0fae9b23f8832df59195bd0f4252a42a1afe4dd15ce0898780` |

### Main firmware versions

| Field | V2.73 (owner device) | V2.57 (fallback reference) |
|---|---|---|
| Tag | `v273` | `v257` |
| `mtd1` kernel length | `4,423,744` | `4,423,744` |
| `mtd1` kernel SHA-256 | `74c021b70d2f13c15fb0b66f98fef0e26de49b179466fb448b0a21387a6c8153` | `1a9484efcb64c391b23910306e867cb628af07e059d0d1ccc13e85269e030ed2` |
| `mtd2` rootfs length | `81,620,992` (623 × 128 KiB blocks) | `80,596,992` (615 × 128 KiB blocks) |
| `mtd2` rootfs SHA-256 | `a6d97396d265c9df9ae7fcedc23df34fd1b1f7da30f2e0100f887380007f0073` | `111e4dd7ee3d7ff91ba7e61181690be7ffd22bd1bbd13ad513f5f015ffb302ae` |
| `mtd2` rootfs zero-padded blocks SHA-256 | `9794954ed19a1515083712575d93914bbbc9ead8961debd3ae6614ae6aba0f95` | `015237f8297d8ea15082b35bf599892a9156a5eb9cdcc466a06b4711920dec53` |
| Official ZIP name | `SNOWSKY_DISC_update_20261216_v273.zip` | `SNOWSKY_DISC_update_20260909_v257.zip` |
| Official ZIP URL | `https://fiio-firmware.fiio.net/DISC/SNOWSKY_DISC_update_20261216_v273.zip` | `https://fiio-firmware.fiio.net/DISC/SNOWSKY_DISC_update_20260909_v257.zip` |
| Official ZIP SHA-256 | `ea48a14a4867495ed0867ce7c123819b64db42a98fbe29f5a36c097cf5cd8b63` | `2bfad000609440bcbf492468e9e5f8f3d5e0bade797323431a15b5755688bfcf` |

### How `stock.rs` checks and rebuilds the stock rootfs

- Reads `main_os/ota_<tag>/rootfs.squashfs.<index>.<sha>.enc` entries from the ZIP in sequential order starting at `0`.
- Decrypts each part using OpenSSL-compatible salted AES-256-CBC with PBKDF2-HMAC-SHA256 (`10,000` iterations, password `fo123`).
- Verifies total byte length and SHA-256 against `rootfs_len` and `rootfs_sha256`.
- `restore-stock` writes only the rootfs matching the kernel (`mtd1`) detected on the player; passing a V2.57 ZIP for a V2.73 player (or vice versa) is refused before any erase.

### Recovery blobs loaded at boot (`board/disc/rootfs-overlay/etc/fiio/sha256`)

Sorane Next / `discfw` images contain **no** FiiO kernel modules or radio firmware. At boot, `S11modules` mounts `mtd4` read-only at `/fiio` and checks these SHA-256 digests:

| File (under `/fiio`) | SHA-256 |
|---|---|
| `module_driver/utils.ko` | `c04b520a4633775c5d41391a7d19672c8027a8c5790d2943bc632404b5abd455` |
| `module_driver/soc_utils.ko` | `2aba1a50844f9691f1c81426473d24f69ba534d633e413aef05d03f41024bb86` |
| `module_driver/soc_msc.ko` | `20fb6c7ee70466bb5e51ae1cb0597b9a6621814d2534eb5fbb7506d7df1486eb` |
| `module_driver/bcmdhd.ko` | `2c6b899eab56ce10627dc8940e9e57e490c498c2ed5cff1e1d4157b021e74949` |
| `lib/firmware/wifi_bcm/fw_bcm43438a1.bin` | `b5ed521ad0948d71f04a4ce437f2e38a03ed8bb6090d6ae05afd054b35ea2925` |
| `lib/firmware/wifi_bcm/nvram_ap6212a.txt` | `441820d457115467439a90b1e583a855a67ff2f99169f7f181aa78e0a6f1d459` |
| `lib/firmware/bt_bcm/BCM4343A1_001.002.009.1026.1055.hcd` | `c67310d23cc99a92bd9767fd3dce6e7df909acd443968c3572649287a62a54ba` |

## V2.73-specific risks

1. **`mtd4` overwrite warning (third-party SD apps):** FiiO's V2.73 stock firmware can launch third-party apps from the microSD card. Any app that writes its own recovery image to `mtd4` breaks the Recovery 18 hash check; `discfw-flasher` will refuse to flash, and `S11modules` refuses tampered blobs at boot (breaking SD, Wi-Fi, and Bluetooth). Confirm `discfw-flasher probe` passes before scheduling any install.
2. **Untested V2.73 kernel runtime equivalence vs V2.57 docs:** Upstream docs (`docs/STOCK_KERNEL.md`, `docs/DEVELOPMENT.md`, `docs/HARDWARE.md`) were largely written against V2.57. `docs/HARDWARE.md` notes V2.57 and V2.73 share the same NAND chip tables, and `docs/DEEP_SCREEN_SLEEP.md` explicitly records a V2.73 test on 2026-12-22 where deep screen power-off caused shutdowns and BT distortion (subsequently reverted). Treat audio, DAC, USB, and power behavior on V2.73 as **unverified until tested on the owner's Disc**.
3. **Transition from diskOS 1.3.0 on V2.73 to `discfw`:** Both diskOS and `discfw` write **only `mtd2`** (root filesystem). `mtd0` (U-Boot), `mtd1` (V2.73 kernel), `mtd3`/`mtd4` (Recovery 18), `mtd5` (OTA flag), and `mtd6` (MAC/per-unit data) remain untouched. Moving from diskOS 1.3.0 on `mtd2` to `discfw` on `mtd2` is expected to work without partition changes, **but this exact transition has not yet been tested on hardware**.
4. **Stock data partition (`mtd7`):** `discfw` writes only inside `/usr/data/discfw`. Stock and diskOS files (e.g., `/usr/data/diskos.conf`, stock database) remain untouched, and `discfw` does not read stock playlists or favorites.
5. **Do not update stock firmware past V2.73:** Any newer FiiO kernel hash will be refused by `discfw-flasher` until added to `stock.rs`.

## Required device verification checks after first V2.73 install

Run these checks once owner authorization is granted and the first CI-built image is flashed (record pass/fail and measurements):

- [ ] `discfw-flasher probe` output captured before install (confirms exact V2.73 `mtd1` and Recovery 18 `mtd3`/`mtd4`).
- [ ] Cold boot time and clean boot log (`dmesg` / `S11modules` blob checks, no squashfs errors).
- [ ] `MemAvailable` and RSS baseline (`mpd`, `discd`, `discsys`, `discui`) idle and with Songs list open.
- [ ] DAC output on **3.5 mm and 4.4 mm** jacks, including jack plug/unplug detection.
- [ ] **All 6 DAC filters** (verifying `1efa0e9` register mapping fix) and `audio.dre` / `audio.balance` behavior.
- [ ] Gapless playback, rapid track skip, sample-rate switching (44.1 / 48 / 96 / 192 / 384 kHz), and **DTS-in-WAV caution test without earphones connected**.
- [ ] S/PDIF output on 3.5 mm jack and independent `vol.spdif` vs `vol.dac` behavior.
- [ ] External USB DAC attach/detach, volume control, and media buttons (plus USB-C charging/hub if available).
- [ ] Bluetooth connect/reconnect stability, SBC/AAC/aptX/aptX HD/LDAC selection, headset battery, and AVRCP metadata/position.
- [ ] Wi-Fi connect/reconnect, SSH/SFTP, mDNS discovery, and confirmation that OTA is disabled (`ota` helper absent or blocked).
- [ ] Screen off/on wake cycle stability (confirm no black-screen or shutdown regressions) and battery current/drain baseline for issue #63.
- [ ] Charger limit (`charge limit` vs `charge full`) and battery temperature readout sanity.
- [ ] MicroSD read-only mount, hot-remove safety, and clean shutdown/reboot (`discreset`).
- [ ] Verified round-trip restore to stock V2.73 (or confirmation of readiness with offline ZIP).
