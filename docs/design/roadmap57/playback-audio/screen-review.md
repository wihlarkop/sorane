# Playback and audio screen review

## Approved direction

Keep all five screens and preserve their existing playback, navigation, equalizer, and Beam behavior. Adapt the Open Sky presentation and interaction only. Daylight and Night share the accepted layouts and Open Sky type, spacing, contrast, and battery status treatment. The eight original themes retain their current access and layout. Audiobook layouts and AirPlay receiver actions remain intact.

## Screen decisions

| Screen | Decision | Open Sky adaptation | Behavior retained |
| --- | --- | --- | --- |
| Now Playing Options | Keep; adapt | Title “Track Actions”; omit Favourite because Now Playing already exposes it; keep Add to Playlist, Song Info, Go to Album, and Go to Artist with roomier rows. | Existing action callbacks, empty-track handling, and casting restrictions. Other themes keep Favourite in the menu. |
| Now Playing Context Panel | Keep; adapt | Title “Playback Options”; label Up Next as “Queue”; omit the duplicate Lyrics entry when immersive artwork access is available. Show a small scrollbar only while the local panel can scroll. | Lyrics stays reachable through Artwork’s Lyrics Focus; when the current track has no artwork, a contextual Lyrics entry remains. Existing standalone Lyrics screen stays available in original themes. Conditional Chapters/Book details and AirPlay Return to Local/Source remain. |
| Playback / Tuning | Keep; adapt | Compact selectors with smaller value type, 44 px previous/next targets, clearer spacing between Play Mode and Equalizer, and a separated Custom EQ button. | All five play modes, 21 EQ choices, cyclic selection, live values, and receiver/audiobook restrictions. |
| Custom Equalizer | Keep; adapt | Four frequency bands plus master gain visible at a time, larger controls and labels, readable values, scroll cues, and horizontal band scrolling. Rename Open Sky “Flat” to “Reset EQ.” | Ten USER slots, master and all ten bands, ±12 dB range, exact existing reset behavior, firmware edit limits, and safety restrictions. Original themes retain “Flat.” |
| Beam / Connection Picker | Keep; adapt | Use larger device rows, 12 px row gaps, and a separated “Scan Again” button within the circular safe area. | Discovery and retry, empty/failure/no-Wi-Fi states, selection freshness, connecting/PIN, active sessions, and return to Disc. Device names and protocol labels stay visible. |

## Visual reference

The accompanying SVG shows the five Open Sky surfaces in Daylight and Night at 360 × 360. Daylight uses the approved clear-sky blue-to-near-white treatment; Night uses atmospheric deep blue and cool-white text with cyan accents. Both show an 85% battery status. Text and controls stay inside the circular display safe area. Labels and examples are illustrative; runtime data and conditional states continue to come from the existing diskOS logic.

## Physical acceptance

Review the checklist in the implementation pull request on the Disc. This source change does not authorize deployment or flashing.

## Source reference

The implementation is scoped to `ui/npmenus.c`, `ui/eqcustom.c`, `ui/cast_ui.c`, and the translated strings needed by these Open Sky labels. The eight existing themes and the installer workstream are outside the change.
