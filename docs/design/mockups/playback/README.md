# Playback mockups

All files are editable 360×360 SVG screen states using the approved DE Hybrid v1 palette and typography, with a true circular viewport and radius-156 safe guide. Navigation stays gesture-first: there are no Back, Home-arrow, or Lyrics-action buttons. Now Playing keeps the owner-required Previous | Play/Pause | Next transport row.

| File | State and interaction |
| --- | --- |
| `home--now-playing.svg` | Home carousel, Now Playing selected |
| `home--library.svg` | Home carousel, Library selected |
| `home--queue.svg` | Home carousel, Queue selected |
| `home--collections.svg` | Home carousel, Collections selected |
| `now-playing--playing.svg` | Playing state: Pause action plus Previous/Next and seek |
| `now-playing--paused.svg` | Paused state: Play action plus Previous/Next and seek |
| `now-playing--seeking.svg` | Playing while seeking: Pause action, Previous/Next, and visible 192×48 seek zone |
| `now-playing--long-title.svg` | Two-line title wrap stress test with complete transport row |
| `artwork-focus--default.svg` | Dark immersive artwork; swipe up for Lyrics |
| `artwork-focus--lyrics-hidden.svg` | Lyrics hidden state after downward gesture |
| `artwork-focus--lyrics-visible.svg` | Upward reveal with active original fixture line over art |
| `lyrics--active.svg` | Synchronized active line with original-fixture disclaimer |
| `lyrics--empty.svg` | Known-empty lyric state |
| `lyrics--unavailable.svg` | Absent/unavailable lyric data |

## Interaction notes

- Home is the four-destination icon-first carousel. One large icon and its readable label are centered, with smaller adjacent destination previews; swipe left/right outside both 24 px edge bands to slide between Now Playing, Library, Queue, and Collections. Tap/Enter opens the centered destination. The retired Global Menu's former left-edge gesture is unassigned. The Home gesture visual is a proposal; browser pointer-up verification is **NOT VERIFIED**.
- Now Playing has direct Previous, Play/Pause, and Next targets sized 48/56/48 px. The Previous and Next glyphs use triangle-plus-bar media symbols. Playing shows Pause; paused shows Play. A cover tap opens Artwork Focus. Optional horizontal artwork track swipes are **NOT VERIFIED** in the browser preview; buttons remain the direct path.
- Artwork Focus up-swipe opens Lyrics; down-swipe returns to the hidden-Lyrics Focus state. A leftward swipe from the right display edge returns to Now Playing. Lyrics uses the same leftward edge return to Focus. Gesture transitions are **NOT VERIFIED** in this browser run; lyric-body vertical scrolling is also **NOT VERIFIED** in the gallery.
- Lyrics active, known-empty, and absent/unavailable states remain distinct. The original fictional fixture always carries “not released track lyrics.”
- Gesture, motion, edge thresholds, keyboard mapping, and reduced-motion behavior are detailed in [the interaction contract](../../interaction-motion.md).

These are design-only vectors. Their inclusion does not imply that HUX PR #44 is merged or that any screen has passed native LVGL/device acceptance.
