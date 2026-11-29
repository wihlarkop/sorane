# Connectivity and Audio Sources

**Design status:** owner review requested; no product code changed.  
**Reference baseline:** merged `main` `77391bc914a3f718e45c7d64886aab09bc7d7c50`; this documentation-only work was inspected from its accepted R06a parent `d492bacaf763d51d50f2732278a7ae6d936b2212`. Connectivity files are unchanged between those two trees.  
**Scope:** Wi-Fi, Bluetooth, and Audio Source surfaces in Open Sky Daylight and Night. Eight original diskOS themes keep their current layouts and behavior.

## Product intent

Make radio state, the active audio route, and the next useful action understandable at a glance. Treat Wi-Fi and Bluetooth as setup and connection tools, and Audio Source as the single place to choose where sound comes from. Keep returning to local music obvious. Preserve working diskOS behavior and supported modes; do not add connection logic or claim new reliability.

## Existing screen and function audit

| Surface | Existing behavior and evidence | Decision | Open Sky direction |
| --- | --- | --- | --- |
| Wi-Fi list (`SCR_WIFI`) | The page toggles Wi-Fi, starts discovery when opened, lets the user rescan, puts the current network first, and opens a saved or found network. It reports radio-off, scanning, empty, and failure conditions. Existing worker/supervisor owns readiness, reconnect and UI updates. `ui/wifi.c` | **Adapt** | Retain the list and radio control; add a compact, prominent current-link summary with status and IP only when confirmed. Keep the scan action visible. Make “Searching” and “No networks found” distinct. Do not duplicate network setup as a second destination. |
| Wi-Fi connection | Selecting a protected network opens the existing password entry. The connection may take up to 75 seconds; IP/router are shown only after a ready link. Failures retain actionable retry paths. `ui/wifi.c`; `docs/TOUR.md` “Wi-Fi and Bluetooth” | **Keep; adapt presentation** | Show “Connecting to [network]” with an indeterminate indicator, then confirmed connected or a specific connection failure. Keep password masking and the current retry path. A failed attempt must not imply the saved profile was deleted. |
| Wi-Fi details (`SCR_WIFI_INFO`) | Connected/saved network information is populated asynchronously; RSSI, security and link details can be unknown. Forget removes matching saved profile(s), with safeguards around pending edits. `ui/wifi.c` | **Adapt** | Title the page with the actual network name. Put connection status first, show only observed values, and keep the existing Forget action separated and confirmed. There is no separate Wi-Fi Disconnect action today; do not add one in this batch. If the link is lost, retain the page and report “Disconnected” rather than inventing an IP. |
| Bluetooth list (`SCR_BT`) | Radio toggle and scan; discovered/paired devices open details or pairing. The screen waits non-destructively for adapter readiness and stops waiting if the user leaves. `ui/bt.c` | **Adapt** | Separate “Nearby” from “Paired” by short section labels; show connected device first with a “Connected” status. During discovery say “Searching nearby”. Keep manual rescan. Preserve radio-off and adapter-starting states. |
| Bluetooth pairing and connection | A discovered device may require pairing; paired devices can connect. Connection and service checks are asynchronous. Failures identify the step and retain retry. `ui/bt.c`; `docs/TOUR.md` | **Keep; adapt feedback** | Show the target device name and one current action (“Pairing…”, “Connecting…”, “Couldn’t pair”, “Couldn’t connect”). Never show a stale checkmark as a confirmed active connection. Keep existing system pairing flow and supported device behavior. |
| Bluetooth details (`SCR_BT_INFO`) | Details begin with “Checking…”; name/address, connection and paired values can be unknown. Rename applies a local nickname. Actions include Use for audio, Connect/Disconnect and Forget. Bluetooth receiving is described as beta. `ui/bt.c`; `docs/TOUR.md` | **Adapt** | Make connection status primary. Keep Rename, Connect/Disconnect and Forget available in context. Keep “Use for audio” only when eligible, and preserve the current route restrictions while Beam or AirPlay Receiving is active. Label Bluetooth Receiving as a separate source choice; do not imply the receiver path is production-equivalent to local playback. |
| Audio Source (`SCR_WORKMODE`) | One picker contains Local Playback, Bluetooth Receiving, AirPlay Receiving, USB DAC and USB Storage. AirPlay Receiving is omitted unless the current firmware supports it. USB Audio is an output route and is intentionally not a source row. `ui/modes.c` | **Keep; redesign presentation** | Retain one destination for all five supported sources. Use clear subtitles and a single selected state tied to confirmed mode. Keep a clear Local Playback return route. Show AirPlay only when supported, and never show test-only output routing in the normal picker. |
| Settings/Quick Settings links | Settings currently opens Wi-Fi and Bluetooth detail surfaces and source selection through existing callbacks. Wi-Fi/Bluetooth tap tiles toggle immediately and holds open their pages; Source tap opens the picker. `ui/settings.c`, `ui/quicksettings.c`, `ui/modes.c` | **Combine routes, not screens** | Use Settings > Connectivity as the normal full-settings destination. Preserve immediate Wi-Fi/Bluetooth tap toggles and Source tap-to-picker. Keep the same existing Source tap route; no duplicate hold gesture or intermediate Settings > Connectivity hop. |

### Keep / Adapt / Redesign / Combine / Retire / Add summary

- **Keep:** all existing scan, connect, pairing, password, device-detail, rename, disconnect, forget, source-switch and firmware-gating behavior.
- **Adapt:** visual hierarchy, compact confirmed status, readable progress/failure feedback and circular-safe spacing for Daylight and Night.
- **Redesign:** the Audio Source picker as a clear five-mode choice with active route and return-to-local orientation.
- **Combine:** Wi-Fi, Bluetooth and Audio Source entry points under one Settings > Connectivity destination; retain dedicated screens there and as direct Quick Settings long-press destinations. Quick Settings taps preserve their current immediate actions.
- **Retire:** no supported mode or action. Remove only duplicate navigation labels if the parent settings information architecture provides a clearer single destination; do not remove underlying routes or original-theme entries.
- **Add:** no new connection feature. The useful addition is a visible, truthful active-source summary and a consistent return-to-Local affordance where the current screen permits it.

## Proposed navigation and flows

```text
Settings > Connectivity
  Wi-Fi       -> Wi-Fi networks -> select -> password (if needed) -> connecting -> network details
  Bluetooth   -> Devices -> nearby device -> pair/connect -> device details
  Audio Source -> Local / Bluetooth Receiving / AirPlay Receiving* / USB DAC / USB Storage

Quick Settings
  Tap Wi-Fi tile       -> immediate radio toggle
  Hold Wi-Fi tile      -> same Wi-Fi list used by Settings
  Tap Bluetooth tile   -> immediate radio toggle
  Hold Bluetooth tile  -> same Bluetooth list used by Settings
  Tap Source tile      -> open the current Audio Source picker

* AirPlay Receiving is shown only on supported firmware.
```

Back always returns to the screen that opened the surface. Detail pages return to their corresponding list. Quick Settings holds open the dedicated Wi-Fi/Bluetooth screens directly; they do not route through Settings > Connectivity. Wi-Fi/Bluetooth taps keep their immediate radio toggles. Source tap keeps opening Audio Source and has no redundant long-press action. From an external source, Audio Source remains the predictable route back to Local Playback. When switching would stop an active/uncertain AirPlay Receiving session, keep the existing confirmation. USB Storage retains the upstream safe-eject/return behavior. No new modal, nesting level, or route is proposed.

## Visual and interaction proposal

The accompanying [Daylight and Night mockups](connectivity-audio-sources-mockups.svg) show five representative pages per appearance: Wi-Fi networks, network details, Bluetooth devices, Bluetooth device details, and Audio Source. Both variants retain the accepted Open Sky clear-sky gradient, typography hierarchy, semantic contrast, muted glass surfaces, small blue accent, and 44 px minimum primary targets. Every device screen is drawn inside a 360 × 360 circular mask; critical labels and actions stay inside the central safe area. Multilingual SSIDs/device nicknames use the existing user-text font role; long values wrap or truncate with detail available on the next page.

The SVG uses an actual gradient circle clipped to the physical display shape; there is no opaque rectangular page background that can reintroduce the solid-background regression. Product implementation must continue to use the established theme surface/background roles and full-screen theme gradient behavior.

### Required states

| State | Wi-Fi | Bluetooth | Audio Source |
| --- | --- | --- | --- |
| Disabled | Radio switch off, “Wi-Fi is off”; no fake empty network result. Enable remains an explicit action. | Radio off state; no “no devices” copy. Enable remains explicit. | Current Local selection remains readable; receiving modes stay available according to existing support. |
| Searching | Indeterminate “Searching for networks…” and rescan disabled only while its request is active. Empty completion becomes “No networks found” with Rescan. | “Searching nearby…”; no devices is a separate completion state with Scan again. | No fabricated scan state; source list remains responsive. |
| Connected | Current network pinned first with “Connected”; show IP only after confirmed readiness. | Current connected device pinned first with “Connected”; paired state does not imply connected. | Confirmed selected mode has check and “Active source”; pending transitions have progress, not a premature check. |
| Connecting / reconnecting | “Connecting to [SSID]” / “Reconnecting to [SSID]”; use an indeterminate state and retain cancellation/back behavior from existing logic. | “Connecting to [name]” / “Reconnecting to [name]”; distinguish adapter starting. | “Switching to [source]” until the existing mode state settles. |
| Authentication / pairing | Protected network password sheet; masked entry, show/hide if already supported, Connect and Cancel. Wrong password/auth failure names the failed step and offers retry. | Pairing request/confirmation stays in existing system flow; show target name and waiting state. Pair failure offers retry. | If the chosen route requires an existing upstream confirmation, keep that prompt; do not invent auth for sources that do not ask. |
| Failure | Keep saved profile and current link state distinct. Show one short reason if known; offer Retry/Rescan. | Pairing, connection and adapter failures remain distinct; offer retry without leaving an ambiguous selected check. | Explain “Couldn’t switch to [source]” and retain the prior confirmed active source. |
| Disconnect / forget | Connected network details expose Disconnect only if supported by the current UI behavior; Forget remains a separated confirmed destructive action. | Details expose Disconnect/Forget with confirmation; rename remains available and device-side nickname semantics are unchanged. | Returning to Local preserves the current AirPlay confirmation path and USB storage safety behavior. |
| Returning to local | Link state remains independently visible; Wi-Fi is not silently disabled. | Bluetooth radio remains independently visible; source switching does not silently forget/unpair the device. | Local Playback selected only after switch settles; AirPlay Receiving's existing stop/return confirmation is preserved. |

Avoid fake percentages, “Connected” from a saved profile, fabricated IP/signal values, ambiguous red-only errors, and a single generic “Failed” message for authentication, pairing, source switch and service startup.

## Implementation scope and ownership

Design review only. If approved, lane ownership should remain narrow:

- `ui/wifi.c`: Open Sky rendering for Wi-Fi list/detail and their already-supported states; retain workers, timers, password prompt, retry and Forget behavior.
- `ui/bt.c`: Open Sky rendering for device list/details and current asynchronous state; preserve pairing, nickname, connection and forget behavior.
- `ui/modes.c`: Open Sky styling/status treatment for Audio Source; preserve the existing supported-mode list, route transitions, confirmation and source/output distinction.
- Shared theme-kit/background/typography touchpoints only if needed to match the accepted Open Sky theme; coordinate with the R06b parent owner before editing shared files.
- No changes to `ui/radio_wifi.c`, `ui/radio_bt.c`, connection workers, driver, firmware maps or reliability policy in this visual batch. Wi-Fi/Bluetooth reliability questions remain separate diagnostics.
- No new page root or feature is proposed. All original diskOS themes retain existing source selection and connection behavior.

## Manual physical acceptance checklist

Run only after owner visual approval, from the source-matching native build on the physical Disc. This package records a checklist; no build, deployment, or device acceptance was performed here.

- [ ] Daylight and Night both show the full sky/deep-blue gradient to the circular edge, with no black/solid rectangular background, clipping seam, or text in the edge band.
- [ ] Settings Connectivity rows open the same Wi-Fi, Bluetooth and Audio Source destinations used by the current shortcuts; Wi-Fi/Bluetooth long-presses open their dedicated lists directly, their taps still toggle immediately, and Source tap opens Audio Source. Back returns to the exact prior page.
- [ ] Wi-Fi off, enabling, searching, no-results, connected, connection/reconnection, protected password, wrong-password/failure, retry, detail, and Forget confirmation all remain distinguishable and usable.
- [ ] Current network stays first while connected; IP/router/security/signal are shown only when reported; long and multilingual SSIDs remain legible.
- [ ] Bluetooth off, adapter-starting, searching, no-results, pairing, paired-disconnected, connecting/reconnecting, connected, pair/connect failure, detail, Rename, Use for audio, Disconnect and Forget remain truthful and reachable.
- [ ] The active Bluetooth device is visually distinct from merely paired or discovered devices; audio routing restrictions while Beam/AirPlay is active still explain the next step.
- [ ] Source picker includes Local, Bluetooth Receiving, AirPlay Receiving only on supported firmware, USB DAC and USB Storage; selected status follows actual settled mode.
- [ ] Switching to Bluetooth/AirPlay receiving, USB DAC, USB Storage and back to Local preserves the current mode transitions and prompts; local return is obvious and does not imply a radio was forgotten or turned off.
- [ ] Failure and retry leave the previous confirmed source clearly selected; no fake progress percentage or stale checkmark appears.
- [ ] Minimum touch targets remain comfortable on the circular screen; physical back/touch gestures do not conflict with list scrolling or sheet actions.
- [ ] Original eight themes still reach all existing modes and keep their current behavior.

## Evidence and references

- Navigation roots: `ui/screens.h` (`SCR_WIFI`, `SCR_WIFI_INFO`, `SCR_BT`, `SCR_BT_INFO`, `SCR_WORKMODE`).
- Wi-Fi UI/state implementation: `ui/wifi.c`; source entry: `ui/settings.c` (`apply_wifi`, `apply_bt`, `apply_workmode`).
- Bluetooth UI/state implementation: `ui/bt.c`.
- Source modes and firmware gate: `ui/modes.c` (`MODES`, `receiver_available()`, source-mode transitions).
- Existing user flow, supported firmware and 75-second Wi-Fi timeout: `docs/TOUR.md` sections “Network and apps” and “Wi-Fi and Bluetooth”.
- Hardware boundary: `docs/HARDWARE.md` section 8 states AP6212/BCM43438 is 2.4 GHz only and Bluetooth uses UART; no new radio capability is proposed.
- Approved visual references: `docs/design/roadmap57/playback-audio/open-sky-playback-audio-mockups.svg`, `docs/design/roadmap57/r05-song-info/open-sky-song-info-mockups.svg`, and `docs/design/r02/open-sky-home-mockups.svg`.
