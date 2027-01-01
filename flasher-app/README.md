# Sorane Studio

Desktop companion app for **Sorane** on the **FiiO Snowsky Disc** (Linux, macOS, and Windows), built on the [discfw-flasher](https://github.com/olegantonyan/discfw) core (`discfw 1.0.2+`, commit `ce6f658`) and sharing lock-file compatibility with [diskOS](https://github.com/b0hemia/diskOS).

Open without arguments for the Slint GUI, or run with a subcommand for CLI usage (`sorane-studio`, keeping `discfw-flasher` binary compatibility during transition).

## What it does

| Task | Player | Time |
|---|---|---|
| Install Sorane | in mask-ROM mode | 1–2 minutes |
| Update Sorane | runs Sorane / discfw in Player mode | 1–2 minutes |
| Restore stock | in mask-ROM mode (V2.57 / V2.73) | ~3 minutes |
| Backup `mtd2` | in mask-ROM mode (read-only) | ~1 minute |

### Companion tools (GUI)

- **Install & Restore:** Guided 4-step mask-ROM install, `mtd2` backup/restore, **Restore Stock (V2.73 / V2.57)**, and Wi-Fi SSH updates (pure-Rust `russh`).
- **Theme Studio:** Live 360×360 circular preview, 41-field firmware schema, 13 WCAG contrast checks, import/export, and verified SD upload.
- **GIF Asset Studio:** Optimize and resize GIFs to firmware limits (`360×360`, 256 KiB/frame, 2 MB file) with SHA-256-verified SD upload.
- **Library Doctor & Tag/Cover Fixer:** Read-only audit, safe PNG/JPEG cover resizing with `.orig` backups, FLAC/ID3 tag preview, mojibake suggestions, and cover sidecars.
- **Sync, Backup & Dev Tools:** Preset Packs, Music & Lyrics Sync over SSH, Settings Backup/Restore (secrets excluded), mDNS `.local` scan, and **Hot-Reload (`discui`)**.

To enter **mask-ROM mode**:
1. Power off the player.
2. Hold **Volume Down**.
3. Plug in the USB cable.
4. After 3 seconds, release **Volume Down** (screen stays black).

After a full write, unplug USB and hold **Power** for ~6 seconds.

> Only the system partition (`mtd2`) is written during flash/restore. Bootloader (`mtd0`), kernel (`mtd1`), recovery (`mtd3`/`mtd4`), OTA flag (`mtd5`), and unit data (`mtd6`) are never touched.

Download builds from [Releases](https://github.com/wihlarkop/sorane/releases). Current pre-public builds are **unsigned** until `#75` detached signature verification is complete.

## Commands

```sh
sorane-studio install --allow-unverified IMAGE             # full write in mask-ROM mode
sorane-studio update --allow-unverified IMAGE              # update over USB
sorane-studio update --allow-unverified IMAGE --host HOST  # update over Wi-Fi (SSH)
sorane-studio backup DIR                                   # mask-ROM read-only mtd2 dump + manifest
sorane-studio restore-backup DIR                           # full write of mtd2 from saved backup
sorane-studio restore-stock --zip FILE                     # restore FiiO stock V2.57 / V2.73 system
sorane-studio probe                                        # mask-ROM read-only check
sorane-studio check IMAGE                                  # verify image file
sorane-studio udev --install                               # Linux: USB access without root
sorane-studio gui IMAGE                                    # open GUI with image pre-selected
```

`IMAGE` is a firmware image (`*.squashfs`). Local files require `--allow-unverified` and explicit confirmation.

## How a full write works

1. The boot ROM loads the RAM loader from `diskOS` and the Sorane/discfw writer (`writer/`).
2. The writer accepts only supported NAND chips and verifies via SHA-256 that the kernel is FiiO V2.57 or V2.73 and recovery is FiiO recovery 18 before writing anything.
3. Only the used part of the image is uploaded and SHA-256 verified. `restore-stock` refuses any ZIP that doesn't match the player's kernel version.
4. Bad blocks follow the stock kernel's rule. Unchanged blocks are skipped, written blocks are read back, and pages rejected by ECC are rewritten.
5. At the end, the entire image is read back and SHA-256 verified.

## Wi-Fi updates

Enable Wi-Fi and SSH on the player. On the first Wi-Fi update, set **Settings → Wi-Fi → SSH password** on the Disc; Sorane Studio generates an Ed25519 key in user app data, adds it to `/usr/data/discfw/ssh/root/authorized_keys`, remembers the host key, and uses key auth afterwards. `discflash` runs detached on the player so a dropped Wi-Fi connection cannot interrupt the write.

## USB access

- **Linux:** run `sorane-studio udev --install` (or install `udev/70-discfw.rules`).
- **macOS:** no extra driver needed.
- **Windows:** the GUI offers to install Microsoft's WinUSB driver for mask-ROM mode (requires Administrator).

## Build

Requires Rust 1.95 or newer.

```sh
cargo build --release                         # GUI + CLI binary
cargo build --release --no-default-features   # CLI only
cargo test                                    # unit tests
make -C writer test                           # writer on simulated NAND
make -C writer install                        # rebuild writer (Buildroot cross compiler)
```

## License & Credits

GPL-3.0-or-later ([LICENSE](../LICENSE)). The GUI uses [Slint](https://slint.dev) under GPL-3.0. Built on **[discfw](https://github.com/olegantonyan/discfw)** (`discfw-flasher`) by Oleg Antonyan and sharing lock-file/RAM-loader compatibility with **[diskOS](https://github.com/b0hemia/diskOS)**. For payloads, see `crates/core/payload/README.md`.
