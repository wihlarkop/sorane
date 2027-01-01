# Sorane Wrapped — Offline Listening Recap

Sorane Wrapped (`v1.21`) provides a 100% offline listening recap inside `discui` (`Settings → Library → Sorane Wrapped`), reading the real listening history logs written by `discsys` (`src/discsys/listen.c`).

## Input Format

Listening logs live on the SD card under `<disc_music_root()>/.discfw/listening/YYYY-MM.tsv` (on device: `/media/sd/.discfw/listening/YYYY-MM.tsv`).

Each line contains 7 tab-separated columns:

| Col | Field | Notes |
| --- | --- | --- |
| 1 | `started` | Unix timestamp (seconds) when playback began (`tm_year + 1900 >= 2024`) |
| 2 | `seconds` | Seconds listened during this play (`>= 5`) |
| 3 | `counted` | `1` when `duration > 30 && seconds >= min(duration / 2, 240)`, else `0` |
| 4 | `track_uri` | Track URI (never exported to Wrapped JSON or SVG) |
| 5 | `track_artist` | Artist tag (may be empty) |
| 6 | `track_album` | Album tag (may be empty) |
| 7 | `track_title` | Track title (falls back to URI basename if empty) |

Malformed, truncated, pre-2024, or overlong (`>= 2048` bytes) lines are skipped without crashing or corrupting subsequent rows. Uncounted skips (`counted == 0`) contribute to `total_seconds` and peak-hour statistics, while `total_plays` and Top 5 rankings count only `counted == 1` rows.

## Memory & Storage Bounds

Designed for the FiiO SNOWSKY DISC memory envelope (`117.5 MiB` usable RAM, no swap):

- **Streaming I/O:** TSV files are read line-by-line into a single fixed `2048`-byte buffer (`WRAPPED_LINE_MAX`), draining overlong lines cleanly without `getline()` heap growth.
- **Bounded Top-N Tables:** Artists, albums, and tracks each use a fixed `256`-slot (`WRAPPED_TABLE_CAP`) Space-Saving workspace allocated during `wrapped_aggregate_dir()` and freed before returning (~190 KiB transient peak; `struct wrapped_summary` keeps only the final Top 5 items).
- **Fixed Streak Bitset:** Daily listening activity uses a `4 KiB` (`32,768`-bit) bitset covering `2024-01-01` through `2113-09-14` via integer civil-day math.
- **Unset Clock Safety:** When `tm_year + 1900 < 2024`, `This Month` and `This Year` report `clock_unset = true` (`SOR_UNAVAILABLE`) cleanly while `All Time` remains fully usable; `scr_wrapped` automatically opens on `All Time` when the clock is unset.
- **Atomic SD Export:** `wrapped_export_sd()` checks `card_present()`, acquires write access with `disc_card_writable()` / `disc_card_restore()`, verifies `statvfs()` headroom (`>= 64 KiB`), and writes each file via `<path>.tmp` (`fopen(..., "wbx")` + `fflush` + `fsync` + `fclose` + `rename` + parent dir `fsync`).

## Secret-Free Export & Escaping

Exports are written to `/media/sd/.discfw/wrapped/` as:

- `wrapped-YYYY-MM.json` / `wrapped-YYYY.json` / `wrapped-all-time.json`
- `wrapped-YYYY-MM.svg` / `wrapped-YYYY.svg` / `wrapped-all-time.svg` (`600x600` standalone SVG card with zero external fonts, scripts, or network references)

All dynamic artist/album/title strings are strictly escaped:

- **JSON (`wrapped_escape_json`):** Escapes `"`, `\`, `\b`, `\f`, `\n`, `\r`, `\t`, and control bytes (`< 0x20` or `0x7F`) as `\u00xx`.
- **XML/SVG (`wrapped_escape_xml`):** Strips invalid XML 1.0 control characters and escapes `&`, `<`, `>`, `"`, `'`, with UTF-8-safe truncation so multibyte characters are never split mid-sequence.
- **Zero Secrets:** Track URIs, Wi-Fi/Bluetooth addresses, hostnames, and credentials are never included in exported JSON or SVG files.

## UI Layout & Themes

`src/discui/scr_wrapped.{h,c}` renders a 5-slide carousel (`Overview`, `Top Artists`, `Top Albums`, `Top Tracks`, `Your Vibe`) inside a `264x188` safe-area card on the `360x360` round panel with:

- `Month` / `Year` / `All` period toggle pills
- Horizontal swipe gestures and `<` / `>` buttons with progress dots
- `Export` button with explicit status toast and inline outcome message
- Graceful empty-state and unset-clock views
- Frosted glass + live sky backdrop (`opensky_sky_create_no_orb`) on **Open Sky**, and crisp dark cards on **`discfw-dark`**
- Indonesian translations mirrored in `src/discui/lang/id.tsv`

## Pending Verification (Not Yet Executed in This Coding-Only Pass)

Run on a Linux host or GitHub Actions CI before device installation:

```sh
# 1. Host unit tests (including test_wrapped under ASan + UBSan)
scripts/host-build test
scripts/host-test --container unit

# 2. Full headless discui build & UI suite (captures screenshots in output/host-test/)
scripts/host-build discui
scripts/host-test --container ui

# 3. Real-device checks (after CI build & explicit owner gate sign-off):
#    - Verify Settings -> Library -> Sorane Wrapped renders cleanly on Open Sky & discfw-dark
#    - Tap Export on an SD card with listening history under /media/sd/.discfw/listening/
#    - Confirm /media/sd/.discfw/wrapped/wrapped-*.json and .svg are readable and valid
```
