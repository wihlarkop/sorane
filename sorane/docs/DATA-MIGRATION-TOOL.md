# Sorane Next Data Migration Tool (`tools/sorane-migrate.py`)

`discfw` / Sorane Next does **not** read stock FiiO or legacy diskOS databases, playlists, or favorites (see [`MIGRATION-AND-RESTORE.md`](MIGRATION-AND-RESTORE.md)).
[`tools/sorane-migrate.py`](../../tools/sorane-migrate.py) converts exported legacy playlists, favorites, and optional EQ notes on your PC using **Python 3 stdlib only**, with **dry-run enabled by default**.

> [!IMPORTANT]
> Run this tool **before** switching the Disc off stock V2.73 + diskOS 1.3.0. Always inspect the dry-run report before passing `--apply`.

---

## 1. Export data from diskOS 1.3.0 / stock V2.73

Before flashing or switching firmware:

1. **Playlists (`.m3u` / `.m3u8`):** export playlists from diskOS / stock onto the microSD card (for example into `Playlists/` or `Export/`), then copy those files to a working folder on your PC (e.g., `./legacy-export/playlists/`).
2. **Favorites:** export your favorites list as a plain-text / `.m3u` / `.m3u8` list (one track path per line) or JSON array of strings / `{ "uri": ... }` objects (e.g., `./legacy-export/favorites.txt`).
3. **EQ notes (optional):** save a plain-text note of any stock `USER1`–`USER10` 10-band EQ settings you want to keep as reference (e.g., `./legacy-export/eq-notes.txt`). Legacy stock 10-band slots are **not** auto-converted into `discfw`'s 20-band PEQ / AutoEQ presets.
4. **Stock backup:** keep your existing diskOS stock backup safely offline on PC (see [`MIGRATION-AND-RESTORE.md`](MIGRATION-AND-RESTORE.md) §1–2).

---

## 2. Dry-run and verify against your SD card

Dry-run is the default — it writes **no files**:

```sh
python tools/sorane-migrate.py \
  --playlists ./legacy-export/playlists \
  --favorites ./legacy-export/favorites.txt \
  --eq-notes ./legacy-export/eq-notes.txt \
  --sd-root /path/to/mounted/sd \
  --out ./sorane-migrated
```

For machine-readable output or saving the report:

```sh
python tools/sorane-migrate.py \
  --playlists ./legacy-export/playlists \
  --favorites ./legacy-export/favorites.txt \
  --sd-root /path/to/mounted/sd \
  --format json \
  --report ./migration-report.json
```

### Handling legacy encodings and custom mount prefixes

- Input decoding defaults to `utf-8-sig` (UTF-8 with automatic BOM stripping).
- For legacy Shift-JIS, GBK/GB18030, or Windows-1252 playlists, pass `--encoding` or `--fallback-encoding`:

  ```sh
  python tools/sorane-migrate.py --playlists ./legacy-export --fallback-encoding gb18030
  ```

- Built-in stripped mount prefixes:
  - `/media/sd/`
  - `/mnt/sd/`
  - `/mnt/ext_sd/`
  - `/mnt/sdcard/`
  - `/run/sdfile/`
  - Windows drive roots (`X:\`, `X:/`)
  - `file://` URLs (including `file://localhost/...` and percent-decoding)
- Pass repeatable `--strip-prefix /custom/mount/` for any other absolute prefix.

### Reading verification statuses

| Status | Meaning |
|---|---|
| `kept` | Normalized to MPD-relative URI (no `--sd-root` provided). |
| `verified` | Exists at the exact path under `--sd-root`. |
| `case_mismatch` | Found under `--sd-root` only with different letter casing (matters on case-sensitive paths). |
| `missing` | Path is valid/normalized, but no file was found under `--sd-root`. Kept in output so you can review or fix manually. |
| `remote_skipped` | Remote stream URL (`http://`, `https://`, etc.) skipped because `discfw` is card-only for playback (`Report E §3`). |
| `traversal_rejected` | Relative `..` segments escape the music root; dropped for safety. |
| `unmapped` | Empty path or unrecognized absolute prefix; dropped and listed in the report. |

---

## 3. Apply atomically

Once the dry-run summary looks right, add `--apply`:

```sh
python tools/sorane-migrate.py \
  --playlists ./legacy-export/playlists \
  --favorites ./legacy-export/favorites.txt \
  --eq-notes ./legacy-export/eq-notes.txt \
  --sd-root /path/to/mounted/sd \
  --out ./sorane-migrated \
  --apply
```

All outputs are written atomically (temporary file in target directory, UTF-8 without BOM, LF line endings, `fsync()`, then `os.replace()`).

### Output formats

1. **Playlists (`<out>/playlists/<name>.m3u8`):**
   - UTF-8 without BOM, LF line endings.
   - Starts with `#EXTM3U`.
   - MPD-relative POSIX paths (forward slashes, no leading slash, normalized `.`/`..`).
   - Skips `#EXT*` directives except valid `#EXTINF:<duration>,<title>` lines attached to a kept track (orphaned `#EXTINF` lines for skipped/rejected entries are dropped).
   - Compatible with `libdisc`'s `m3u_read_entries()` / `m3u_import()` (`src/common/m3u.c`, `src/discui/plimport.c`).

2. **Favorites (`<out>/favorites.sorane_state`):**
   - Matches [`src/sorane/store.c`](../../src/sorane/store.c) (`SOR_STORE_VERSION = 1`) **byte-for-byte**.
   - Line 1 header: `sorane_state 1`
   - Record format: `fav\t<percent-escaped-uri>\t<added_at>` (`added_at` defaults to `0` when unknown from legacy exports).
   - **Percent-escaping contract** (`sw_put_escaped` / `unescape_field` in `store.c`): `%`, TAB (`0x09`), LF (`0x0A`), CR (`0x0D`), control bytes (`< 0x20`), and DEL (`0x7F`) are encoded as uppercase `%XX`; all other UTF-8 bytes pass through verbatim.
   - Store limits (`store.h`): `SOR_STORE_MAX_FAV = 4096`, `SOR_STORE_MAX_URI = 1024` (strictly `< 1024` bytes). Deduplicates entries while preserving order.

3. **EQ reference notes (`<out>/eq-notes.txt`):**
   - Preserves your raw notes with a header noting that stock 10-band EQ slots must be recreated manually in `discfw`'s EQ editor.

---

## 4. Import onto Sorane Next

1. **Playlists:**
   - Remember that `discfw` mounts the microSD card **read-only** in Player mode.
   - Switch the Disc to **USB Storage** mode (or use a card reader on PC) and copy `<out>/playlists/*.m3u8` into a folder on the microSD card (e.g., `Playlists/`).
   - Boot back into Player mode and let `plimport` auto-import playlists, or open **Playlists** and import them manually. Because URIs are already normalized MPD-relative paths, resolution is exact and fast.
   - Alternatively, over SSH/SFTP (if enabled), copy directly into `/usr/data/discfw/mpd/playlists/` (note `mpdc_list_len()` in `src/discui/mpdc.c:851` checks `<name>.m3u` first and falls back to MPD `playlistlength` for `.m3u8` / stored playlists).
2. **Favorites:**
   - Load `<out>/favorites.sorane_state` into `libsorane` via `sor_store_load()` (`src/sorane/store.c`), or optionally copy the URIs into a playlist named `Favorites.m3u8` if you want them visible inside unmodified `discfw` ("use playlists" per Report E §2).
3. **EQ notes:**
   - Recreate desired curves in `discfw`'s **Equalizer** screen (20 PEQ + 10 GEQ bands per output).

---

## 5. Self-test

Run the embedded unit tests (uses `tempfile.TemporaryDirectory`, touches no real files):

```sh
python -m py_compile tools/sorane-migrate.py
python tools/sorane-migrate.py --self-test
```
