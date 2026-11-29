# Open Sky settings, connections, apps, and help

Design review for the coordinated Settings & Quick Settings, Connectivity & Audio Sources, and Apps & Help packages. This is design work only; implementation, firmware build, device deployment, and flashing are outside this review.

## Review packages

| Lane | Audit, flows, scope, and acceptance checklist | Daylight and Night mockups |
|---|---|---|
| Settings & Quick Settings | [Settings package](settings-quick-settings/settings-quick-settings-design.md) | [Settings mockups](settings-quick-settings/settings-quick-settings-mockups.svg) |
| Connectivity & Audio Sources | [Connectivity package](connectivity-audio-sources/connectivity-audio-sources-design.md) | [Connectivity mockups](connectivity-audio-sources/connectivity-audio-sources-mockups.svg) |
| Apps & Help | [Apps and Help package](apps-help/apps-help-design.md) | [Apps and Help mockups](apps-help/apps-help-mockups.svg) |

## Shared direction

Open Sky keeps everyday listening clear while making supported functions easier to discover. Start from the working diskOS destinations and preserve their behavior. Each package marks surfaces Keep, Adapt, Redesign, Combine, Retire, or Add. Existing diskOS screens and all eight original themes remain available with their current layouts and behavior. No new screen root is proposed unless a lane demonstrates an unmet user need that cannot be served by an existing root.

The three packages share one visual and navigation contract:

- **Canvas:** 360 × 360 circular display, center (180, 180), with essential content inside the central 280 px diameter and comfortable 44 px touch targets. Keep status and labels clear of the curved edge.
- **Daylight:** the approved `#1689D5` → `#79BCE4` at 48% → `#F8FCFF` clear-sky gradient. **Night:** `#071B42` → `#143C66` at 55% → `#1C5278`, with cyan highlights and cool-white text. Carry the gradient across the full circular canvas; do not expose a solid page background at the edges or between translucent surfaces. Use subtle translucent panels and restrained cloud texture only.
- **Type and symbols:** reuse Open Sky's established title, body, metadata, spacing, and semantic status roles. Use known supported UI glyphs for controls; keep user text on the shipped user-text font/fallback path for multilingual metadata and names. Avoid encoding icons as unsupported Unicode symbols.
- **Navigation:** Settings categories are destinations, not another nested menu layer. A detail opens from its owning category and returns there; cross-lane shortcuts open the same canonical destination. Back returns to the previous destination and Home remains discoverable. Network and radio state must be conveyed in the owning row or screen rather than a duplicate status page.
- **State language:** labels describe what the Disc is doing now. Distinguish a saved preference from live radio, source, scan, or connection state. Loading/searching is indeterminate unless a real count exists. Keep error text actionable and preserve retry, disconnect, forget, cancel, and return-to-Local behavior where supported.

## Shared destinations and terminology

The Settings lane owns the proposed eight-category hub and canonical category names. Cross-lane destinations should be named consistently with the existing tour and actual behavior:

| Destination | Canonical label in these designs |
|---|---|
| Wireless local network | Wi-Fi |
| Nearby audio and devices | Bluetooth |
| Current playback path | Audio Source |
| Nearby-device reception | Bluetooth Receiving |
| Apple receiver mode | AirPlay Receiving |
| Local files | Local Playback |
| Sound adjustments | Sound; Equalizer for the preset/editor destination |
| Installed app integrations | Apps; Weather and Last.fm retain their own names |
| First-use instruction surface | Help & Gestures, a single static guide reachable from Apps |

Quick Settings keeps the existing always-visible brightness slider and uses icon-first tiles for Wi-Fi, Bluetooth, Audio Source, Equalizer, Sleep Timer, and Outdoor Mode, with concise current values and clear active/inactive states. Wi-Fi and Bluetooth taps retain the immediate toggle; holding either opens its dedicated list. Source tap opens Audio Source. Live status stays inline and does not consume a separate tile. The drawer currently shows up to six selected tiles (five when playback controls are enabled). Keep useful existing shortcuts and the playback-controls option within that cap. The Theme picker is one scrollable list with Sorane first, then all eight diskOS themes; Daylight and Night remain separate Appearance settings. See the Settings package for both scrolled and unscrolled Daylight/Night mockups.

The Custom EQ naming, rename, deletion, and clearing enhancement from product evolution #70 is deferred. These packages may identify **Sound → Equalizer/Custom EQ** as its future information-architecture home, but must not design its management behavior as though implemented.

## Shared implementation boundary

After visual approval, implementation remains inside the existing C/LVGL screens and theme kits. Reuse existing screen roots, callbacks, persistence, firmware guards, and system services. Help & Gestures is the only proposed new page, justified by first-time users currently needing the written tour to discover the essential gestures; it documents existing actions and adds no gesture logic. Keep Open Sky presentation scoped to Open Sky unless a shared behavior is specifically approved; preserve original-theme screens and access. The connectivity redesign is visual and navigational only and must not introduce speculative Wi-Fi/Bluetooth reliability, driver, protocol, or source-switching changes. Weather and Last.fm remain optional integrations. Screensaver changes retain all currently supported styles and configuration.

Implementation order after approval: R06b settings/navigation and shared row treatments first; R06c connection and source states integrated with canonical destinations; R06d Apps and first-use help last. Keep each lane's source-file ownership in its package and coordinate shared rows, theme roles, labels, and transitions before code changes.

## Review basis

- [Roadmap #57](https://github.com/wihlarkop/sorane/issues/57) and [Product evolution #70](https://github.com/wihlarkop/sorane/issues/70).
- Approved [Open Sky Playback & Audio mockups](../playback-audio/open-sky-playback-audio-mockups.svg), [Home mockups](../../r02/open-sky-home-mockups.svg), [Song Info mockups](../r05-song-info/open-sky-song-info-mockups.svg), and [Artwork & Lyrics mockups](../r05-artwork-lyrics/open-sky-artwork-lyrics-mockups.svg).
- Existing product behavior in [the screen tour](../../../TOUR.md), [design system](../../../DESIGN_SYSTEM.md), and current diskOS screen sources.
- Requested merged baseline: `77391bc914a3f718e45c7d64886aab09bc7d7c50`. The accessible local checkout is clean at `d492bacaf763d51d50f2732278a7ae6d936b2212`, the accepted R06a commit and second parent of the merge. Its tracked tree matches the requested merge exactly; `origin/main` also points to that merge. Git could not move the local branch pointer because `.git` is read-only, but the source content used for this design is the merged source tree. The design files are authored in the writable working tree without altering Git metadata.

