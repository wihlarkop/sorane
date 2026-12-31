# Album Booklet & Liner Notes Reader (`v1.31`)

Read-only album booklet and liner notes reader in `src/discui/` (`booklet.{h,c}` and `scr_booklet.{h,c}`), accessible from the Now Playing menu (`Booklet`).

## Discovery & Priority

Given the currently playing track's filesystem path (resolved via `mpdc_path_for_uri(app.mpd.cur.uri)`), `booklet_scan()` inspects only the track's parent album directory and collects up to `BOOKLET_MAX_FILES` (16) non-empty regular `.md` or `.txt` files (explicitly excluding `.lrc` lyrics and dotfiles).

Discovered files are ordered by priority (case-insensitive stem match), preferring `.md` over `.txt` on ties, then alphabetically by filename:

1. `booklet.*`
2. `liner.*`
3. `notes.*`
4. `info.*` (`INFO.txt`)
5. `readme.*` (`README.txt`)
6. `cover.*` (`cover.txt`)
7. Any other `*.md` / `*.txt`

## Security & Memory Bounds

- **Strict path confinement:** `booklet_scan_in()` and `booklet_load_in()` reject any `..` path segment, resolve both the music root (`disc_music_root()`, default `/media/sd`) and the album directory with `realpath()`, and verify the resolved directory is strictly inside the resolved root.
- **No symlink escapes or special files:** Directory opens use `O_RDONLY | O_DIRECTORY | O_NOFOLLOW`; entry stat checks use `fstatat(..., AT_SYMLINK_NOFOLLOW)` requiring `S_ISREG(st.st_mode)`; file opens use `openat(..., O_RDONLY | O_NOFOLLOW)` plus `fstat()` `S_ISREG` re-verification.
- **Read-only:** Zero writes to `/media/sd` and zero command execution.
- **Bounded memory (`117.5 MiB` RAM, no swap):** Reads are strictly capped at `BOOKLET_MAX_BYTES` (`64 KiB`, `65536` bytes). Larger files set `doc.truncated = true` and display a `Showing first 64 KB` footer note. `booklet_doc_free()` frees parsed blocks immediately after LVGL labels are created, with zero per-frame heap allocations during scrolling.

## Encoding & Sanitization

1. Embedded `NUL` bytes are stripped from non-UTF-16/UTF-32 payloads before decoding.
2. `cs_decode()` (`src/common/charset.c`) handles UTF-8, UTF-16/UTF-32 BOMs, UTF-16 heuristic detection, and legacy codepages (using album/artist UTF-8 metadata as `cs_prior()` hint).
3. `sanitize_utf8()` normalizes `\r\n`/`\r` to `\n`, expands `\t` to two spaces, strips C0/C1 control characters and `U+FEFF`, replaces invalid UTF-8 sequences with `U+FFFD`, and collapses excessive blank lines.
4. `.md` files are parsed into headings, bullet items, horizontal rules, and paragraphs (stripping inline backticks, `**`/`__`, and `[label](url)` links); `.txt` files preserve single line breaks within blank-line-separated paragraphs so tracklists and credits remain readable.

## UI & Theme Behavior (`360x360` Round Display)

- **Layout:** Top title (`Booklet`), compact `224x26` pill toolbar (`file switcher`, `Aa S/M/L` font toggle, `Dim` night-reading toggle), and `248x218` circular-safe scrollable reading card (`radius = 20`) with album/artist/year/format/bitrate header card.
- **Scrolling:** Vertical touch drag and wheel/key scrolling via `hid.c` (`lv_obj_is_scrollable` + `LV_DIR_VER`).
- **Themes:**
  - **Open Sky (light):** Warm paper/cream reading card (`#FBF6EA`) with charcoal ink (`#241F1A`); `Dim` switches to soft night-slate (`#141821` / `#D2CABD`).
  - **Open Sky (dark):** Soft night-slate (`#161C26` / `#E8E4DC`); `Dim` switches to low-glare dark (`#0D1016` / `#B3ABA0`).
  - **`discfw-dark`:** Crisp dark (`#161616` / `#EAEAEA`); `Dim` switches to `#0B0B0B` / `#A8A298`.
- **Empty state:** When no note file is found, still renders the album header and audio specs card above a calm empty-state message.

## Pending Verification

This task was implemented coding-only; the following checks remain to be run in Linux/Docker or CI:

1. **Host unit tests & `discui` build:**
   ```sh
   scripts/host-test --container
   ```
   Also add/run targeted host unit tests for `booklet_scan_in()` and `booklet_load_in()` (pure C, no `lvgl.h`) covering `..` traversal rejection, symlink-escaping-root rejection, `S_ISREG` enforcement, `.lrc` exclusion, `64 KiB` truncation cap, NUL/control-char stripping, and UTF-8/legacy decoding.
2. **UI screenshot & theme verification (`360x360`):**
   Capture screenshots of `scr_booklet` in `opensky-light` (normal + `Dim`), `opensky-dark` (normal + `Dim`), `discfw-dark`, multi-file switching, and empty state.
3. **Real-device check:**
   Verify wheel/touch scrolling smoothness, memory footprint, and SD card read-only behavior on target hardware after CI build passes.
