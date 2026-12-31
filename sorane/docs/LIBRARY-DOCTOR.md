# Flasher Library Doctor (`discfw-flasher`)

**Library Doctor** is a read-only local music library auditor built into `flasher-app` (`discfw-flasher-core::library_doctor` and the **Library Doctor** companion screen in `flasher.slint`). It inspects a PC music folder or mounted microSD card before syncing to the FiiO SNOWSKY DISC (`117.5 MiB` usable RAM, no swap, FAT32/exFAT + MPD).

> [!IMPORTANT]
> **Audit / dry-run is always the default.** Library Doctor never deletes audio files, never modifies audio tags, and never resizes cover files without explicit user confirmation.

---

## 1. Checks Performed

### 1.1 Oversized Cover Art
Large cover images slow down album-art decoding and put unnecessary pressure on the Disc's `117.5 MiB` RAM budget.
- **Standalone images:** Scans `.jpg`, `.jpeg`, `.png`, `.webp`, `.gif`, and `.bmp` files using lightweight header inspection (reads only image header / JPEG marker segments, never decodes full pixel buffers during audit). Flags images exceeding **800×800 px** or **1 MiB**.
- **Embedded art:** Inspects FLAC `PICTURE` blocks, ID3v2 `APIC`/`PIC` frames, MP4/M4A `covr` atoms, and Ogg/Opus `METADATA_BLOCK_PICTURE` comment lengths in bounded read-only passes, flagging embedded art exceeding **800×800 px** or **1 MiB** (informational / report-only; audio files are never rewritten).
- **Opt-in resize helper:** Only recognized standalone cover filenames (`cover`, `folder`, `front`, `album`, `albumart`, `albumartsmall`, `art`, `jacket`, `poster`, `disc`, `cd`, `thumb` with `.jpg`/`.jpeg`/`.png`) are eligible for resizing.

### 1.2 Broken / Mojibake / Missing Tags & Path Hygiene
Supports read-only bounded header inspection for `.flac`, `.mp3` (ID3v2.2/v2.3/v2.4 + ID3v1 fallback), `.m4a` (`moov/udta/meta/ilst`), `.ogg`/`.opus` (Vorbis comments), `.wv`, and `.ape` (APEv2), plus path checks for `.wav` and `.aiff`/`.aif`:
- **Missing metadata:** Missing `title`, `artist`, or `album` on tagged audio formats (`.wav` / `.aiff` are skipped for missing-tag warnings to avoid noise on untagged recordings).
- **Encoding & mojibake:**
  - `U+FFFD` replacement characters and invalid UTF-8 / UTF-16 surrogate pairs.
  - C1 / Windows-1252 control codepoints (`U+0080..=U+009F`).
  - UTF-8 multi-byte sequences stored inside ISO-8859-1 (`enc = 0`) ID3v2 frames.
  - Common UTF-8-as-Latin-1/CP1252 (`Ã©`, `â€™`, `ãƒ`, `Ð...`) and mixed half-width katakana + Latin-1 Shift-JIS mojibake patterns.
- **Path & filename hygiene:**
  - Control characters anywhere in relative path or tag values.
  - FAT32/exFAT-unsafe characters (`< > : " | ? *`) or trailing spaces/dots in path segments.
  - Overly long relative paths (`> 240 B`) or filenames (`> 200 B`).
  - `0`-byte audio files.

### 1.3 Duplicate Audio Files (Report-Only)
- **Exact duplicates:** Buckets audio files by non-zero file size, computes a bounded **64 KiB prefix SHA-256** only for colliding sizes, and streams a **full-file SHA-256** (fixed 64 KiB buffer) only when prefixes also collide.
- **Candidate duplicates:** Groups non-identical tracks sharing normalized `(artist, title)` and compatible duration (within `±3 s` when duration headers are available, e.g. FLAC `STREAMINFO` or MP4 `mvhd`).
- **Strictly report-only:** Library Doctor contains no audio deletion path.

### 1.4 Missing Synced Lyrics (`.lrc`)
- Checks each audio directory for a matching-stem `.lrc` or `.elrc` sidecar (case-insensitive stem match) during the single directory walk.
- Reports total tracks with lyrics, missing count, and exports the missing list in JSON/CSV.

---

## 2. Safety & Bounded-Memory Invariants

1. **Read-only audit by default:** `scan_library` and `plan_cover_resizes` perform zero writes. `apply_cover_resizes` refuses to execute unless `CoverResizeApplyOptions::confirm_apply == true`.
2. **Symlink & root-escape protection:**
   - `scan_library` refuses symlinked roots and skips symlinked directories/files (counting `skipped_symlinks`) so cycles or external folders are never traversed.
   - `apply_cover_resizes` validates every relative path segment (rejecting `.`, `..`, backslashes, control characters, and `:`), walks every intermediate directory verifying `!is_symlink()`, canonicalizes the target and parent directory, and confirms both remain under the canonical library root.
3. **Non-destructive cover optimization:**
   - Creates `<filename>.orig` backups (`OpenOptions::create_new(true)` + `sync_all()`) before modifying any cover file. If `.orig` already exists, the item is skipped rather than overwriting an earlier backup.
   - Writes resized output to a hidden sibling temporary file (`create_new`), `sync_all()`s, and atomically renames over the target.
   - Guards image decoding against oversized dimensions (`> 16384 px` or `> 100 MP`) and files `> 32 MiB`.
4. **Bounded memory for 50k+ track libraries:**
   - Iterative directory stack (no recursive stack overflow).
   - Fixed `64 KiB` hashing buffer (`HASH_BUF_SIZE`) and capped tag reads (`512 KiB` max tag block, `64 KiB` max single frame).
   - Reported issue vectors (`cover_issues`, `tag_path_issues`, `exact_duplicates`, `candidate_duplicates`, `missing_lrc`) are capped at `500` items per category (`DoctorConfig::max_items_per_category`) while preserving exact totals and truncation flags in `DoctorSummary`.

---

## 3. Report Formats

Both JSON and CSV exports are written atomically via temporary sibling file + `sync_all()` + `rename`:

- **JSON (`export_report_json`):** Version `1` document containing `root`, `scanned_at` (UTC ISO-8601), `config`, `summary` (including `truncated` flags), `cover_issues`, `tag_path_issues`, `exact_duplicates`, `candidate_duplicates`, and `missing_lrc`.
- **CSV (`export_report_csv`):** RFC 4180 UTF-8 table with columns:
  `category,severity,path,detail,size_bytes,extra`
  where `category` is one of `cover`, `tag_path`, `duplicate_exact`, `duplicate_candidate`, or `missing_lrc`.

---

## 4. Pending Verification Commands

The initial implementation on branch `wihlarkop/v114-library-doctor` was authored in coding-only mode. Before merging or releasing, run the following checks in `flasher-app/`:

```sh
# 1. Core unit tests (matches .github/workflows/test.yml)
cargo test -p discfw-flasher-core --locked

# 2. Full workspace unit tests (includes GUI state/filtering test)
cargo test --locked

# 3. CLI-only release build check (matches .github/workflows/build.yml)
cargo build --release --locked -p discfw-flasher --no-default-features

# 4. Headless Slint UI screenshot preview (renders library_doctor_screen.ppm)
DISCFW_SCREENSHOT_DIR=/tmp/flasher-shots cargo test -p discfw-flasher render_ui_screenshots -- --ignored --nocapture
```

Also verify manually on a sample music folder containing:
- An oversized `cover.jpg` (> 800×800 or > 1 MiB) to inspect the dry-run preview and confirmed `.orig` backup resize flow.
- Tracks with missing tags, Latin-1/UTF-8 mojibake, and long paths.
- Identical duplicate audio files and tracks missing `.lrc` sidecars, followed by JSON and CSV report export.
