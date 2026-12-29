# Open Sky redesign: Home and Now Playing

Status: visuals (Library added the same day) approved by the owner on 2026-12-29. **Not to be implemented until the owner says so.**

## Intent
A Sorane theme must differ in layout and function, not only in colour. Base: the old diskOS Open Sky mockups (`main:docs/design/`), reworked for `discui` on the 360x360 round screen. Goal: the sky stays visible and content follows the circle.

## Scope
Open Sky only. discFW Dark keeps its layout and stays the default. Other presets stay colour variants. No layout differences between sky phases.

## Approaches considered
- Home: A old single-icon carousel (hidden items); **B carousel with neighbours, dots and mini player (chosen)**; C four-shortcut dock and B+C paged dock (rejected: looks bad with odd item counts).
- Now Playing: A full-screen artwork (loses the sky); **B round cover on the sky (chosen)**.

## Home (`assets/opensky-home.png`, option B)
- Status, large clock, date.
- Carousel: Library, Albums, Favorites, Playlists, Folders, Queue, Audio source, Settings. Current item large, neighbours dimmed, position dots. Swipe to move, tap to open.
- Mini player: cover, title, artist, format, progress, play/pause. Swipe: previous/next. Hold: Queue. Tap: Now Playing. With nothing playing: resume last or shuffle all.

## Now Playing (`assets/opensky-nowplaying.png`)
- Time and battery, format line, round cover with a thin white frame, title, artist, previous / play / next, Queue button left, menu button right (EQ, Beam, Sleep timer and the existing items), progress ring at the edge.
- Tap cover: play/pause. Double tap: favorite, a heart shows briefly. Hold and turn: seek (existing behaviour). Swipe on cover: previous/next. Swipe up: lyrics on the sky, song info if there are none. Swipe down: back to the player view.
- No cover art: note icon in the circle. Cover is still by default; spinning stays a Cover style choice.

## Library and lists (`assets/opensky-library.png`, option A, chosen over a round-cover grid)
- Glass capsule rows following the circle, initial or icon circle on the left, item counts on Library categories.
- A to Z arc on the right edge to jump. "Shuffle all" first in album, artist and song lists. Hold a row: Play next, queue, favorite, add to playlist.
- The same row style applies to Folders, Queue, Playlists and Settings.

## Living sky (all four ideas approved, `assets/opensky-living-sky.png`)
1. The sky follows the clock: dawn, day, dusk, night (stars at night). On Home the sun or moon on the edge ring shows the time of day. Replaces the manual Light/Dark switch; the user can still lock one. With no valid clock, use day.
2. On Now Playing the knob of the progress ring is the sun, the moon at night; it is what you drag to seek.
3. The horizon (lower part of the sky) takes a colour from the current cover, only as far as text contrast stays at 4.5:1; no cover, no tint.
4. Screensaver: large clock with the sun's arc and position.
Static gradients and circles only; change the sky at phase changes, not every frame.

## Merges, features and optimisations (approved 2026-12-29)
- Home menu: Library, Albums, Favorites, Playlists, Folders, Connect, Settings. Queue leaves the menu (it has a button on Now Playing). Audio source, Bluetooth, Beam and AirPlay become one Connect page. This replaces the eight-item list above.
- Cover Flow becomes a view toggle inside Albums.
- Sunset sleep timer: the sun sets on the ring, volume fades, playback stops.
- Constellation journal: each album heard to the end becomes a star (the view of listening statistics).
- Resume offered on Home after power-on.
- "Surprise me": plays one whole random album.
- Language change applies without restarting the UI; Cover Flow loads a large library without blocking.

## Constraints
- Left-edge swipe stays Back and top swipe stays quick settings.
- Touch targets at least 44 px, inside the circle. One cover decode, same memory use as today.
- Existing behaviour stays reachable; discFW Dark stays pixel-identical.

## Left to the implementer
Animation timing, exact spacing, icons from the existing symbol set.

## Later pages
Settings, screensaver, song info. Each needs its own mockup and approval.

## Quick Settings (approved 2026-12-29: option A, edge arcs)

- Volume is an arc on the left edge, brightness an arc on the right edge.
- Song card on top: swipe for previous/next, tap for Now Playing, play/pause on the card. The separate transport buttons are removed.
- Four round toggles: Wi-Fi, Bluetooth (hold opens their pages, as today), Sleep timer, EQ.
- Charge limit toggle shows only while powered. Home and Settings buttons are removed.
- Status line (time, battery) stays.

## Screensaver (approved 2026-12-29: option C, selectable)

- Default: sky stays, large clock, small song title, the sun arc shows song position while playing (time of day when idle).
- Alternative in Settings: round cover in the middle with a small clock above.
- Vinyl and analog-clock savers are dropped from scope (recommended with the choice; owner may still object).

## Settings (approved 2026-12-29: 13 pages become 6)

- Sound (Playback, Audio), Display (Display, Lock screen, theme, screensaver), Buttons, Battery & power, Library, System (Time, System, About).
- Wi-Fi and Bluetooth move into the Connect page.
- Capsule rows as in Library, each showing its current value.

## Lyrics and song info (approved 2026-12-29)

- Timed lyrics: current line large in the middle, others fade with the circle; tap a line to seek. Untimed: scrolling text. No lyrics: song info (format, sample rate, bitrate, album, year; play count once listening statistics exist).
- Sideways swipe between lyrics and info, swipe down to return, dimmed sky behind.
- Wanted: online lyrics. Order: SD card file, embedded tag, then lrclib.net (no API key; as the diskOS `ui/lyrics.c` already does). Setting to turn it off; save results to avoid refetching. discui has no online fetch yet; TLS on the discfw image is not verified.

## Connect page (approved 2026-12-29)

- Wi-Fi status at the top, then two groups: audio out (headphone/line, Bluetooth, Cast speaker, AirPlay speaker) and audio in (AirPlay, Bluetooth, USB DAC).
- One active output, marked; tap to switch, hold for device settings; scan starts when the page opens.
- Now Playing shows a small label while playing to a speaker; tapping it opens Connect.
- Only inputs the firmware really supports are listed (to be checked at implementation).

## Constellation listening journal (approved 2026-12-29)

- One star per day with listening, brighter with more time; a month forms one constellation, consecutive days joined.
- Tap a star for that day (minutes, top song, replay); swipe for other months; monthly total, top artist and album in the middle.
- Stored only on the SD card, never sent anywhere; can be cleared or turned off.
- Opened from Library, or by tapping the sun/moon on Home. No new Home menu entry. Builds on the listening statistics work (Batch C).

## Volume indicator, first boot, default theme (approved 2026-12-29)

- Hardware volume keys show the same left-edge arc as Quick Settings.
- Boot shows a sunrise; first use asks language, then Wi-Fi.
- Open Sky becomes the default theme once it passes on the device; discFW stays selectable.

## EQ (approved 2026-12-29: cloud-shaped, three levels)

- Pick a sound: swipe presets, heard immediately, the cloud shape follows; hold A/B to compare with flat.
- Adjust: three drag points (Bass, Vocal, Treble), save under a name.
- Advanced: the existing band editor and preset import/export. Presets stay per output device.

## Implementation batches (order approved 2026-12-29; start only when the owner says so)

- OS-1 Foundation: sky by clock, sun/moon, capsule style, edge arcs, per-theme layout mechanism, Home.
- OS-2 Playing: Now Playing, lyrics (with online fetch), song info, volume indicator.
- OS-3 Finding music: Library, Albums with Cover Flow view, Folders, Queue, Playlists, Surprise me, resume after power-on.
- OS-4 Controls: Quick Settings, Connect, six-page Settings, EQ.
- OS-5 Finish: screensaver, sunset sleep timer, constellation, boot and first run, default theme.
- Each batch is shown as screenshots for approval. discFW theme stays unchanged. Recommended: device test after OS-1.

## Lists are straight (owner decision 2026-12-29, replaces "rows following the circle")

- Open Sky lists (Library, Folders, Queue, Playlists, Settings) use equal-width capsules in a straight column, fading at the top and bottom. No curved indent. The library PNG mockup is outdated on this point.
- discFW theme keeps its curved rows.

## Weather on the sky (approved 2026-12-29, part of OS-5)

- The sky follows the local weather (clear, cloudy, rain, thunder), small temperature under the date. Still drawings, no animation.
- Location: city typed by the user. No automatic IP location.
- Off by default; fetch at most every 30-60 minutes and only on Wi-Fi; offline falls back to the clock sky.
- diskOS `ui/weather.c` already uses wttr.in (no API key). HTTPS on the discfw image is not verified.
- Note for the settings text: the weather service still sees the request's IP address, as any internet request does.
- Map every weather code the service can return, each with day and night looks: clear, partly cloudy, cloudy, overcast, fog/mist, drizzle, rain, heavy rain, thunderstorm, sleet/freezing rain, ice pellets, snow, heavy snow/blizzard. An unknown code falls back to the clock sky.
