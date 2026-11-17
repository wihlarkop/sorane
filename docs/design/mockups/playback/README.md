# Playback mockups

All files are editable 360×360 SVG screen states built on the approved DE Hybrid v1 palette and typography. They use a true circular viewport and radius-156 safe guide. The latest owner direction makes navigation gesture-first: no visible Back, Home-arrow, Lyrics-action, or previous/next transport buttons remain in this expanded set.

| File | State and interaction |
| --- | --- |
| `home--now-playing.svg` | Home carousel, Now Playing selected |
| `home--library.svg` | Home carousel, Library selected |
| `home--queue.svg` | Home carousel, Queue selected |
| `home--collections.svg` | Home carousel, Collections selected |
| `now-playing--playing.svg` | Playing state, central Play/Pause, seek and artwork track swipe |
| `now-playing--paused.svg` | Paused state; central glyph changes to Play |
| `now-playing--seeking.svg` | Enlarged visible 192×48 seek hit zone and active thumb |
| `now-playing--long-title.svg` | Two-line title wrap test; stress label is not part of the shared catalog |
| `artwork-focus--default.svg` | Dark immersive artwork; swipe up for Lyrics |
| `artwork-focus--lyrics-hidden.svg` | Lyrics hidden state after downward gesture |
| `artwork-focus--lyrics-visible.svg` | Upward reveal with active original fixture line over art |
| `lyrics--active.svg` | Synchronized active line with original-fixture disclaimer |
| `lyrics--empty.svg` | Known-empty lyric state |
| `lyrics--unavailable.svg` | Absent/unavailable lyric data |

## Interaction notes

- Home left/right swipes change the selected destination; tap/Enter opens it. Edge gestures are reserved for Global Menu and route return.
- Now Playing keeps only the central Play/Pause action and seek. A cover tap opens Artwork Focus; horizontal art swipes change tracks. Seek follows the pointer 1:1 and release commits the position.
- Artwork Focus up-swipe reveals the current lyric line; down-swipe hides it. A leftward swipe from the right display edge returns to Now Playing. Lyrics uses a leftward edge return to Artwork Focus while its body scrolls vertically.
- Lyrics active, known-empty, and absent/unavailable states remain distinct. The original fictional fixture always carries “not released track lyrics.”
- Gesture, motion, edge thresholds, keyboard mapping, and reduced-motion behavior are detailed in [the interaction contract](../../interaction-motion.md).

These are design-only vectors. Their inclusion does not imply that HUX PR #44 is merged or that any screen has passed native LVGL/device acceptance.
