# SD card themes

Place a file named `NAME.theme` in `.discfw/themes` on the music card, then select it under Settings → Display → Theme. NAME must contain 1–32 ASCII letters, digits, underscores or hyphens. The saved setting is `sd:NAME`. If the file is missing or invalid, discFW Dark is used and the selection is retained.

Files are UTF-8 text up to 4096 bytes, with one `key=value` per line. Blank lines and lines beginning with `#` are ignored. Whitespace around keys and values is ignored; unknown keys and malformed values invalidate the file. Later occurrences override earlier ones. Unspecified keys inherit discFW Dark. Colors use `#RRGGBB`, booleans use `true` or `false`, and numbers are decimal integers.

Color keys: `bg`, `bg_grad_top`, `surface`, `surface_alt`, `border`, `text_primary`, `text_muted`, `text_faint`, `accent`, `accent_soft`, `on_accent`, `danger`, `warning`, `ok`.

Boolean keys: `is_dark`, `allow_accent_override`.

Integer keys: `radius_compact`, `radius_card`, `radius_pill`, `space_xs`, `space_sm`, `space_md`, `space_lg`, `space_xl`, `font_xs`, `font_sm`, `font_md`, `font_lg`, `font_title`, `font_clock`, `screen_w`, `screen_h`, `screen_cx`, `screen_cy`, `screen_radius`, `safe_margin`, `min_touch_px`, `ring_radius`, `ring_stroke`, `ring_start_deg`, `ring_end_deg`.

Each text color must reach 4.5:1 contrast against `bg`, `bg_grad_top`, `surface`, and `surface_alt`; `on_accent` must reach 4.5:1 against `accent`. Keep geometry values appropriate for the 360 × 360 screen. See [the example](examples/lagoon.theme).
