# Sorane Community Preset Packs (`sorane-preset-pack/v1`)

Shareable `.sorane-pack` JSON files allow Sorane Disc users to export, inspect, preview, and apply curated Sky, display, lock screen, playback, audio filter, library, and power-profile preferences through `discfw-flasher` over Wi-Fi/SSH — **without ever exporting secrets or executing arbitrary commands**.

## Schema (`sorane-preset-pack/v1`)

```json
{
  "schema": "sorane-preset-pack/v1",
  "name": "Tokyo Dusk Minimal",
  "author": "Sorane Community",
  "description": "Warm violet-amber dusk sky, dark Open Sky UI, vinyl cover spin, and gentle 2 s crossfade.",
  "created_at": "2026-12-31T16:00:00Z",
  "sky_preset": "tokyo-dusk",
  "settings": {
    "ui.theme": "opensky-dark",
    "ui.accent": "amber",
    "ui.brightness": "18",
    "ui.cover_mode": "vinyl",
    "audio.filter": "slow_pc"
  }
}
```

### Top-Level Fields

| Field | Required | Constraints |
|---|---|---|
| `schema` | Yes | Must be `"sorane-preset-pack/v1"`. |
| `name` | Yes | Non-empty UTF-8 string, max 80 chars; no control chars, path separators, `..`, or shell metacharacters. |
| `author` | Yes | Non-empty UTF-8 string, max 80 chars; no control chars, path separators, `..`, or shell metacharacters. |
| `description` | No | UTF-8 string, max 512 chars; no control chars, `\\`, or `..`. |
| `created_at` | No | ISO-8601-style timestamp, max 40 chars (`[A-Za-z0-9-:+.]+`). |
| `sky_preset` | No | One of `default`, `tokyo-dusk`, `alpine-dawn`, `nordic-snow` (from `sky_preset.rs`). |
| `settings` | Yes | JSON object mapping allowlisted keys to canonical string values. Pack must contain at least one setting or a `sky_preset`. |

Unknown top-level fields are rejected. Total `.sorane-pack` file size is capped at **256 KiB** (`262144` bytes).

## Exact Setting Key Allowlist

All keys, types, and ranges below are verified against `src/common/settings_schema.c`:

### Display & Theme
- `ui.brightness`: int `1..=40` (default `"30"`)
- `ui.rotation`: enum `0 | 90 | 180 | 270` (default `"0"`)
- `ui.font`: enum `small | medium | large` (default `"medium"`)
- `ui.theme`: enum `discfw-dark | opensky | opensky-light | opensky-dark` (default `"opensky"`)
- `ui.accent`: enum `theme | teal | cyan | blue | purple | pink | red | orange | amber | green` (default `"theme"`)
- `ui.cover_mode`: enum `none | static | rotating | vinyl` (default `"static"`)
- `ui.anim_fps`: int `4..=30` (default `"12"`)
- `ui.start_screen`: enum `last | home | folders | nowplaying` (default `"last"`)
- `ui.index`: bool `"0" | "1"` (default `"1"`)
- `ui.marquee`: enum `all | active | off` (default `"active"`)
- `ui.lyrics_awake`: bool `"0" | "1"` (default `"0"`)
- `saver.idle`: enum `0 | 60 | 120 | 300` (default `"0"`)
- `ui.back_px`: int `30..=120` (default `"60"`)
- `ui.edge_px`: int `12..=48` (default `"24"`)

### Lock Screen
- `lock.enabled`: bool `"0" | "1"` (default `"1"`)
- `lock.song`: bool `"0" | "1"` (default `"1"`)
- `lock.cover`: bool `"0" | "1"` (default `"0"`)
- `lock.time`: bool `"0" | "1"` (default `"1"`)
- `lock.date`: bool `"0" | "1"` (default `"1"`)
- `lock.battery`: bool `"0" | "1"` (default `"1"`)
- `lock.unsynced`: enum `hide | mark | show` (default `"mark"`)
- `lock.buttons`: bool `"0" | "1"` (default `"0"`)

### Playback & Crossfade
- `play.order`: enum `seq | random | noloop | single | once` (default `"seq"`)
- `play.resume`: enum `off | song | position` (default `"position"`)
- `play.recursive`: bool `"0" | "1"` (default `"0"`)
- `play.listen_recording`: bool `"0" | "1"` (default `"1"`)
- `play.through_folders`: bool `"0" | "1"` (default `"1"`)
- `play.replaygain`: enum `off | track | album | auto` (default `"off"`)
- `play.crossfade`: int `0..=12` (default `"0"`)
- `play.crossfade_skip_album`: bool `"0" | "1"` (default `"0"`)
- `play.mixramp`: bool `"0" | "1"` (default `"0"`)
- `play.mixramp_db`: int `-40..=0` (default `"-17"`)
- `play.sleep_action`: enum `pause | poweroff` (default `"pause"`)
- `pl.group`: enum `none | album | folder | both` (default `"album"`)

### Audio & DAC Filter
- `audio.vol_step`: int `1..=10` (default `"2"`)
- `audio.vol_max`: int `10..=100` (default `"100"`)
- `audio.dac_range`: int `30..=120` (default `"80"`)
- `audio.balance`: int `-20..=20` (default `"0"`)
- `audio.filter`: enum `fast_ll | slow_ll | slow_pc | fast_pc | nos | wideband` (default `"fast_ll"`)
- `audio.dre`: bool `"0" | "1"` (default `"0"`)
- `audio.pause_bt_loss`: bool `"0" | "1"` (default `"1"`)
- `audio.pause_jack_out`: bool `"0" | "1"` (default `"1"`)
- `eq.bt_per_device`: bool `"0" | "1"` (default `"1"`)

### Library Display
- `lib.artist_tag`: enum `artist | albumartist` (default `"albumartist"`)
- `lib.playlist_sort`: enum `folder | tags` (default `"folder"`)
- `lib.hidden`: bool `"0" | "1"` (default `"0"`)
- `lib.history`: bool `"0" | "1"` (default `"1"`)

### Power Profile Selection & Display Timers
- `power.battery`: enum `saver | balanced | performance | custom` (default `"balanced"`)
- `power.charger`: enum `saver | balanced | performance | custom` (default `"performance"`)
- `power.{saver,balanced,performance,custom}.dim_s`: int `0..=600`
- `power.{saver,balanced,performance,custom}.off_s`: int `0..=3600`
- `power.{saver,balanced,performance,custom}.anim`: bool `"0" | "1"`

## Rejected Secrets & Non-Allowlisted Keys

Preset packs **never** read, export, or import:
- Passwords, keys, tokens, PINs: `net.ssh_password`, `net.mpd_password`, `ssh/*`, `authorized_keys`, `wifi/wpa_supplicant.conf`, `psk`, scrobbler API/session keys, web-remote PINs/tokens.
- Device identity & network services: `net.airplay_name`, `net.rtp_name`, `net.mpd`, `net.ssh`, `net.rtp_*`, `wifi.enabled`, `bt.*`, `weather.*`, MAC addresses.
- Update & hardware safety limits: `ota.*`, `mtd*`, `battery.*` (`battery.limit`, `battery.temp_max`, etc.), `power.lowbat_*`.
- Locale / language / hardware-cap-gated / local file reference keys: `ui.language`, `time.*`, `lyrics.online`, `audio.spdif`, `eq.jack35`/`eq.jack44`/`eq.spdif`/`eq.bt`/`eq.usb` (local EQ file IDs).

## Safety Rules

1. **Strict parser & path safety:** Rejects files > 256 KiB, NUL bytes, ASCII control chars, shell metacharacters, `..` / `/` / `\` in keys/values, and symlinks (`symlink_metadata`).
2. **No raw shell interpolation:** Live updates use `discfw set <quoted-key> <quoted-value>` with allowlisted tokens quoted via `posix_shell_quote`. Fallback `/usr/data/discfw/settings` writes stream bytes via `RemoteShell::stream_upload` and verify `wc -c` + `sha256sum` before `chmod 0600` + `mv -f`, preserving existing device secrets untouched. Sky presets reuse `sky_preset::apply_sky_preset_with_shell`.
3. **Preview before apply:** Users must run **Preview diff** against the target Disc and explicitly confirm the diff checkbox before **Apply pack** becomes enabled.
4. **Pre-apply backup & rollback:** Enabled by default using `settings_backup::backup_settings_with_shell` into `<app-data>/settings-backups/preset-pack-<timestamp>`. If backup fails, apply aborts before touching the Disc. Users can roll back both settings and the previous Sky preset in one click.

## Pending Verification Commands (not yet run — coding-only pass)

```sh
# From flasher-app/
cargo test
cargo build --release
DISCFW_SCREENSHOT_DIR=/tmp/flasher-shots cargo test -p discfw-flasher -- --ignored render_ui_screenshots
```

Real-Disc SSH verification (when connected to a Disc running Sorane Next):
1. Open **Community Preset Packs**, pick **Tokyo Dusk Minimal**, run **Preview diff**, and confirm the diff matches `discfw list`.
2. Enable pre-apply backup, confirm diff, click **Apply pack**, and verify `ui.theme`, `ui.accent`, and `/usr/data/discfw/sky.preset` update while `net.ssh_password` remains intact.
3. Click **Rollback last pack** and verify previous settings and Sky preset are restored.
4. Click **Export from Disc…** and verify the saved `.sorane-pack` JSON contains zero secret keys.
