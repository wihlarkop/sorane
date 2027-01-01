# Lyric Sync Studio (`discweb` v1.15)

Status: implemented on branch `wihlarkop/v115-lyric-studio` (coding only; build/runtime verification pending).
Sources:
- Backend: `src/discweb/web.h`, `src/discweb/server.c`, `src/discweb/lyrics.c`, `src/discweb/Makefile`
- Frontend: `src/discweb/web/index.html`, `src/discweb/web/app.js`, `src/discweb/web/studio.js`, `src/discweb/web/app.css`

## 1. Overview & Workflow

Lyric Sync Studio extends the PIN-paired `discweb` Web Remote SPA (`v1.6`) inside the **Lyrics** tab (`#view-lyrics`) so users can load, create, time-stamp, preview, and save `.lrc` lyrics offline over local LAN Wi-Fi.

1. **Load source lyrics:**
   - **Load from Disc:** calls `GET /api/lyrics?id=<mpd_id>&uri=<uri>&target=auto` to load the current track's existing `.lrc` from the track directory or a `Lyrics`/`lyrics`/`LRC`/`lrc` folder. Returns `404` when none exists (prompting paste/import).
   - **Import file:** reads a local UTF-8 `.lrc` or `.txt` file (`1..65536` bytes) via `File.text()`.
   - **Paste / Edit text:** pastes plain lyrics or existing `.lrc` text into `#studio-raw`. With **Strip existing timestamps** checked (default), `[mm:ss.xx]` and `<mm:ss.xx>` stamps are stripped for clean re-syncing; blank lines are preserved as instrumental/break cues (`♪ (instrumental / break)`).
   - Unsaved edits in the editor are protected by `#studio-discard-confirm` before loading over them and by `#studio-mismatch` if playback advances to a different track while dirty.
2. **Sync while playing:**
   - Displays a live `mm:ss.xx` elapsed readout interpolated from `discweb` `/api/state` (`elapsed` ms + `playback`) alongside quick transport controls (`-5s`, Play/Pause, `+5s`).
   - Tap **Stamp Line** (`Space`) to stamp `[mm:ss.xx]` onto the selected line and advance to the next line.
   - Use **Undo** (`Z` / `Backspace`), **-0.2s** / **+0.2s** (`[` / `]`), **Skip**, **Seek** (`Enter`), or tap any line's `[mm:ss.xx]` pill to manually edit or clear its timestamp.
3. **Preview & Export / Save:**
   - Toggle **Preview** (`#studio-preview-btn`) to show the active synced line banner (previous / current / next) and auto-scroll/highlight the active row during playback. Clicking a stamped line in Preview mode seeks the Disc to that line.
   - **Export .lrc** downloads the serialized `.lrc` locally via a `Blob` (`URL.createObjectURL`).
   - **Save to Disc** sends `POST /api/lyrics?id=<mpd_id>&uri=<uri>&name=<name>&target=<track|lyrics>` (`Content-Type: application/octet-stream`). If an `.lrc` already exists on the card, `lyrics.c` returns HTTP `409` with a one-time 64-hex `confirm` token; the UI prompts **Replace** / **Cancel** (`#studio-confirm`) before re-POSTing with `&confirm=<token>`.
   - The legacy raw `.lrc` file uploader (`#lrc-form`) remains available inside the collapsible `<details class="quick-upload">` panel at the bottom of the **Lyrics** tab.

## 2. Keyboard Shortcuts

Active only when paired, on the **Lyrics** view, with lines loaded, and when focus is **not** inside an `<input>`, `<textarea>`, `<select>`, or `contentEditable` element (and without `Ctrl`/`Meta`/`Alt` modifiers):

| Key | Action |
|---|---|
| `Space` | Stamp current line with live elapsed time and advance (when not focused on another button/link/summary) |
| `Z` / `Backspace` | Undo last stamp, nudge, time edit, or bulk stamp reset |
| `ArrowUp` / `ArrowDown` | Select previous / next lyric line |
| `[` / `]` | Nudge selected stamped line `-200 ms` / `+200 ms` |
| `Enter` | Seek Disc to selected stamped line (`Math.floor(ms / 1000)` seconds) |

## 3. Security & Memory Guarantees

- **Authentication & CSRF reuse:**
  - `GET /api/lyrics` (`{ "/api/lyrics", false, 0 }`) and `POST /api/lyrics` (`{ "/api/lyrics", true, LRC_MAX }`) both require a valid `HttpOnly; SameSite=Strict` `discweb` session cookie (`authenticate()`), exact `Host` header match (`421` otherwise), and zero request body on `GET`.
  - `POST /api/lyrics` additionally enforces exact `Origin` header match (`403` otherwise), `Content-Type: application/octet-stream` (`415` otherwise), and session-bound overwrite confirmation (`c->session->replacement`, 60 s expiry, inode/size/mtime `same_file()` check, constant-time `secret_equal()`).
- **Path confinement (`src/discweb/lyrics.c`):**
  - `open_track_context()` verifies the active MPD song `id` and `uri`, validates `local_uri(uri)`, resolves `disc_music_root()` with `realpath()`, walks path components using `openat(..., O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)`, stats the track with `AT_SYMLINK_NOFOLLOW`, and derives `<track_stem>.lrc` via `make_dest_name()`.
  - `read_lyrics()` opens candidate `.lrc` files with `O_RDONLY | O_NOFOLLOW | O_CLOEXEC`, checks `S_ISREG()`, caps reads at `LRC_MAX` (64 KiB), rejects NUL bytes and invalid UTF-8 (`valid_utf8()`), and strips optional UTF-8 BOM.
  - `upload_lyrics()` preserves atomic temp-file write (`.dw-*.lrc` with `O_EXCL | O_NOFOLLOW`), `fsync`, re-stat race check, and `renameat`, plus `disc_card_writable()` / `disc_card_restore()`.
- **Strict CSP & XSS hygiene:**
  - `server.c` serves all assets with `Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self'; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'; object-src 'none'`.
  - Zero `innerHTML`, `outerHTML`, `insertAdjacentHTML`, `document.write`, `eval`, inline `on*` handlers, inline `<script>`, or inline `style` attributes in `index.html`, `app.js`, or `studio.js`. All dynamic text uses `document.createElement` and `textContent`.
  - All static assets stay under `server.c`'s 65,536-byte `serve_asset()` ceiling (`index.html`, `app.css`, `app.js`, `studio.js`).
- **Memory & `.lrc` bounds:**
  - `LRC_MAX` = 65,536 bytes UTF-8; `MAX_LINES` = 2,000 lines (matching `src/common/lrc.c`); `MAX_UNDO` = 64 entries.
  - `JSON_MAX` in `web.h` is `128 * 1024 + 1024` (dynamically grown, never pre-allocated) and `json_string()` encodes `\n`, `\r`, `\t` as 2-byte escapes (`\\n`, `\\r`, `\\t`) so any valid `LRC_MAX` file can be returned cleanly via `GET /api/lyrics`.
  - Control characters outside `\t`, `\r`, `\n` are stripped on text input; `[offset:N]` tags are applied on import and omitted on export so `src/common/lrc.c` does not double-apply offsets; non-empty unstamped lines are omitted from serialized `.lrc` output (with count shown in UI) so `src/common/lrc.c` does not join them onto the preceding timestamped line.

## 4. Pending Verification Commands

All items below remain to be executed in a Linux / host-test / real-Disc environment:

1. **Static XSS / CSP / asset size audit:**
   ```sh
   rg -n "innerHTML|outerHTML|insertAdjacentHTML|document\.write|eval\(|new Function|onclick=|onload=|onerror=" src/discweb/web/
   wc -c src/discweb/web/index.html src/discweb/web/app.css src/discweb/web/app.js src/discweb/web/studio.js
   git diff --cached --check
   ```
2. **Build (`discweb` + host tests):**
   ```sh
   make -C src/discweb clean all
   scripts/host-build all
   scripts/host-test --container unit
   ```
3. **Mock HTTP `curl` verification matrix (`discweb --local 8080`):**
   ```sh
   # Unauthenticated GET /api/lyrics -> 401
   curl -i -H "Host: localhost:8080" "http://localhost:8080/api/lyrics?id=1&uri=test.flac"
   # Pair and capture cookie jar
   curl -i -c /tmp/dw.cookies -H "Host: localhost:8080" -H "Origin: http://localhost:8080" \
     -H "Content-Type: text/plain" --data "<PIN>" "http://localhost:8080/api/pair"
   # Load existing .lrc -> 200 JSON (or 404 when absent)
   curl -i -b /tmp/dw.cookies -H "Host: localhost:8080" \
     "http://localhost:8080/api/lyrics?id=<ID>&uri=<URI>&target=auto"
   # Path traversal / bad target / missing Origin rejection -> 400 / 403
   curl -i -b /tmp/dw.cookies -H "Host: localhost:8080" \
     "http://localhost:8080/api/lyrics?id=<ID>&uri=../etc/passwd"
   curl -i -b /tmp/dw.cookies -H "Host: localhost:8080" -H "Content-Type: application/octet-stream" \
     --data "[00:01.00]test" "http://localhost:8080/api/lyrics?id=<ID>&uri=<URI>&name=test.lrc&target=track"
   # Upload new .lrc -> 204; second upload without confirm -> 409 JSON; upload with confirm -> 204
   curl -i -b /tmp/dw.cookies -H "Host: localhost:8080" -H "Origin: http://localhost:8080" \
     -H "Content-Type: application/octet-stream" --data-binary @sample.lrc \
     "http://localhost:8080/api/lyrics?id=<ID>&uri=<URI>&name=sample.lrc&target=track"
   ```
4. **Desktop & mobile browser test:**
   - Verify CSP console reports zero violations, test `Space`, `Z`/`Backspace`, `ArrowUp`/`ArrowDown`, `[`/`]`, `Enter` (and verify none trigger while typing in `#studio-raw` or `.studio-ts-input`), test Preview auto-scroll, Export `.lrc` Blob download, and Save to Disc overwrite confirmation on 360px mobile & desktop viewports.
5. **Real-Disc Wi-Fi test:**
   - Enable Settings → Wi-Fi → Web remote, pair over LAN HTTP, sync a track live, save to SD card (both new and overwrite confirm), and confirm the Disc Now Playing lyrics view displays the saved `.lrc` accurately.
