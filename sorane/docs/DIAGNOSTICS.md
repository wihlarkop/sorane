# Sorane Diagnostics Dashboard & Secret-Free Bug Report Exporter (`v1.23`)

## Overview

`v1.23` adds a lightweight, read-only **Diagnostics** screen in `discui` (**Settings → System → Diagnostics**, `src/discui/scr_diag.{h,c}`), a `soranectl diag` CLI subcommand (`src/soranectl/main.c`), and a `discsys` telemetry collector & secret-free bug report exporter (`src/discsys/diag.c`).

## Collected Telemetry (Strict Allowlist)

Only safe, non-identifying health metrics are collected:

| Category | Metrics | Source |
|---|---|---|
| **Firmware & System** | `version`, `kernel` (`uname -r`), `uptime_s`, boot `mode` | `/etc/discfw-release` (`DISC_RELEASE`), `uname()`, `sysinfo()`, `mode_name()` |
| **Memory** | `MemTotal`, `MemAvailable`, `MemFree`, `HighAtomic`, `Usable_kB` | `/proc/meminfo`, `/proc/pagetypeinfo` |
| **Process RSS** | `VmRSS` (KiB) for `mpd`, `discd`, `discsys`, `discui` | `/proc/<pid>/comm` and `/proc/<pid>/status` |
| **Storage** | Free / total bytes for `/usr/data` (`disc_data_path(".")`) and `/media/sd` (`disc_music_root()`, when mounted) | `statvfs()` |
| **Battery & Thermal** | Charge %, voltage (mV), current (mA), temperature (0.1 °C), state, `vbus`, `stage`, `powered`, `profile` | Read-only `sys.bat` (populated by `discd` watch; never writes sysfs) |
| **Services** | Up/down state for `mpd`, `discd`, `discsys`, `discui`, `wifi` (connected/disconnected), `bluetooth` (connected/on/off) | `mpdc_connected()`, `server_ui_connected()`, `wifi_link()` (SSID/IP scrubbed immediately), `sys.bt_dev` (boolean only) |
| **Recent Warnings** | Up to 24 bounded (`192`-byte) redacted `LOG_WARNING`+ lines | In-process `discsys` `logmsg()` ring buffer (with `/var/log/messages` tail fallback) |

## Privacy & Redaction Rules

1. **Excluded files & devices:** Never reads or dumps `/usr/data/discfw/settings`, `wpa_supplicant.conf`, `authorized_keys`, `scrobble.conf`, `mtd0`–`mtd7` (especially `mtd6`), `/dev/cs43131*`, or SD music directory listings / song filenames.
2. **Never emitted in UI or reports:** Wi-Fi SSIDs, PSKs, MPD/SSH passwords, tokens, PINs, IP addresses, hostnames, MAC addresses, or track titles/URIs.
3. **Defense-in-depth `diag_redact_line()` filter:** Every warning line is passed through `diag_redact_line()` on insertion and again before export:
   - `XX:XX:XX:XX:XX:XX` / `XX-XX-XX-XX-XX-XX` → `[MAC]`
   - Sensitive key-value pairs (`psk`, `wpa_psk`, `pass`, `password`, `passwd`, `ssid`, `apssid`, `rtpssid`, `token`, `pin`, `secret`, `auth`, `bearer`, `api_key`, `apikey`, `key`, `authorized_keys`, `scrobble`) → `<key>=[REDACTED]`
   - URL userinfo (`scheme://user:pass@host`) → `scheme://[REDACTED]@host`
   - SD card non-`.discfw` paths (`<music_root>/<...>`) → `<sd>/[PATH]`
   - Control characters (`< 0x20`, `0x7f`) normalized to spaces; no shell execution (`system`/`popen`) is ever used.

## Export Format, Size Cap & Atomic SD Write

- **Destination:** `/media/sd/.discfw/diag/sorane-diag-<YYYYMMDD-HHMMSS>.txt` (or `sorane-diag-boot-<uptime_s>.txt` if wall clock is unset; respects `DISC_MUSIC_ROOT`).
- **Size cap:** Strictly bounded at **64 KiB** (`65536` bytes), appending `[truncated at 64 KiB cap]` if exceeded.
- **Headroom & atomicity:** Uses `disc_card_writable()` / `disc_card_restore()`, verifies at least **256 KiB** free via `statvfs()`, writes to `.sorane-diag-<ts>.tmp`, calls `fsync()` on the file, `rename()`s atomically, and `fsync()`s the directory fd.

## Explicit Outcomes

- `DONE` (`soranectl` exit `0`): All telemetry collected (and report exported if requested).
- `PARTIAL` (`soranectl` exit `3`): Core telemetry/export succeeded, but one or more optional subsystems (e.g., battery or SD card) were unavailable.
- `UNAVAILABLE` (`soranectl` exit `1`): Export requested when SD card is not mounted.
- `FAILED` (`soranectl` exit `1`): Invalid usage, `discsys` unreachable, insufficient SD space, or I/O error.
- `UNKNOWN` (`soranectl` exit `2`): Timeout or disconnect mid-request in `soranectl diag`.

## Pending Verification

> **Note:** Coding-only task — no builds, tests, or device runs were executed in this session.

1. **Host tests & static/unit verification (Linux/Docker):**
   - `scripts/host-test --container`
   - Unit-test `diag_redact_line()` against synthetic secrets (PSK, SSID, `MPD_HOST` password, MAC address, Bearer token, `/media/sd/Artist/Track.flac`) and verify 64 KiB cap + atomic export under `DISC_MUSIC_ROOT`.
2. **UI verification (both `opensky-light`/`opensky-dark` and `discfw-dark`):**
   - Navigate **Settings → System → Diagnostics**, verify 2 s refresh pauses when screen is off or navigated away, and capture UI screenshots.
   - Trigger **Export bug report** and verify toast + exact saved filename under `<sd>/.discfw/diag/`.
3. **Real-device verification (FiiO Snowsky Disc, V2.73):**
   - Verify live battery % / mV / mA / thermal (°C) readings and `soranectl diag --json` / `soranectl diag --export` on hardware.
