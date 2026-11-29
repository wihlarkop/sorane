# Settings and Quick Settings design review

## Intent and boundaries

Make everyday settings quick to find and easy to read on a 360 × 360 circular display. Keep playback visible as the primary purpose of the Disc: the quick drawer is brief and glanceable; full configuration stays in Settings. This package proposes Open Sky Daylight and Night presentation only. The eight original diskOS themes, their category names, destinations, supported settings, and actions remain available unchanged.

This is a design proposal. It does not change product code, settings keys, firmware behavior, radio behavior, update or recovery logic, or Custom EQ preset management. The future ability to name, rename, delete, and clear USER EQ presets remains in #70; Sound is the proposed future home, but this batch retains the existing fixed USER1–USER10 identity and selectors.

## Audit and decisions

The current UI already has the right functional breadth and stable roots: `SCR_SETTINGS`, `SCR_SETLIST`, shared `SCR_SETTING_DETAIL`, `SCR_COLORPICK`, `SCR_DATETIME`, `SCR_DEBUG`, `SCR_DEVICE_NAMES`, `SCR_QSCONFIG`, and `SCR_QUICK`. Keep those shared mechanics and redesign their Open Sky presentation and information architecture. No new settings root is needed.

| Existing surface or function | Decision | Proposed treatment and retained behavior |
|---|---|---|
| Settings category hub | Adapt | Use the eight proposed one-level destinations below. Each entry gets a short explanatory summary/value where it helps, with no nested category screen. |
| Playback settings | Keep | Play mode, resume, folder continuation, sleep timer and end action stay together. |
| Audio settings | Combine | Rename destination to **Sound**. Keep EQ, Custom EQ editor, gain, DAC filter, ReplayGain, DRE, gapless, max volume and balance. Keep current USER slot labels; preset naming/deletion is deferred. Firmware-unavailable controls remain explained and inert. |
| Network and device names | Combine | **Connectivity** contains Wi-Fi, Bluetooth, codec, Audio Source, Disc network name and Bluetooth-visible name. Put the live radio state on each radio row; name editing stays an explicit action. |
| Display / Appearance | Adapt | **Appearance** contains theme, Daylight/Night, accent, text size, rotation, Outdoor Mode, animation, Now Playing style, Home weather, saver delay/style, and Screen Off. Use small static section labels inside this long page, never extra category destinations. |
| Screensaver configuration | Keep; adapt | Retain Off/30 s/1/2/5 min, Screen Off delays, all six styles (Cover, Analog, Minimal, Digital, Vinyl, Custom), custom image selection/preview, overlay fields, font, position, save/discard, and fallbacks. Place the most common delay and style first; group the custom-only options behind Saver Style → Custom. Make preview and save/discard status explicit. |
| Library settings | Keep | **Music Library** keeps browse classification, track numbers, album view, online album art/cache, online lyrics, tag encoding, rescan and playlist import. Maintenance actions stay at the bottom with progress/cancel feedback. |
| Controls | Adapt | Keep physical key actions and back-swipe threshold together. Rename the Quick Settings row **Quick shortcuts** with a selected-count summary and direct entry to the tile picker. |
| Battery & Power | Keep | Retain live battery summary, charging limit, idle power-off, low/full/empty notices and existing safe shutdown behavior. Never imply unknown temperature, health, or state as a live number. |
| Device | Combine | **System** contains language, automatic/manual date/time, time zone, 12/24-hour format, Debug Mode/SSH state, Device Info, default UI, update controls, restart/reset. System/security actions remain below everyday clock and language controls. |
| Accent picker | Adapt | Keep cover-derived and fixed colors; indicate current source and selected swatch without requiring color perception alone. Keep high contrast for labels/icons and active status. |
| Debug Mode / SSH | Adapt | Keep opt-in and fail-safe behavior. Show Off / Starting / On with the actual connection hint only when known. Clearly describe that enabling it exposes SSH on the local network; never display or store the password in the mockup. |
| Date and time | Adapt | Keep automatic time, manual date/time, time-zone choice and 24-hour mode in System. Explain when automatic time takes effect (after restart and Wi-Fi) and preserve the existing manual entry/validation path. |
| Quick Settings drawer | Redesign | Keep top-edge pull-down, bottom handle and immediate tile actions. Use icon-first tiles with recognizable supported LVGL symbols or compatible assets: Wi-Fi, Bluetooth, Equalizer, Audio Source, Sleep Timer and Outdoor Mode. Keep concise values such as Connected, Rock, Local or remaining timer time below the icon and label. The current source and Wi-Fi/Bluetooth status also remain in the top summary; brightness remains the prominent always-visible slider with its brightness icon and level. Selected/on tiles use a tinted surface, accent icon and state text; inactive/off tiles use the quiet surface and muted icon with explicit Off text. Loading, connecting and failure use distinct status wording and semantic status color, not color alone. |
| Quick Settings tile picker | Adapt | Keep a live capacity count and refusal behavior. Group the requested everyday shortcuts first and every existing playback/library action under “More shortcuts.” Preserve any saved choice. Show 6 max, or 5 when transport is enabled; do not silently uncheck an existing choice when capacity changes. |
| Theme picker | Redesign | Use one scrollable grouped list, always ordered **Sorane** first and **diskOS** second. Show the actual Sorane theme(s), currently **Open Sky**; add no placeholder for themes that do not exist yet. diskOS contains all eight original names exactly: `halo`, `something`, `hi-fi`, `terminal`, `bauhaus`, `blueprint`, `stone`, `zine`. Each row has three overlapping palette swatches on the left, the theme name, and a right-side checkmark only when selected. Daylight and Night remain a separate Appearance setting, not theme variants in this list. |
| Repeated paths | Retire redundant entry | Do not add Quick Settings shortcut clones to Settings beyond their single configuration row. Quick toggles remain in the drawer; full options open from the corresponding Connectivity/Sound/System category. Keep current Settings access through Home carousel. |
| New settings pages | Retire | No new page or feature is needed for this batch. Use concise row values, supporting status, and existing shared detail screens. |

### Proposed Settings hub

The proposed eight destinations are clear if their ownership remains consistent:

1. **Playback** — what happens when music plays and when the sleep timer ends.
2. **Sound** — equalizer and output tuning.
3. **Appearance** — how the screen looks and how it idles.
4. **Connectivity** — radios, source, codec, and the names other devices see.
5. **Music Library** — browsing, artwork/lyrics lookup, and library maintenance.
6. **Controls** — quick shortcuts and physical gesture/key mapping.
7. **Battery & Power** — battery readings, charging limit and idle shutoff.
8. **System** — language, clock, debug access, device info, boot choice and updates.

This replaces ambiguous “Audio” vs “Sound,” “Network” vs “Device,” and “Display” vs “Appearance” labels with one destination per task. “System” is an explicit home for Debug Mode and safety/update actions. The hub remains flat; internal labels such as “Screen,” “Saver,” and “Clock” are non-interactive dividers, not additional pages. Theme selection stays under Appearance. Its single scrollable list starts with the **Sorane** group and actual Sorane themes, currently Open Sky, followed by **diskOS** and all eight original names in their current order: `halo`, `something`, `hi-fi`, `terminal`, `bauhaus`, `blueprint`, `stone`, `zine`. No placeholder is shown for future themes and there is no “More original themes...” entry. Every row retains three overlapping swatches on the left in this order: **Canvas**, **Surface Raised**, **Primary Accent**; colors come from that theme's actual active Light or Dark palette via `theme_preset_color()`. The selected row alone shows a right-side checkmark. Daylight and Night stay separate Appearance settings. Brightness has its own permanent icon-marked slider at the top of the drawer; it is not duplicated as a tile. The six requested configurable tiles use recognizable icons and stay before supported existing actions (Search, Rescan, Screen Off, Shuffle, Favourite, Lyrics, Gapless, High Gain, DRE, ReplayGain, Theme, Beam) under “More shortcuts.” They share the current six/five capacity; no supported tile is removed.

## Navigation and flows

```mermaid
flowchart TD
  H[Home] -->|tap Settings| S[Settings]
  H -->|swipe down from top| Q[Quick Settings]
  S --> C[One of 8 categories]
  C --> R[Setting row / shared detail]
  R -->|Theme| T[Theme and appearance choices]
  R -->|Accent| A[Accent Colour]
  R -->|Set date/time| D[Date and Time]
  R -->|Quick shortcuts| P[Quick Settings picker]
  R -->|Saver Style: Custom| U[Custom saver options]
  Q -->|Wi-Fi hold| WF[Wi-Fi network list]
  Q -->|Bluetooth hold| BT[Bluetooth device list]
  Q -->|EQ hold| E[Equalizer presets/editor]
  Q -->|Source tap| W[Audio Source selection]
  C -->|Back| S
  S -->|Back| H
  Q -->|Back or swipe up| Previous[Previous screen]
```

- Settings uses a standard header with Back. A category opens its row list; Back returns to the hub, then Back returns to the prior screen/Home.
- A Quick Settings toggle acts immediately. Its live on/off/connecting/error status updates in place. Holding Wi-Fi/Bluetooth/EQ/Outdoor opens the matching dedicated network list, device list, equalizer, or Outdoor setting. Source opens the existing source selector; Sleep opens its duration choice. Do not introduce a separate “connection status” destination or route these shortcuts through the Connectivity category first. Brightness stays available as the drawer's single always-present slider.
- The tile picker preserves selection and ordering. When transport controls are enabled, the count changes to “n of 5”; otherwise “n of 6.” If a saved selection no longer fits, surface the capacity reason and let the owner remove a tile; do not erase a preference invisibly.
- Appearance theme changes retain the existing rollback/error feedback if a theme cannot be applied while radios are active. The grouped theme list labels Sorane and diskOS, puts Sorane first, keeps all existing theme names, shows each theme's actual Canvas, Surface Raised and Primary Accent swatches for the current palette variant, and marks only the selected row with a checkmark. It has no future-theme placeholder. Daylight/Night remains a separate appearance choice. Accent selection remains cover-derived or fixed.
- Quick Settings icons use the existing supported LVGL symbols or compatible assets (`LV_SYMBOL_WIFI`, `LV_SYMBOL_BLUETOOTH`, `LV_SYMBOL_AUDIO`, and the existing brightness, EQ and clock icon assets); the outdoor icon is a compatible authored sun/outdoor glyph. Show each icon with a text label. The secondary value is short and truthful: current EQ preset, current source, radio state, Outdoor state, and a live remaining timer only when the running timer reports it. Do not invent a countdown when the timer is off or unavailable. Drawer tiles are 78 × 80 px touch targets and keep the existing six/five capacity.
- System date/time preserves the current automatic/manual semantics. Manual edits preview the entered value and require Save; validation errors stay inline and do not silently coerce invalid dates.
- Debug Mode uses the existing confirmation and service status. Leaving the screen does not imply SSH is disabled; the persistent state is visible on the row and screen.
- Custom saver flow is: Appearance → Saver Style → Custom → choose image and preview → Use Image, then Overlays / Font / Position → Preview → Save. Back without Save discards uncommitted composition changes. Keep the existing Minimal fallback if a custom asset fails.

## Visual proposal

See [settings-quick-settings-mockups.svg](settings-quick-settings-mockups.svg). The SVG shows the hub, Sound and Appearance category rows, approved icon-first Quick Settings, tile picker, grouped Theme picker and its scrolled continuation in Daylight and Night, Accent picker and System/Debug status. Theme row swatches follow `KIT_ROW_SWATCH` and `theme_preset_color()` in `ui/settings.c` / `ui/theme.c`: Canvas, Surface Raised, Primary Accent, in that order; each variant uses its actual preset palette, including Open Sky. Detailed date/time editing, shared setting-detail states and custom saver variants are specified in this document. Daylight uses the accepted `#1689D5` → `#79BCE4` (48%) → `#F8FCFF` clear-sky gradient. Night uses `#071B42` → `#143C66` (55%) → `#1C5278`. Both use restrained cyan for active/focus accents, warm/coral only for errors or destructive actions, rounded translucent surfaces, compact secondary status and typography aligned with accepted R06a. The background is a gradient throughout each 360 × 360 round view, with no opaque solid root/background block that can recreate the PR #71 rendering regression.

The screen outlines mark the physical circle. Essential labels and controls stay inside an approximately 280 px diameter safe zone. Main rows target at least 44 px. Small status labels are supplementary; the state always has a text label/icon pair and is not conveyed by color alone. The full content area clips to the circle. High/low contrast is checked on labels, selection marks, disabled controls and errors.

## States to preserve and show

| Surface | Required state treatment |
|---|---|
| Settings categories and rows | Selected theme/appearance and current values; scroll position retained; unsupported firmware row says why and cannot be changed; long translated labels wrap or shorten without colliding with values/touch areas. |
| Shared choice/list details | Current choice marked; searching/loading shown only when actually in progress; empty/error has a next action; do not show a false percentage. |
| Theme/Accent | Theme list shows Sorane first, actual Sorane themes (currently Open Sky), then all eight diskOS names in one scrollable list. Every theme row has its actual three palette swatches; the selected row alone has a right checkmark; no future-theme placeholder appears. Selection persists while scrolling. Daylight/Night remains separate. Current cover/fixed accent source is shown; applying/refused state preserves the former setting and names recovery action. |
| Date/time | Automatic on/off; unavailable network time described accurately; manual input, invalid date, save success, and cancel retain existing behavior. |
| Debug/SSH | Off; enabling/confirmation; starting; active with IP only when returned; failure and disable. Never imply SSH is active only because the preference is on. |
| Names | Current network/Bluetooth names; editing keyboard; validation for length/characters; pending/restart required; reset-to-original confirmation; save failure retains entered text. |
| Quick Settings | Radio disabled, starting, on but searching, connected (known network/device), disconnected, failed and retry; distinguish radio state from saved intent. Use recognizable icon-first tiles and explicit active/inactive state text/shapes in both variants. Show current audio source and active receiver if known; show EQ preset and remaining timer only when available and current. |
| Tile picker | Chosen/unselected; cap reached; capacity reduced by optional transport; saved selection restored; translated option names; all legacy and optional tile actions remain under “More shortcuts.” |
| Screensaver | Timer Off vs delay; Screen Off separate; each supported style selected; Custom no-image/unsupported-image/loading preview/fallback; unsaved edits; absent/stale weather label and cached state; GIF motion only while screen lit. |
| Battery & power | Live reading vs unavailable; charging; shutdown warning and cancel/failure prompts remain system-owned and accurate. |

## Implementation scope and ownership after approval

No code is authorized in this design batch. After visual approval, the likely source ownership is:

- `ui/settings.c` — Open Sky category label/ownership, row order and concise copy; shared detail behavior remains common unless a theme-only style hook is needed. Current groups/rows are defined around lines 936 and 706–795; hub/list construction begins around lines 1579–1724.
- `ui/quicksettings.c` — Open Sky drawer/tile-picker composition and inline state presentation, leaving existing tile actions/capacity semantics intact unless separately approved.
- `ui/theme_opensky.c`, `ui/theme_kits.c`, and theme role/kit interfaces — only if shared Open Sky screen styling/background roles require a theme-specific callback. Keep gradients continuously visible behind content and clipping; do not create a solid canvas panel.
- `ui/theme.c` and generated `ui/theme_presets.inc` — source of the exact Light/Dark theme palettes previewed through `theme_preset_color()`.
- Existing `ui/datetime.c`, `ui/debug_ui.c`, `ui/device_names_ui.c`, `ui/wifi.c`, `ui/bt.c`, `ui/saver.c`, and custom saver modules remain behavior owners. Only touch their surface styles if the approved design calls for it.
- `ui/i18n/strings.tsv` plus generated translations only for newly accepted user-facing wording, retaining language fallback behavior.
- No installer, firmware, radio reliability/driver, update, recovery or Custom EQ naming/deletion files are in scope.

Files stay theme-gated so the eight original themes and their behaviors keep their accepted choices. Any shared component change must be reviewed across all eight themes before implementation is proposed as shared.

## Manual physical acceptance checklist

On a real Disc hot-reload build, test Daylight and Night at 360 × 360, including these paths. This design package itself has not been built or tested on hardware.

- [ ] Open Settings from the Home carousel; all eight destinations are named and placed as shown; Back returns predictably to Home.
- [ ] Visit all eight categories; verify values, scroll, current selection, sublabels, firmware-specific unavailable states and long translated labels.
- [ ] Switch between the eight original themes and Open Sky; confirm no original category/layout/action changes and Open Sky never shows a solid flash/background in exposed circular edges or on transitions.
- [ ] Change theme, Daylight/Night and accent; verify Sorane-first grouping, exact original theme names, all three overlapping swatches match the active palette (Canvas, Surface Raised, Primary Accent), right-side checkmark on the selected row only, one-list scrolling, selection persistence, separate Daylight/Night setting, cover-derived/fixed source and apply-failure rollback.
- [ ] Set Date & Time with automatic time on/off, time-zone selection, 12/24-hour display, valid/invalid manual values, save/cancel and Wi-Fi unavailable.
- [ ] Review Debug Mode off/start/on/fail/disable and SSH connection status; check no password or stale IP is shown.
- [ ] Edit each device name with valid/invalid multilingual input, reset, save failure and pending/restart states.
- [ ] Pull down Quick Settings from Home and other screens. Verify supported icons for brightness, Wi-Fi, Bluetooth, Equalizer, Audio Source, Sleep Timer and Outdoor Mode; explicit active/inactive/connecting/error states; truthful concise values; persistent brightness slider; all six configurable tile types; optional transport, tile limit and swipe-up/Back dismissal.
- [ ] Exercise Wi-Fi/Bluetooth off, starting, scan/no networks, connected, disconnect, failure/retry and BT pairing status; this verifies visuals only and does not authorize speculative reliability changes.
- [ ] Check EQ, source and sleep shortcuts open the intended existing action; verify local/receiver labels and no duplicate shortcut destination.
- [ ] Review saver timeout and Screen Off independently; cover all six saver styles, custom image preview/unsupported/fallback, overlay/font/position/save/discard and cached weather.
- [ ] Repeat readable text and 44 px hit areas around the circular edge in Daylight and Night; verify Latin extended, Cyrillic, Japanese, Korean and simplified/traditional Chinese in actual labels and user names.
- [ ] Observe quick open/close and low-battery states for clipping, gradient seams, stale state, excessive animation or visible stalls.

## Source references

- `ui/settings.c` (`GROUPS`, settings table, category/list/detail construction)
- `ui/quicksettings.c` (tile catalog/actions, six/five capacity and picker)
- `ui/screenmgr.c` (existing settings/Quick roots and navigation)
- `ui/datetime.c`, `ui/debug_ui.c`, `ui/device_names_ui.c`, `ui/wifi.c`, `ui/bt.c` (existing actions/state)
- `ui/saver.c` and custom saver modules (built-in and custom saver behavior)
- `docs/TOUR.md` (settings, Quick Settings, date/clock and screensaver behavior)
- `docs/design/roadmap57/playback-audio/screen-review.md` and `open-sky-playback-audio-mockups.svg` (accepted R06a type, spacing, status and Daylight/Night visual baseline)
- `docs/DESIGN_SYSTEM.md` (roles, round safe area, targets and low-motion guidance)
