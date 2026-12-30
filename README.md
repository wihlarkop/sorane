# Sorane (on discfw)

> [!NOTE]
> **Sorane** is a downstream fork of [discfw](https://github.com/olegantonyan/discfw) (`ce6f6584ee057e477ce34f4bbea04bea9a279827`) for the **FiiO Snowsky Disc**, maintained in [`wihlarkop/sorane`](https://github.com/wihlarkop/sorane) on branch `next`.
> Builds run on the stock FiiO Linux 4.4.94 kernel (`MAINLINE=0`), default to the **Open Sky** theme (with original **discFW** themes preserved), and keep **in-device OTA disabled** pending release signing (`#75`).
>
> All upstream `discfw` documentation, attribution, and GPL-3.0-or-later notices are preserved below.

[![Build status](https://img.shields.io/github/actions/workflow/status/wihlarkop/sorane/build.yml?branch=next&label=build)](https://github.com/wihlarkop/sorane/actions/workflows/build.yml?query=branch%3Anext)
[![Test status](https://img.shields.io/github/actions/workflow/status/wihlarkop/sorane/test.yml?branch=next&label=tests)](https://github.com/wihlarkop/sorane/actions/workflows/test.yml?query=branch%3Anext)
[![License](https://img.shields.io/github/license/wihlarkop/sorane)](LICENSE)

## What Sorane adds

### Open Sky UI (default theme, discFW preserved)
- **Dithered RGB565 sky gradients** (`Bayer 8×8`) following the time of day (dawn, day, dusk, night), with sun/moon orb, clouds, stars, and hills.
- **Animated Concept A2 boot & shutdown splashes** (black-to-navy fade after the stock SNOWSKY logo, reverse sunset/collapse on power off or reboot, tap/Back to skip).
- **Home, Now Playing, Lyrics, Lock screen & Quick Controls** with frosted glass cards, pill sliders (speaker & sun icons inside the bar), and smooth gestures.
- **Fixed centered single-column lists** (no curved row sway while scrolling), **Songs** first in Library, direct **Back** to Home from shortcuts, evenly spaced **A–Z** jump strip with dots, and **Surprise me** random album play.
- **Reorganized 9-row Settings** (`Wi-Fi · Bluetooth · Audio · Playback · Library · Display · Power & Battery · System · About`), glass **Wi-Fi / Bluetooth** two-column detail cards, transparent `vlist` headers, glass confirmation dialogs, and styled keyboard.
- **Equalizer & Modes:** frosted glass preset list, vertical capsule sliders, parametric filter view, **Mode** screens (USB DAC, BT Receiver, USB Storage, AirPlay), **Changelog** & **QR** cards.
- **Finish & Extras:** **Constellation Clock Screensaver**, **First-run welcome** (2 steps, once), **Sunset sleep timer** (`☾ 15m` cue), and opt-in **Weather on the sky** (manual city, `wttr.in` on Wi-Fi only, 13 day/night moods mapped from 48 WWO codes, off by default).

### Companion Flasher (`flasher-app/`, Rust + Slint)
- **Centered 520 px Slint UI** with Sorane branding, 4-step indicator, and collapsible logs.
- **Wi-Fi SSH firmware updates** (pure-Rust `russh`, TOFU host keys, managed Ed25519 key auth, detached `discflash` write — no USB cable required after setup).
- **Saved Disc profile & update history** (never stores SSH passwords), **mDNS / `.local` Wi-Fi Scan**, and live **ETA**.
- **SSH Music & Lyrics Sync** to the Disc SD card (with path-traversal guards & MPD rescan) and **Settings Backup / Restore** (EQ presets, playlists, settings — keys & passwords excluded).

### Compatibility with upstream discFW
- Sorane/Open Sky UI lives in separate files (`opensky_*.c`, `theme_opensky.*`, `weather*`) with minimal hooks behind `ui_theme_is_opensky()`.
- Original `discfw-dark` layouts, `settings`, EQ presets, `.m3u` playlists, `discsys` socket protocol, `mtd2` layout, and `discflash` updater remain intact.
- Bluetooth **Absolute volume** defaults to ON (`bt.abs_volume = 1`).

---

## Upstream discfw overview

Open-source firmware for the [FiiO Snowsky Disc](https://www.fiio.com/disc) music player, with better performance and a longer battery life.

discfw replaces all of the user space on the player. It runs on the stock boot loader and the stock Linux 4.4 kernel from FiiO. [Buildroot](https://buildroot.org/) builds discfw from the source code.

Primary features:

- Longer battery life: 11% less current during playback, and 21–30% less when playback stops ([why](docs/BATTERY.md)).
- Music playback with [MPD](https://www.musicpd.org/): gapless, with no delay before a track starts. ReplayGain, 5 play orders, and resume at the same position after power-on.
- Crossfade, with an option to play the next track of the same album gapless. With MixRamp, the next song starts where the current song becomes quiet and the next song becomes loud.
- Folders and library: play through folders, search, and lists of artists, albums, songs, genres, composers, years, recently added songs and hi-res songs.
- Playlists and a queue with album or folder headers and sort presets. A queue with the full library opens immediately. `.m3u` playlists from the card.
- A new touch UI: a lock screen, quick controls, 4 cover styles and 9 accent colors. It is fast, also with a collection of approximately 55k songs.
- Fast start: the UI is on the screen approximately 5 s after the kernel starts.
- Equalizer: AutoEQ presets, a 10-band graphic equalizer and a parametric equalizer. A different preset for each output, each headphone jack and each set of Bluetooth headphones.
- Outputs: 3.5 mm and 4.4 mm jacks, S/PDIF on the 3.5 mm jack, and an external USB DAC on the USB-C port.
- When you connect an external USB DAC, the sound moves to it. It keeps its own volume and EQ preset. Its buttons control the player. You can connect it through a USB hub. A USB-C hub with Power Delivery and a charger also charges the player.
- Bluetooth headphones: SBC up to XQ+, AAC, aptX, aptX HD and LDAC, with a codec for each set of headphones. The battery level, the buttons and the absolute volume of the headphones. With a car head unit, the display of the car shows the title, artist and album.
- Battery: power profiles for battery power and for the charger, a charge limit of 50–100 % that you can skip 1 time, a lower charge current and a temperature limit.
- Power-off at low battery, idle power-off and a sleep timer.
- Modes: USB storage, USB DAC, Bluetooth receiver, AirPlay 2 receiver and RTP receiver (a stream from PipeWire on a PC).
- CUE sheets, also sheets with errors and sheets in old Windows encodings.
- Lyrics from the microSD card: synced LRC, and plain text from tags.
- Wi-Fi with SSH, SFTP and MPD over the network, and a root shell over USB and SSH. Any [MPD client](https://musicpd.org/clients) on the network can control the player. With mDNS, you can find the player on the network by its name.
- Firmware update over Wi-Fi: the player downloads a stable or a nightly version from GitHub and installs it.
- Button settings: set the action of each button for a push, a push 2 times and a hold. A button can have different actions when the screen is on and when it is off or locked. With the button lock, the Play button and the volume buttons do not operate when the screen is locked.

| | | |
|:---:|:---:|:---:|
| <img src="docs/img/home.png" width="240" alt="Home"> | <img src="docs/img/now-playing.png" width="240" alt="Now playing"> | <img src="docs/img/now-playing-vinyl.png" width="240" alt="Now playing, vinyl cover"> |
| Home | Now playing | Now playing, vinyl cover |
| <img src="docs/img/lock.png" width="240" alt="Lock screen"> | <img src="docs/img/shade.png" width="240" alt="Quick controls"> | <img src="docs/img/now-playing-accent.png" width="240" alt="Now playing, amber accent"> |
| Lock screen | Quick controls (swipe down) | Accent color |
| <img src="docs/img/folders.png" width="240" alt="Folders"> | <img src="docs/img/album.png" width="240" alt="Album folder"> | <img src="docs/img/library.png" width="240" alt="Library albums"> |
| Folders | Album folder | Library: albums |
| <img src="docs/img/playlists.png" width="240" alt="Playlists"> | <img src="docs/img/queue.png" width="240" alt="Queue"> | <img src="docs/img/settings.png" width="240" alt="Settings"> |
| Playlists | Queue | Settings |
| <img src="docs/img/settings-display.png" width="240" alt="Display settings"> | <img src="docs/img/equalizer-outputs.png" width="240" alt="Equalizer outputs"> | <img src="docs/img/equalizer.png" width="240" alt="Equalizer editor"> |
| Display settings | Equalizer per output | Equalizer editor |

## Goals

1. **Performance.** At a track change, the stock firmware waits in steps of 1 second, and it powers down the DAC when you pause. discfw keeps the DAC ready. A skip takes 30–50 ms at the same sample rate, and approximately 300 ms when the rate changes. The UI is fast, also with large music collections. discfw uses less power.
2. **Stability.** Bluetooth connects on the first try. Playback does not stop at random after the first track. Gapless playback has no gaps. Many other small bugs and problems are fixed.
3. **Functions.** Better navigation in folders and better playlist management. An EQ preset for each output, a Bluetooth codec for each set of headphones, and many saved Wi-Fi networks. The hardware of the player is powerful. It can do much more than the stock firmware does.
4. **Open source.** All the source code is in this repository, and it is easy to change. Some proprietary blobs remain. The player loads them from its recovery partition at boot. Refer to [Blobs and stock firmware](#blobs-and-stock-firmware).
5. **Final goal: the newest mainline Linux kernel and 100% open source.** A Linux 7.4 port almost works, and the same tree builds it (`make MAINLINE=1`): [docs/MAINLINE.md](docs/MAINLINE.md). The goal is to replace as many blobs as possible with open-source drivers.

## Install

You must have:

- **A player with the stock firmware V2.57 or V2.73.** If the player has an older version, first update it with the usual FiiO update.
- A PC with Linux (x86_64 or aarch64), macOS 12 or later (Apple silicon or Intel), or Windows 10 or later (x86_64).
- A USB-C data cable.

Procedure:

1. Get `discfw-flasher`:
   - Linux: build from `flasher-app/` or check releases; upstream `discfw` Linux packages (not Sorane Next builds) are on [x86_64](https://repositories.omnipackage.org/discfw-flasher/stable/install.html) and [aarch64](https://repositories.omnipackage.org/discfw-flasher/stable-aarch64/install.html).
   - macOS and Windows: the [latest release](https://github.com/wihlarkop/sorane/releases/latest).
2. Back up your current `mtd2` before the first flash (recommended if you run diskOS or want an exact snapshot to return to):
   - Put the player into **mask-ROM mode** (steps below) and run `discfw-flasher backup ./backup-mtd2` (or choose **Back up current firmware** in the GUI). This is read-only and saves `mtd2.bin` and `manifest.json`.
   - Unplug USB, hold **Power** for approximately 6 seconds, and re-enter mask-ROM mode before flashing.
3. Get the image `discfw-VERSION.squashfs` from the latest release (note: `--latest` and `--nightly` are refused until `#75` release signing keys are configured).
4. Start `discfw-flasher`.
5. Choose **Install**. Select **Use an image file (*.squashfs)**, choose the image, and confirm the unverified-image prompt.
6. Put the player into **mask-ROM mode**:
   1. Turn off the player.
   2. Hold **Volume Down**.
   3. Connect the USB cable.
   4. After 3 seconds, release **Volume Down**. The screen stays black.
7. Wait for the write to complete. It takes 1–2 minutes. Do not disconnect the cable during the write.
8. When the write is complete, disconnect the cable.
9. To power on the player, hold **Power** for approximately 6 seconds.

You can also use a terminal. Local `.squashfs` files are unverified until `#75` signing keys are configured, so pass `--allow-unverified` and type `flash` at the prompt:

```sh
discfw-flasher install --allow-unverified discfw-VERSION.squashfs
```

The command waits for the player in mask-ROM mode. Do steps 6–9 (`--latest` / `--nightly` require a release signing key).

Nightly builds have the newest changes from `next` (when enabled). Refer to [Nightly builds](docs/DEVELOPMENT.md#nightly-builds).

USB access:

- Linux: the package installs a udev rule. Without the package, the flasher asks to install the rule. Alternatively, run the flasher as root.
- macOS: you do not have to install anything.
- Windows: the flasher asks to install Microsoft's WinUSB driver. For this, you must have administrator rights.

## First use

1. Put music on a microSD card with exFAT or FAT32.
2. Put the card into the player. The player adds the music to its library automatically.
3. Swipe down from the top edge to open the quick controls. Swipe right from the left edge to go back.

For the UI, the buttons, the settings, Wi-Fi, Bluetooth and the modes, refer to [docs/USAGE.md](docs/USAGE.md).

## Update

Use Wi-Fi on the player or the flasher app on a PC. Version 1.0.0 has no update over Wi-Fi. To update from 1.0.0, use the flasher app.

### Over Wi-Fi

1. Connect the player to Wi-Fi.
2. Go to Settings → About and tap **Version**.
3. Select the **Stable** or the **Nightly** channel.
4. Tap **Check for updates**. If there is a newer version, the player asks you to install it. **What's new** shows the changes in the new version.
5. Make sure that the battery level is more than 40 %, or connect the player to a charger or a PC.
6. Tap **Install**.
7. Wait until the player shows "Updated to …". Do not turn off the player during this time.

The player downloads the new version and restarts into it. Then the new version writes itself to the flash memory, and the player restarts again. If the new version does not start, the player goes back to the old version. For more information, refer to [Firmware update over Wi-Fi](docs/USAGE.md#firmware-update-over-wi-fi).

### Over USB

The player must run discfw in Player mode. You do not have to use mask-ROM mode.

1. Connect the player to the PC with the USB cable.
2. Start `discfw-flasher`.
3. Choose **Update**.
4. Choose the new image.

You can also use a terminal. To use a local image file, pass `--allow-unverified` and type `flash` at the prompt:

```sh
discfw-flasher update --allow-unverified discfw-VERSION.squashfs
```

The player starts the new image 1 time. Then it writes only the blocks that changed (`--latest` requires a release signing key).

## Back to stock (or saved backup)

1. Start `discfw-flasher`.
2. Choose **Restore from backup** (to restore a snapshot saved with `discfw-flasher backup DIR`, CLI: `discfw-flasher restore-backup DIR`) or **Restore stock firmware** (CLI: `discfw-flasher restore-stock --zip FILE`).
3. Do steps 6–9 of [Install](#install).

The flasher finds the stock version of the player's kernel (V2.57 or V2.73) and downloads FiiO's update file for that version from `fiio-firmware.fiio.net`. Then it writes FiiO's original root file system. Your stock settings stay. The discfw folder `/usr/data/discfw` also stays, and the stock firmware ignores it.

## Status

| Feature | Stock V2.57 | discfw |
|---|---|---|
| Formats | MP3, FLAC, WAV, AIFF, ALAC, AAC, Ogg Vorbis, APE, WavPack, WMA | the same, and Opus, MP2, MKA |
| DSD (DSF, DFF), SACD ISO, DTS | yes | no |
| CUE sheets | file or embedded | file or embedded, also sheets with errors and old Windows encodings |
| Track start, skip | in 1 s steps | 30–50 ms at the same rate |
| Gapless | setting, with glitches | always |
| Crossfade | no | 0–12 s; an option for gapless tracks in an album; MixRamp |
| ReplayGain | track, album | track, album, auto |
| Play order, resume, play through folders | yes | yes |
| Lyrics | LRC (file or tag), online lyrics | LRC, synced tags, plain text, RTF and HTML, album documents, many encodings; from the microSD card only |
| Covers | from the microSD card, online | from the microSD card |
| Gain (high, low) | yes | no |
| Filter, balance, DRE, volume limit | yes | yes |
| Equalizer | 10 presets, 10 user presets with 10 bands | AutoEQ files, your own presets with 20 parametric filters and 10 bands, a preset for each output and each set of headphones |
| S/PDIF out (3.5 mm) | yes | yes |
| External USB DAC | "USB AUDIO" mode | the output moves to it when you connect it; the DAC's own volume and buttons; also through a USB hub |
| Library | songs, artists, albums, genres, favorites | songs, artists, albums, genres, composers, years, recently added, hi-res |
| Search | no | yes |
| Favorites | yes | no; use playlists |
| Playlists | yes, M3U import and export | yes, MPD playlists; M3U import from the card, with paths from a computer or a phone adjusted; no export |
| Delete files on the microSD card | yes | no; discfw mounts the card read-only |
| Languages | 10 | English |
| Now playing | cover, vinyl, minimal | no cover, static, rotating, vinyl; 9 accent colors |
| Lock screen | 5 themes, own image | time, date, song, cover, battery; show or hide each item; |
| Font size, rotation, brightness | yes | yes |
| Buttons | volume buttons: volume or track, for each push type | each button, push type and screen state; an option to lock the Play button and the volume buttons on the lock screen |
| Charge limit | 80 % | 50–100 %, skip 1 time; charge current, temperature limit |
| Power profiles | no | saver, balanced, performance, custom: timeouts, idle power-off, Wi-Fi, Bluetooth and DAC off when not in use |
| Sleep timer, idle power-off, low-battery power-off | yes | yes |
| Bluetooth headphones: codecs | SBC, AAC, LDAC | SBC up to XQ+, AAC, aptX, aptX HD, LDAC, Opus; a codec for each set of headphones |
| Bluetooth: absolute volume, headphone buttons | yes | yes; absolute volume is a setting |
| Bluetooth: headphone battery | no | yes |
| Bluetooth receiver (phone → player) | SBC, AAC, LDAC | SBC, AAC, aptX, aptX HD |
| USB storage | yes | yes |
| USB DAC mode | PCM, DSD (DoP) | PCM |
| AirPlay receiver | yes | AirPlay 2 |
| RTP receiver (Linux PC with PipeWire) | no | yes, 24-bit, 44.1–192 kHz |
| DLNA, Roon Ready, QPlay | yes | no |
| Phone app | FiiO Control | any [MPD client](https://musicpd.org/clients) |
| SSH, SFTP | no | yes |
| Date and time | manual, NTP, time zone from the IP address | manual, NTP, time zone list |
| Firmware update | online or from the microSD card | over Wi-Fi from GitHub (stable or nightly), or over USB (flasher app) |
| Reset | factory reset | reset all settings |
| Root shell, own scripts | no | yes |

## How it works

discfw replaces only the root file system (`mtd2`). The boot loader and the kernel stay FiiO's.

```mermaid
%%{init: {"flowchart": {"wrappingWidth": 320}}}%%
flowchart TD
    power(["Power on: hold Power for 1 s"]) --> rom["Mask ROM in the SoC"]
    rom -. "Volume Down held, USB connected" .-> maskrom["Mask-ROM mode:<br/>waits for the flasher on USB"]
    rom --> loader["FiiO boot loader (mtd0)<br/>starts the RAM, shows the logo"]
    loader -. "mtd5 asks for recovery" .-> recovery["FiiO recovery system<br/>(mtd3, mtd4)"]
    loader --> kernel["FiiO Linux 4.4 kernel (mtd1)<br/>mounts the discfw image (mtd2)<br/>read-only as /"]
    kernel --> linuxrc["/linuxrc"]
    linuxrc -. "trial image set<br/>by an update" .-> trial["boots the trial image<br/>from mtd7, 1 time"]
    linuxrc --> init["BusyBox init"]
    trial --> init
    init --> rcs["Start scripts<br/>/etc/init.d/S*, in sequence"]
    rcs --> services["Services<br/>init restarts each service that stops"]
    services --> ui(["The UI is on the screen<br/>approximately 5 s after the kernel starts"])
```

For more information, refer to [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md#design).

## Blobs and stock firmware

discfw is built from source code. These parts from FiiO are the exceptions:

- **Parts on the player that discfw never writes:** the boot loader (`mtd0`), FiiO's Linux 4.4.94 kernel (`mtd1`) and the recovery system (`mtd3`, `mtd4`).
- **Parts that discfw reads at boot from the recovery system (`mtd4`, FiiO firmware):**
  - 4 kernel modules: `soc_msc.ko` (microSD card), `bcmdhd.ko` (Wi-Fi), `utils.ko` and `soc_utils.ko` (helpers).
  - The Broadcom Wi-Fi firmware `fw_bcm43438a1.bin` and board calibration `nvram_ap6212a.txt`.
  - The Bluetooth patch file `BCM4343A1_001.002.009.1026.1055.hcd`.

  The image does not contain these parts. discfw checks each file by SHA-256 before it loads it. The installers write discfw only to a player that has FiiO's recovery system.

The kernel and the modules are GPL, but their source code is not available from FiiO [at this time](https://www.head-fi.org/threads/echoes-of-time-snowsky-disc-pure-audio-player-is-officially-released.979352/page-22#post-19294162). The radio firmware is closed-source code from Broadcom.

## diskOS and discfw

[diskOS](https://github.com/b0hemia/diskOS) is a different open project for the same player. Without diskOS, discfw is not possible. Thanks to the diskOS authors for:

- The mask-ROM write chain: `usbboot`, the GPL SPL that starts the RAM, the NAND writer, and the V2.57 check before each write. The flasher app uses the SPL.
- The list of official FiiO update files and their hashes, the first hardware notes, and the diskOS Dev image. This image gave the first root shell on this player.

| | diskOS | discfw |
|---|---|---|
| Kernel | FiiO stock 4.4 | FiiO stock 4.4 (goal: mainline 7.4) |
| Root file system | FiiO stock, with a small patch | its own, built from source code with Buildroot |
| Player engine | FiiO's stock `mq_player` | MPD |
| UI | new UI (replaces `mq_ui`) | new UI (`discui`) |
| Writes | only `mtd2`, with the V2.57 check | only `mtd2`, with a V2.57 or V2.73 check, with its own writer (flasher app) |
| Notable features | its own library database, AirPlay receiver, Cast and AirPlay sender, Last.fm, themes, signed app updates | MPD library, SSH and SFTP, MPD over the network, root shell, charge limit |
| Installer | GUI and CLI for Linux, macOS, Windows | the same (flasher app) |

The 2 projects keep FiiO's kernel and write only `mtd2`. Thus, you go back to the stock firmware in the same way from each of them. diskOS keeps as much of the stock system as possible, also FiiO's audio engine. discfw replaces all of the user space, also the audio engine. This gives control of latency and behavior, and features that the stock firmware cannot have.

## Documentation

- [docs/USAGE.md](docs/USAGE.md): the UI, buttons, settings, crossfade, Wi-Fi, firmware update over Wi-Fi, Bluetooth, SSH, MPD, USB modes, battery and commands.
- [docs/HARDWARE.md](docs/HARDWARE.md): the chips, buses, pins, NAND, boot chain and mask-ROM mode.
- [docs/STOCK_KERNEL.md](docs/STOCK_KERNEL.md): how discfw uses the stock kernel, the kernel bugs and their workarounds, and the blob list.
- [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md): the build, the write with scripts, the source layout, the flash partitions and the design. Also: nightly builds, tests without a write to the NAND, the PC build, tests on the player, and the roadmap.
- [docs/BATTERY.md](docs/BATTERY.md): the battery current of the stock firmware and of discfw, and why the stock firmware uses more current.
- [docs/MAINLINE.md](docs/MAINLINE.md): the Linux 7.4 port (`make MAINLINE=1`), not released.
- [flasher-app/README.md](flasher-app/README.md): `discfw-flasher`, the flasher app for the PC, and its mask-ROM writer.

## License

The files of discfw are under the GNU General Public License v3.0 or later ([LICENSE](LICENSE)). Each patch in `patches/` has the license of the project that it changes. Downloaded parts keep their own licenses. `make br-legal-info` lists them.

Bug reports and pull requests are welcome. Do a test of each change on a real player, and tell us how you did the test. `scripts/host-test --container` runs the unit, UI and crawl tests on a PC, the same as CI ([DEVELOPMENT.md](docs/DEVELOPMENT.md#pc-tests)).
