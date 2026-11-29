# Apps, Weather, Last.fm, and first-use help

## Design intent

Open Sky remains centered on listening. Optional online tools stay out of the everyday playback path, have clear status and privacy cues, and remain reachable when wanted. A small Help & Gestures guide makes the round-screen navigation discoverable without changing accepted Home or playback layouts.

These are proposed designs for owner review, not approved implementation. The inspected checkout is `d492bacaf763d51d50f2732278a7ae6d936b2212`; the requested merged baseline is `77391bc914a3f718e45c7d64886aab09bc7d7c50`. The design-only worktree could not switch branches because `.git/index.lock` creation was denied. The audited Apps, Weather, and Last.fm files are present at both refs; the new merged commit contains the accepted R06a changes.

## Existing screen and functionality audit

| Surface | Current behavior | Decision | Proposed treatment |
| --- | --- | --- | --- |
| Apps launcher (`SCR_APPS`) | Two-column scrolling tile grid. Last.fm and installed apps from `/usr/data/apps` are listed. Settings is hidden for Open Sky because Home already links to it; other themes retain the Settings tile. Weather is not a tile. | **Keep; adapt** | Keep the launcher and external-app takeover behavior. Add Weather and Help & Gestures as built-in optional destinations. Keep Settings hidden only in Open Sky. Give third-party tiles a clear “Installed app” grouping/label and preserve scrolling. |
| Weather (`SCR_WEATHER`) | The Home glance opens it in the shared Home behavior. Users can refresh, set a city/location, or return to automatic IP-based location. The app shows an update time; a failed refresh keeps the last accepted reading. Turning Weather off prevents new fetches, and the manual Weather screen reports that it is off. | **Keep; adapt** | Keep all controls and the existing last-good-reading rule. Because the accepted Open Sky kit hides the Home weather glance, expose Weather as an optional Apps tile. Show “Optional · uses Wi-Fi” and location/update provenance near the reading. Do not restore a persistent Home weather panel as part of this batch. |
| Last.fm (`SCR_LASTFM`) | Setup QR opens a local HTTP page for entering the user's API key/secret. A second authorization QR asks the user to allow the Disc on Last.fm. Connected state exposes Scrobbling, Disconnect, and pending offline scrobble count. Failed connections offer retry. Cast may scrobble; AirPlay send/receive do not. | **Keep; adapt** | Keep the service optional and preserve setup, authorization, queue, retry, toggle, and disconnect behavior. Replace the small beta/help copy with a concise consent and status explanation. Make “Scrobbling off” distinct from “not connected”; never imply AirPlay scrobbles. |
| Home weather entry | diskOS Home has a tappable weather line and fallback. The Open Sky kit marks that widget hidden to keep the Home surface focused. | **Keep hidden in Open Sky** | Do not reopen accepted Home. The new Apps entry supplies a clear destination for Weather when the glance is hidden. Original themes keep their current Home behavior. |
| Help & Gestures | There is no focused first-use guide; gestures are documented in the tour but not discoverable on-device. | **Add (lightweight)** | Add one static, scrollable “Help & Gestures” destination from Apps with the four essential navigation gestures and a short Now Playing shortcut. No tutorial overlay, account, telemetry, or new gesture. |

No optional service is promoted on Home or Now Playing. Weather and Last.fm remain subordinate to Library and playback tasks. No app store/catalog is proposed.

## Navigation and flows

```text
Home --swipe left--> Apps
                      ├─ Weather --> Weather status / Refresh / Set location / Use automatic location
                      ├─ Last.fm --> Setup QR --> authorize QR --> Connected / Scrobbling toggle / Disconnect
                      ├─ Help & Gestures --> read / scroll --> Back
                      └─ Installed app --> external app owns display and touch

Any built-in detail --left-edge swipe right or Back--> Apps
Bottom-edge swipe up--> Home
```

Apps stays a destination alongside Home, Library, and Search. The Help page is reached from the launcher rather than being injected into playback or shown on every startup. External applications continue to take over the display and input while active.

## Screen decisions and interaction details

### Apps

- Retain the two-column card grid and external-app discovery.
- Put Weather, Last.fm, and Help & Gestures in the built-in portion of the grid; external app cards follow.
- Use a short “Optional” cue on Weather and Last.fm. The cue communicates that music playback does not depend on network access.
- Keep dynamic external names intact, including long names; use existing wrap/truncation and vertical scrolling. Preserve multilingual labels and source font fallback.
- When there are no installed external apps, the three built-in choices still form a complete launcher. Do not show a dead “install apps” call to action.
- Do not add a redundant Settings destination in Open Sky. Leave Settings available in the eight original themes.

### Weather

- Keep current reading, location selection, manual refresh, automatic location, and timestamp.
- Make location source explicit: “Tokyo · automatic location” or “Tokyo · set by you”. Avoid claiming GPS; current automatic lookup is IP-based.
- Loading: “Checking weather…” plus the selected location; no fabricated temperature or progress percentage.
- No reading yet: “Weather unavailable” and keep Refresh, Set location, and Use automatic location available.
- Refresh in progress: disable repeat refresh and show “Updating…”.
- Request failure with a prior reading: retain the last good reading and show its update time plus a quiet “Couldn’t update” notice.
- Weather disabled: keep the existing off state and settings route. A manual refresh explains “Weather is off in Settings” and does not start a request.
- No Wi-Fi: show “Connect to Wi-Fi to update”; preserve location editing and the last valid reading.

### Last.fm

- Setup state explains the two user actions before showing a QR: scan to enter the user's own key and secret, then authorize the Disc. State that setup uses the local Wi-Fi network and that scrobbling can be turned off later.
- Waiting-for-keys and waiting-for-authorization states each name the next action. Do not merge them into a generic spinner.
- Connecting/authenticating has a concise busy state. Retry remains available on a recoverable failure.
- Connected state shows account name, Scrobbling On/Off, offline queue count when nonzero, and Disconnect. The switch is a direct control; queued count remains informational.
- Disconnected after explicit Disconnect returns to setup. If credentials remain but authorization needs renewal, show “Connect account” and “Re-enter keys”.
- Preserve truthful support boundaries: Cast scrobbles; AirPlay send/receive do not. Never display “Scrobbling” as active merely because credentials exist.
- Multilingual account names remain user data; wrap safely within the round safe area and preserve font fallback.

### Help & Gestures

One compact reference page, not a guided tour:

| Gesture | Result |
| --- | --- |
| Swipe left from Home | Apps |
| Swipe down from the top edge | Quick Settings |
| Swipe right from the left edge | Back one page |
| Swipe up from the bottom edge | Home |
| Swipe left on Now Playing | Track Actions and playback options |

Pair each gesture with a plain-language action, edge cue, and simple vector mark. Keep Back and Home reachable through existing visible controls where present; this page documents gestures and does not make them the only route. The page scrolls if localization or text-size settings require it.

## Visual mockups

- [Combined Daylight and Night gallery](apps-help-mockups.svg)
- [Daylight mockups](daylight.svg) · [Night mockups](night.svg)

Each SVG contains four 360 × 360 circular screens: Apps, Weather, Last.fm authorization, and Help & Gestures. Daylight follows the accepted saturated clear-sky-to-near-white gradient; Night follows the deep atmospheric blue palette with cyan accents. Every screen paints the full circular viewport with its gradient, uses translucent cards, keeps labels and touch targets inside the 280 px central safe diameter, and has no opaque full-screen surface that could expose the prior solid-background defect.

The SVGs are layout proposals; device values, names, QR payload, network state, and translated text must come from existing runtime data. The QR pattern is a nonfunctional placeholder.

## Implementation scope and file ownership proposal

Product implementation is deferred until visual approval.

| Concern | Likely owner files | Scope |
| --- | --- | --- |
| Open Sky Apps composition and built-in entries | `ui/apps.c`, `ui/theme_opensky.c` | Add Weather and Help destinations only in Open Sky; preserve Settings gating and external app launch. Keep parent/card backgrounds transparent so the theme gradient remains visible. |
| Weather status hierarchy | `ui/weather.c` | Open Sky styling for reading, source, update and empty/failure/disabled states; preserve fetch gates, last-good reading and controls. Do not modify network reliability. |
| Last.fm status and setup copy | `ui/lastfm_ui.c`, `ui/i18n/strings.tsv`, generated translation source as needed | Clarify setup consent, authorization, connected/disabled/retry states and labels without changing the Last.fm engine, credential flow, privacy boundary, or scrobble eligibility. |
| Help & Gestures view and route | `ui/screens.h`, `ui/screenmgr.c`, new `ui/help.c` or a theme-kit-owned view | One read-only page with existing gesture meanings. Choose the smallest existing screen registration pattern after source review; no new gesture logic. |
| Day/Night styling | `ui/theme_opensky.c` and Open Sky theme roles | Use theme roles and full-screen gradient; do not affect the eight original themes or accepted R01–R06a surfaces. |

Do not include the separate installer work. Keep Weather and Last.fm implementation-free of speculative connectivity changes. Keep Custom EQ naming, rename, delete, and clear work deferred to its separate backlog item.

## Manual physical acceptance checklist

- [ ] In Open Sky Daylight and Night, Home, Now Playing, Library, Search, and the accepted R06a screens remain visually unchanged; original eight themes retain their Apps and Settings access.
- [ ] Open Apps from Home using the established navigation. Weather, Last.fm, Help & Gestures, and installed app cards have clear labels and comfortable tap targets in the circular safe area.
- [ ] Apps remains readable when one or more external apps are installed; long and multilingual names do not collide with neighboring cards or the rim.
- [ ] Weather works with a current reading, first fetch, Wi-Fi off, service failure with and without a prior reading, Weather disabled, manual location, automatic IP location, and refresh already in progress. Failure never replaces a last good reading with invented data.
- [ ] Weather remains optional and does not interrupt playback; the Open Sky Home weather glance remains hidden, while original themes retain it.
- [ ] Last.fm setup QR, key-entry return, authorization QR, waiting, connected, Scrobbling off/on, queued count, reconnect/retry, and Disconnect remain usable. Verify that no track is submitted while Scrobbling is off and that AirPlay remains excluded.
- [ ] Help explains all listed gestures in plain language. Back, Home, and Quick Settings still perform their existing actions; leaving Help does not reset music or create a dead end.
- [ ] Check mixed Latin accents, Cyrillic, Japanese, Korean, and Chinese text in account/app names and location labels using the bundled user-text fallback.
- [ ] Check all page content and controls at the edge of the 360 × 360 circle; verify daylight/night gradient continuity around visible corners and screen edges, with no solid rectangle flash or uncovered black/white strips during transitions.
- [ ] Check idle behavior, touch response, and screen transitions for smoothness and no unnecessary animation or recurring resource use.

## Source audit references

- `ui/apps.c:86-99`: dynamic `/usr/data/apps` scan, built-in Last.fm tile, Open Sky Settings exclusion, and the current no-Weather-tile decision.
- `ui/weather.c:267-279,365-391,438-465,487-530`: optional fetch gating, reading freshness, location and refresh controls, disabled/no-Wi-Fi handling, and app rendering.
- `ui/lastfm_ui.c:89-145,150-176` and `ui/lastfm.c:971-1029`: setup/auth state flow, connection state, toggle, offline queue, and scrobble watcher.
- `ui/theme_opensky.c:27-28`: Open Sky hides Home weather; the Home and gesture behavior remains theme-owned/shared as currently implemented.
- `docs/TOUR.md:61-64,486-490` and `docs/PRIVACY.md:32-41`: gesture definitions, Weather, Apps, Last.fm, and online data disclosures.
- `docs/PRIVACY.md`: online request and data disclosure baseline.
- `docs/DESIGN_SYSTEM.md` and `docs/design/roadmap57/playback-audio/open-sky-playback-audio-mockups.svg`: type, 44 px target, safe-area, gradient, and accepted Open Sky visual reference.
