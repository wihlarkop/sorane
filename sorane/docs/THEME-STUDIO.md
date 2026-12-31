# Theme Studio

Open **Theme Studio** from Flasher Pro’s companion tools. Choose a starter, edit the `#RRGGBB` colors, and check the live round preview. The preview illustrates a 360 × 360 Disc layout. The advanced geometry controls edit the values saved in the file while the mockup keeps its fixed layout. Choose **Export .theme** for a new local file or **Import .theme** to open an existing one.

## SD theme format

Sorane discovers `.discfw/themes/<id>.theme` under the music card root. Use a `.theme` extension and a lowercase ID matching `[a-z0-9_-]{1,32}`. The corresponding firmware setting is `ui.theme=sd:<id>`. The loader, path lookup, and picker match the versions on `main` at `654c5b1` and the Flasher Pro base `ad24e3f`. [Palette defaults](../../src/sorane/theme.c) · [Text parser](../../src/sorane/theme_file.c) · [SD lookup](../../src/discui/theme_opensky.c) · [Setting and picker](../../src/discui/scr_settings.c)

The file is UTF-8, contains at most **4096 bytes**, and uses one `key=value` per line. The serializer writes LF line endings and uppercase hex digits. The importer accepts CRLF, surrounding ASCII whitespace, blank lines, and full-line `#` comments. Later assignments override earlier ones. Missing keys inherit discFW Dark. Unknown keys, malformed values, NUL bytes, and palettes that fail firmware contrast checks are rejected.

| Values | Keys |
| --- | --- |
| `#RRGGBB` | `bg`, `bg_grad_top`, `surface`, `surface_alt`, `border`, `text_primary`, `text_muted`, `text_faint`, `accent`, `accent_soft`, `on_accent`, `danger`, `warning`, `ok` |
| `true` or `false` | `is_dark`, `allow_accent_override` |
| Signed 32-bit decimal integers | `radius_compact`, `radius_card`, `radius_pill`, `space_xs`, `space_sm`, `space_md`, `space_lg`, `space_xl`, `font_xs`, `font_sm`, `font_md`, `font_lg`, `font_title`, `font_clock`, `screen_w`, `screen_h`, `screen_cx`, `screen_cy`, `screen_radius`, `safe_margin`, `min_touch_px`, `ring_radius`, `ring_stroke`, `ring_start_deg`, `ring_end_deg` |

Export includes all fields. For example, `bg=#071A20` sets Lagoon’s base color. The repository’s [Lagoon example](../../docs/examples/lagoon.theme) is importable. File dialogs accept regular local files and reject symbolic links in the path. Export creates a new file. To keep the authored accent on the Disc, clear **Allow Disc accent override**.

## Contrast

The Studio computes WCAG 2.1 contrast from linearized sRGB relative luminance. The ratio is `(lighter + 0.05) / (darker + 0.05)`. Firmware requires 4.5:1 for `text_primary`, `text_muted`, and `text_faint` against each of `bg`, `bg_grad_top`, `surface`, and `surface_alt`. The same minimum applies to `on_accent` against `accent`.

| Badge | Ratio |
| --- | --- |
| PASS | At least 4.50:1 |
| WARN | At least 3.00:1 and below 4.50:1 |
| FAIL | Below 3.00:1 |

All 13 checks must pass for import, export, and upload. Built-in firmware palettes are reproduced as starters and some need adjustment before the SD loader will accept them. **Auto-fix** moves failing text colors toward black or white. If the foreground adjustments cannot pass against every background, it can adjust the top gradient and surfaces while preserving the base background and accent.

## Send and activate

With the Disc in Player mode, enable Wi-Fi and SSH, insert the music card, and use **Scan** or enter the Disc’s address. Theme Studio uses the Flasher’s previously enrolled SSH key. **Send to Disc** checks the SD mount, temporarily remounts a read-only card writable, and streams the file into a staging directory under `/media/sd/.discfw/themes/`. After the remote `sha256sum` matches the local file, the app publishes `<id>.theme` with a same-filesystem rename, replacing an existing regular file at that name. It attempts to restore the card’s original read-only state and reports any restoration failure.

**Activate on Disc** is a separate action offered for the current, verified upload. The app rechecks the stored file’s digest, runs `/usr/bin/discfw set ui.theme sd:<id>`, and reads back the saved setting. A changed theme selection asks the UI to reload through the firmware settings service. If the same ID was already selected when its file was replaced, select a different theme and then select the uploaded theme again from **Settings > Display > Theme**. This menu also works when the theme was copied to the SD card manually.

## Pending verification

The coding-only delivery leaves the following checks pending. Run these commands from `flasher-app/` when build and screenshot verification are authorized.

```powershell
cargo test -p discfw-flasher-core ssh::theme_studio::tests
cargo test --workspace
cargo build --release
$env:DISCFW_SCREENSHOT_DIR = Join-Path (Get-Location) 'target\theme-studio-screenshots'
cargo test -p discfw-flasher render_ui_screenshots -- --ignored --test-threads=1
```

Inspect `target/theme-studio-screenshots/theme_studio.ppm` for the round preview and editor. In the built GUI, edit a color and verify the preview and its contrast badges update, switch starter palettes, run Auto-fix, and export and re-import a theme. Check that invalid colors and a failing contrast pair prevent export and upload.

With separate owner authorization for a real Disc, upload a theme named `studio-lagoon` in Player mode. Compare the local export’s SHA-256 with `sha256sum /media/sd/.discfw/themes/studio-lagoon.theme` over SSH. Verify that **Settings > Display > Theme** lists `studio-lagoon (SD)`. Click **Activate on Disc**, verify `/usr/bin/discfw cfg ui.theme` returns `sd:studio-lagoon`, and compare the device rendering with the palette.
