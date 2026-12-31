# Sorane Studio

Sorane Studio — built on discfw — is the desktop companion for the FiiO SNOWSKY DISC on Linux, macOS and Windows.
It installs and updates discfw, restores stock firmware, and offers tools for syncing music, managing artwork
and personalizing the Disc. Start `sorane-studio` without arguments to open the window.

## What it does

| Task | Player | Time |
|---|---|---|
| Install discfw | in mask-ROM mode | 1–2 minutes |
| Update discfw | runs discfw in Player mode | 1–2 minutes |
| Restore stock | in mask-ROM mode | approximately 3 minutes (estimate) |

To put the player into mask-ROM mode:

1. Turn off the player.
2. Hold Volume Down.
3. Connect the USB cable.
4. After 3 seconds, release Volume Down. The screen stays black.

After a full write:

1. Disconnect the USB cable.
2. Hold Power for approximately 6 seconds.

Each task writes only the system partition (`mtd2`). Sorane Studio never writes the boot loader, the kernels or the
recovery system. If a write fails, do the write again in mask-ROM mode.

Sorane Studio app releases use the `studio-vX.Y.Z` tag convention. See [Sorane releases](https://github.com/wihlarkop/sorane/releases) for published artifacts and [DEVELOPMENT.md](../docs/DEVELOPMENT.md#nightly-builds) for the existing nightly workflow. Firmware images use the `discfw-VERSION.squashfs` filename.

## Commands

`sorane-studio` is the primary command. Use the same subcommands and flags with the legacy `discfw-flasher`
executable. For example, `discfw-flasher probe` maps to `sorane-studio probe`, and
`discfw-flasher restore-stock --zip FILE` maps to `sorane-studio restore-stock --zip FILE`.
Cargo builds both executables. The Linux package built from this tree installs `discfw-flasher` as a symlink
to `sorane-studio`. Existing macOS and Windows workflow artifacts use the compatibility executable.

```
sorane-studio install --allow-unverified IMAGE             full write in mask-ROM mode
sorane-studio update --allow-unverified IMAGE              update a player that runs discfw over USB
sorane-studio update --allow-unverified IMAGE --host HOST  update a player that runs discfw over Wi-Fi (SSH)
sorane-studio backup DIR                                   mask-ROM mode, read only: dump mtd2 and manifest
sorane-studio restore-backup DIR                           full write of mtd2 from a saved backup
sorane-studio restore-stock [--zip FILE]                   full write of FiiO's system for the player's kernel
sorane-studio probe                                        mask-ROM mode, read only: check the player, write nothing
sorane-studio check IMAGE                                  check an image file
sorane-studio udev --install                               Linux: allow USB access without root
sorane-studio gui IMAGE                                    open the window with an image already chosen
```

`IMAGE` is a discfw image (`*.squashfs`). Local image files are unverified: `install` and `update` require `--allow-unverified` and a typed confirmation, even with `--yes`. `check` does not flash and needs no flag. The `--latest` and `--nightly` options require a release with a signed manifest that Sorane Studio can verify. In the window, select **Download the newest image from GitHub**, select **Stable** or **Nightly**, and click **Download**.

## How a full write works

1. The boot ROM loads a RAM loader from diskOS and our writer (`writer/`).
2. The writer accepts only a NAND chip that FiiO's stock kernel supports. Then it uses SHA-256 to make sure that the
   kernel is FiiO's V2.57 or V2.73 and the recovery system is FiiO's (recovery 18). If they are not, the writer stops
   before it writes anything.
3. Sorane Studio uploads the image. It sends only the used part, approximately 22 MB for discfw. The writer checks the
   SHA-256 of the image. A stock system goes only with the kernel of the same version: restore-stock writes the system
   of the version that the writer found, and downloads FiiO's update for it if necessary. With `--zip`, a FiiO update
   of the other version is refused before anything is written.
4. The writer finds bad blocks with the rule of the stock kernel. Thus, the kernel finds each block where it expects
   it. The writer skips blocks that already contain the same data, and writes the other blocks. It reads back each
   block that it wrote. If the stock kernel refuses the ECC status of a page, the writer writes that page again.
5. At the end, the writer reads back all of the image and checks its SHA-256.

The writer works in short steps. Thus, the program shows the real progress and knows when the write is complete.

## Update

Sorane Studio copies the image to the player. The player starts the
image one time from `/usr/data`. Then `discflash` writes only the blocks that changed. The player must be in Player
mode for USB (USB DAC mode has no console). On Windows, USB update requires a discfw image built on 2026-12-02 or later
(USB class `0xef 02 01`).

For Wi-Fi (`sorane-studio update --allow-unverified IMAGE --host HOST`, or **Wi-Fi** in the window), turn on Wi-Fi and SSH on the player. On the first Wi-Fi update from a computer, set **Settings → Wi-Fi → SSH password** on the player. Sorane Studio creates its own Ed25519 key in the user app data folder, adds it to `/usr/data/discfw/ssh/root/authorized_keys`, remembers the player's SSH host key, and uses key authentication afterwards. `discflash` runs detached on the player so a dropped Wi-Fi link does not interrupt the write.

Select **Back up settings before updating** on the Wi-Fi connection screen to save settings, EQ presets, and playlists with passwords and private keys excluded. Sorane Studio reports the path to the timestamped folder under `settings-backups` in its app data directory. If the backup fails, the update stops before firmware staging.

## Companion tools

The desktop window organizes firmware flashing and companion workflows into five sidebar sections (**Install & Restore**, **Sync & Update**, **Personalize**, **Library Tools**, and **Backup & Device**) with a collapsible technical log drawer, WCAG AA Open Sky dark tokens, and zero extra runtime dependencies. See the [UI architecture and contrast table](../sorane/docs/FLASHER-UX-REVAMP.md) and the [Sorane Studio rebrand notes](../sorane/docs/SORANE-STUDIO-REBRAND.md).

- **Sync Music & Lyrics.** Drop music files or a folder into the window while Sorane Studio is idle. The Sync screen previews the selected tracks and lyrics before you start the transfer. Choose **Sync to Disc** to copy to the SD card and request an MPD library rescan. If the window system does not deliver native file drops, use **Choose folder** or **Choose files** on the Sync screen.
- **Library Doctor.** Read-only audit for a local music folder or mounted SD card: checks for oversized cover art (> 800×800 or > 1 MiB), missing/mojibake tags and FAT32/MPD path issues, exact/candidate duplicate audio files (report-only), and missing `.lrc` sidecars. Exports JSON/CSV reports and offers an opt-in, `.orig`-backed resize helper for standalone cover files with dry-run preview.
- **Tag & Cover Fixer.** Preview local FLAC and MP3 tag edits and mojibake repairs, or resize and replace folder cover art on a PC or mounted SD card. Apply verifies the audio bytes and keeps `.orig` backups by default. [Format support and rollback](../sorane/docs/TAG-COVER-FIXER.md)
- **Sky Presets.** Choose Open Sky Default, Tokyo Dusk, Alpine Dawn, or Nordic Snow. Enter the Disc's Wi-Fi address, then use **Check active** to read its saved preset or **Apply over Wi-Fi** to update it. The gradient is displayed by Sorane firmware with Sky preset support.
- **Community Preset Packs.** Export, import, preview diff, and safely apply shareable `.sorane-pack` JSON files (Sky preset plus allowlisted display, lock, playback, audio filter, and power-profile settings). Secrets and device-identifying keys are never exported or imported, and pre-apply backup + one-click rollback are supported. See [sorane/docs/PRESET-PACKS.md](../sorane/docs/PRESET-PACKS.md).
- **Theme Studio.** Edit Sorane colors with a live circular preview and WCAG contrast checks. Import or export an SD `.theme` file, or send and optionally activate it over Wi-Fi using Sorane Studio’s enrolled SSH key. [Theme Studio guide](../sorane/docs/THEME-STUDIO.md)
- **GIF & Asset Studio.** Crop or letterbox local GIF, PNG, or JPEG files for the Disc's 360×360 circular screen with a live round preview, frame/palette optimizer tuned to Sorane's ~820 KiB idle-GIF RAM budget, local `.gif` export, and one-click SHA-256-verified SSH upload to `/media/sd/CustomCover/`. [GIF Studio guide](../sorane/docs/GIF-ASSET-STUDIO.md)

## USB access

- Linux uses `udev/70-discfw.rules`. The package installs the rule. You can also install it from the app or run `sorane-studio udev --install`.
- macOS: you do not have to install anything.
- Windows: the window asks to install Microsoft's WinUSB driver for mask-ROM mode. For this, you must have administrator rights.

## Linux packages

Build a Sorane Studio Linux package from this tree using the instructions below. It installs the udev rule, desktop menu entry, icon, and both command names.

The original discfw project publishes its own `discfw-flasher` packages. These links are for the upstream product. [Upstream x86_64 packages](https://repositories.omnipackage.org/discfw-flasher/stable/install.html), [upstream aarch64 packages](https://repositories.omnipackage.org/discfw-flasher/stable-aarch64/install.html).

Linux Mint uses the Ubuntu packages, and LMDE uses the Debian packages. Choose the release that your Mint release uses as its base:

| Mint | Packages |
|---|---|
| Mint 23 | Ubuntu 26.04 |
| Mint 22 | Ubuntu 24.04 |
| Mint 21 | Ubuntu 22.04 |
| Mint 20 | Ubuntu 20.04 |
| LMDE 6 | Debian 12 |
| LMDE 7 | Debian 13 |

### Window

Sorane Studio uses Slint’s software renderer on X11 or Wayland. At start, it loads libX11, libXcursor, libXi and libxkbcommon-x11 (X11), or libwayland-client and libxkbcommon (Wayland). The command line works without a window (`sorane-studio --help`). [Slint](https://slint.dev)

## Build

Run these commands from `flasher-app/` with Rust 1.95 or newer. The Cargo package IDs are `discfw-flasher`
for the app and `discfw-flasher-core` for the shared library.

```
cargo build --release --locked                # sorane-studio and discfw-flasher under target/release/
cargo build --release --locked --no-default-features  # both CLI binaries without the window
cargo test --workspace --locked                # app and core tests
make -C writer test                           # the writer on a simulated NAND
make -C writer install                        # rebuild the writer (Buildroot cross compiler)
omnipackage build --distros debian_13         # Linux package (.omnipackage/, podman or docker)
scripts/make-icons                            # packaging/icon.svg → icon.png, .ico, .icns (inkscape, Pillow)
```

## License and credits

Sorane Studio builds on Oleg Antonyan’s discfw, including its desktop flasher and firmware recovery tooling.
The app is licensed under GPL-3.0-or-later and uses Slint under GPL-3.0. [LICENSE](../LICENSE), [upstream discfw source](https://github.com/olegantonyan/discfw)

Credit to diskOS for the RAM loader, adapted NAND register sequences, and hardware research. Sorane Studio shares
the diskOS lock file so only one program at a time can use the player. The payload notes list each component’s
source and license. [diskOS source](https://github.com/b0hemia/diskOS), [payload provenance](crates/core/payload/README.md)
