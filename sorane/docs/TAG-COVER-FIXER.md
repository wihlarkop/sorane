# Tag & Cover Fixer

Open **Tag & Cover Fixer** in the flasher or from a **Library Doctor** report. Choose an album folder or mounted SD card, then choose a track inside it. You can also open a track directly. The editor works on one track and one cover destination per preview. A cover goes beside the selected track or in the selected folder when no track is open.

Edit the title, artist, album, album artist, track, disc, year/date, or genre. Replace a field to change all its stored values, or clear the field to remove them. For a single stored value that looks misdecoded, the editor shows the original text, a suggested repair, and an estimated confidence. **Use suggestion** stages the change for review.

**Preview changes** is a dry run. It shows the exact before and after text values, audio start offsets, and the cover destination with the old and new byte counts and fingerprints. **Apply changes** applies the displayed changes and reports `APPLIED`, `SKIPPED`, `UNSUPPORTED`, or `FAILED` for each file. Track and cover writes are independent. Run Library Doctor again for an updated report after edits.

## Format support

| Format | Tag inspection and editing | Folder covers |
| --- | --- | --- |
| Native FLAC (`fLaC`) | Vorbis comments. Untouched comments, vendor text and all non-padding block payloads are preserved. | JPEG and PNG |
| MPEG Layer III with ordinary ID3v2.3.0 or ID3v2.4.0 | Reads supported text encodings. Writes v2.3 Latin-1 or UCS-2 and v2.4 UTF-8. The v2.3 date field edits the four-digit year. | JPEG and PNG |
| MPEG Layer III with no leading ID3v2 tag | Can add ID3v2.4 when the file begins at the MPEG frame boundary. Trailing data, including ID3v1, stays in place relative to the audio. | JPEG and PNG |
| MP3 with tag-wide unsynchronization | Supported text can be inspected. Sidecar-only for changes. v2.4 frame-level unsynchronization is decoded for supported text frames. | JPEG and PNG |
| M4A, Ogg, Opus, WAV, AIFF, WavPack, Monkey’s Audio, and other unhandled tag layouts | Sidecar-only / read-only. The editor reports when tags cannot be parsed or safely changed. | JPEG and PNG |

ID3v2.2, extended headers, experimental tags, footers, and encrypted, compressed or grouped text frames are sidecar-only. When an ID3 tag contains opaque frames, the existing padding must hold the edit to keep their possible absolute offsets valid. ID3 frame status flags can also prevent a write. Native FLAC preserves the audio offset when padding permits. FLAC Application and reserved blocks require a fixed audio offset.

**Choose image** accepts a JPEG or PNG up to 24 MiB, 8,192 pixels on either axis, and 24 megapixels. The editor re-encodes to `cover.jpg` or `cover.png`, preserving the aspect ratio and scaling down to a maximum of 600 × 600 pixels. JPEG output has no alpha channel. **Optimize existing** processes the selected sidecar name in place. A cover already within the size limit is skipped if the new encoding would take at least as much space. If both sidecar names exist, the preview lists the additional cover so you can check which one the player displays.

## File integrity and rollback

The editor validates paths under the selected root and rejects symbolic links, reparse points, traversal and control characters. It stages complete replacements in sibling temporary files. For audio, it reparses the original and staged headers, checks the boundaries and file lengths, then compares every byte from the first audio frame through end-of-file. A tag change can move the audio boundary when the retained metadata supports it. Bytes after the boundary, including trailing tags, remain identical. The structural check does not decode audio.

The editor flushes and syncs each staged file before publishing it. **Keep a .orig backup** is on by default. When replacing a file, the editor verifies and publishes an exact backup named `<filename>.orig` before the atomic replacement. An existing backup blocks another backed-up replacement. Archive the earlier backup to a different name before retrying. New sidecars use a no-clobber operation and have no previous file to back up.

To roll back, close the editor and any apps using the affected file. Move the edited file to a separate name, then rename its matching `.orig` to the original filename in the same folder. Delete a newly created cover if you want to return to a folder that had no cover. Keep the mounted card connected until the operation completes, and safely eject it afterward. Use a single editor on the folder. The editor rechecks previews immediately before publication, but concurrent external writers or directory moves can race the final filesystem operation. Allow disk space for the staged output and a full backup.

## Pending verification

This change was delivered as source only. Compilation, Rust tests, Slint renders, and sample-file verification are pending. From the repository root, run the following in PowerShell:

```powershell
Set-Location flasher-app
cargo test --locked -p discfw-flasher-core tag_fixer::tests
cargo test --locked --workspace
cargo build --locked --release
$env:DISCFW_SCREENSHOT_DIR = Join-Path ([System.IO.Path]::GetTempPath()) 'sorane-flasher-screenshots'
cargo test --locked -p discfw-flasher render_ui_screenshots -- --ignored --nocapture
.\target\release\discfw-flasher.exe
```

Review `tag_cover_fixer_screen.ppm` alongside the Library Doctor screenshot. For manual verification, use disposable copies of native FLAC, v2.3 and v2.4 MP3, and a sidecar-only track on the intended filesystem. Check that preview creates no files, verify the audio bytes from the displayed before/after offsets through EOF, compare each `.orig` with its input, and test rollback. Include a read-only/opaque tag layout, a file modified after preview, an existing backup, a path escape, and both cover output formats.

Format references. [FLAC specification (RFC 9639)](https://www.rfc-editor.org/rfc/rfc9639.html), [ID3v2.3](https://id3.org/id3v2.3.0), [ID3v2.4 structure](https://id3.org/id3v2.4.0-structure).
