# On-Device Backup & Restore + Universal Playlist Export (`v1.18`)

Sorane Next provides secret-free on-device backup, integrity verification, restore, and portable `.m3u8` playlist export to the SD card via `discsys` (`src/discsys/backup.c`), `soranectl` (`src/soranectl/main.c`), and the Disc Settings UI (`Settings -> System -> Backup & restore…`).

## Directory layout on SD card

Backups are stored under `$DISC_MUSIC_ROOT/.discfw/backups/<timestamp>/` (default `/media/sd/.discfw/backups/YYYYMMDD-HHMMSS/`):

```text
/media/sd/.discfw/backups/20261231-235959/
├── manifest.tsv          # schema=1, timestamp, created_utc, file <rel> <bytes> <sha256>
├── settings.tsv          # allowlisted non-secret settings only
├── sorane.state          # favorites, play history, bookmarks, playlist metadata (if present)
└── playlists/
    └── <name>.m3u8       # portable UTF-8 #EXTM3U playlists with /media/sd-relative paths
```

Portable playlist exports (`soranectl backup export` or `Export playlists (.m3u8)` in UI) are written to `/media/sd/Playlists/<name>.m3u8`.

## Retention & SD card safety

- **Read-only SD remounting:** All SD card writes use `disc_card_writable()` / `disc_card_restore()` (`src/common/cardio.c`) so the SD card is remounted read-write only for the duration of the operation and restored to read-only afterward.
- **Free space check:** `statvfs()` requires at least 2 MiB of free headroom before creating a backup or exporting playlists.
- **Atomic staging:** Backups are written to `.tmp-<timestamp>`, `fsync`ed, and atomically renamed to `<timestamp>`.
- **Bounded retention:** Up to **10** backups (`BACKUP_MAX_KEEP`) are retained; older backups beyond 10 are pruned after a successful new backup.

## Allowlisted settings & excluded secrets

`src/discsys/backup.c` uses an explicit `backup_settings_allowlist[]` table derived from `src/common/settings_schema.c`. Raw `/usr/data/discfw/settings` is **never** copied wholesale.

### Allowlisted settings

- **Display & UI:** `ui.language`, `ui.brightness`, `ui.rotation`, `ui.font`, `ui.theme`, `ui.accent`, `ui.cover_mode`, `ui.anim_fps`, `ui.start_screen`, `ui.index`, `ui.marquee`, `ui.lyrics_awake`, `saver.idle`, `ui.back_px`, `ui.edge_px`, `weather.enabled`, `weather.city`
- **Lock screen & Time:** `lock.enabled`, `lock.song`, `lock.cover`, `lock.time`, `lock.date`, `lock.battery`, `lock.unsynced`, `lock.buttons`, `time.zone`, `time.24h`, `time.ntp`
- **Update channel:** `ota.channel`
- **Playback & Library:** `play.order`, `play.resume`, `play.recursive`, `play.listen_recording`, `play.through_folders`, `play.replaygain`, `play.crossfade`, `play.crossfade_skip_album`, `play.mixramp`, `play.mixramp_db`, `play.sleep_action`, `pl.group`, `pl.sort_presets`, `lib.scan`, `lib.scan_after_usb`, `lib.artist_tag`, `lib.playlist_sort`, `lib.hidden`, `lib.history`, `lyrics.online`, `lib.cue_charset`, `lyrics.charset`
- **Audio & EQ:** `audio.vol_step`, `audio.vol_max`, `audio.dac_range`, `audio.balance`, `audio.filter`, `audio.dre`, `audio.spdif`, `audio.pause_bt_loss`, `audio.pause_usb_loss`, `audio.pause_jack_out`, `eq.jack35`, `eq.jack44`, `eq.spdif`, `eq.bt`, `eq.usb`, `eq.bt_per_device`
- **Power, Battery & Keys:** `power.battery`, `power.charger`, `power.{saver,balanced,performance,custom}.{dim_s,off_s,idle_off_min,wifi_idle_min,bt_idle_min,dac_off_s,anim}`, `power.lowbat_warn`, `power.lowbat_off`, `power.lowbat_mv`, `battery.limit`, `battery.resume_drop`, `battery.current`, `battery.temp_max`, `keys.double_ms`, `keys.long_ms`, `keys.repeat_ms`, `keys.power_long_ms`, `keys.seek_s`, `keys.{play,volup,voldown,power}.{short,double}.{on,off}`, `keys.{play,volup,voldown}.long.{on,off}`
- **Non-secret Network & Bluetooth:** `wifi.enabled`, `net.mpd`, `net.ssh`, `net.airplay_name`, `net.rtp_name`, `net.rtp_rates`, `net.rtp_buffer_ms`, `bt.enabled`, `bt.autoreconnect`, `bt.battery`, `bt.abs_volume`, `bt.sbc_quality`, `bt.ldac_quality`

### Strictly excluded secrets

- `net.ssh_password`, `net.mpd_password`
- `ssh/*`, `authorized_keys`, `wifi/*`, `wpa_supplicant.conf`, `scrobble.conf`
- Tokens, PINs, MAC addresses, OTA keys, and all `mtd0`–`mtd7` partitions

## Pre-flight restore validation rules

Before any live file in `/usr/data/discfw` is modified, `verify_backup_dir()` enforces:

1. Backup timestamp name is strictly `[A-Za-z0-9_-]+` (no `/`, `.`, or `..`).
2. Backup directory and `manifest.tsv` are not symlinks (`lstat` + `O_NOFOLLOW`).
3. `manifest.tsv` has `schema == 1` and at least one file entry.
4. Every listed relative path is confined to `settings.tsv`, `sorane.state`, or `playlists/<name>.m3u8` (no `..`, no `/`, no backslashes, no control chars).
5. Every file's `st_size` (`<= 16 MiB`) and `SHA-256` digest (`G_CHECKSUM_SHA256`) match `manifest.tsv`.
6. Every key in `settings.tsv` is in `backup_settings_allowlist[]`, exists in `set_lookup()`, and passes `set_normalize()`.
7. `sorane.state` (if present) starts with a valid `sorane_state ` header.
8. Every playlist URI in `playlists/*.m3u8` is relative to `/media/sd` with no `..` traversal, no URL schemes, and no control characters.

If any check fails, restore aborts immediately with `REJECTED` (or `UNAVAILABLE`) and leaves live state untouched.

## Explicit outcomes

- `DONE` (exit `0` in `soranectl`)
- `PARTIAL` (exit `3` in `soranectl`, e.g., `backup export` skipped unsafe entries)
- `REJECTED` (exit `1`, e.g., insufficient space, tampered checksum, non-allowlisted key, invalid path)
- `FAILED` (exit `1`, I/O or system error)
- `UNAVAILABLE` (exit `1`, SD card not mounted or read-only hardware lock)
- `UNKNOWN` (exit `2` in `soranectl`, timeout or socket disconnect mid-request)

## Pending verification commands

Run in Linux/Docker CI or on a real Disc after building:

```sh
# 1. Host unit & build checks (Docker / Linux)
scripts/host-test --container

# 2. UI harness screenshot verification (Docker / Linux)
# Navigate to Settings -> System -> Backup & restore… and capture screenshot

# 3. Real-Disc CLI verification over SSH/serial
soranectl backup create --json
soranectl backup list --json
soranectl backup verify <timestamp> --json
soranectl backup export --json
soranectl backup restore <timestamp> --json
```
