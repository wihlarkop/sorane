# Playback mockups

All files are editable 360×360 SVG screen exports. Each uses the approved DE Hybrid v1 light/dark palette, typography, vector cover motif, 48 px control targets, and a visible radius-156 safe-area guide. The SVG title/description identify the state; transport symbols follow the v1 previous/next direction.

| File | State and interaction |
| --- | --- |
| `home--now-playing.svg` | Home carousel, Now Playing selected |
| `home--library.svg` | Home carousel, Library selected |
| `home--queue.svg` | Home carousel, Queue selected |
| `home--collections.svg` | Home carousel, Collections selected |
| `now-playing--playing.svg` | Playing state, progress, previous/pause/next |
| `now-playing--paused.svg` | Paused state; play replaces pause |
| `now-playing--seeking.svg` | Enlarged visible 192×48 seek hit zone and active thumb |
| `now-playing--long-title.svg` | Two-line title wrap test; stress label is not part of the shared catalog |
| `artwork-focus--default.svg` | Dark art focus with separate Back and Lyrics targets |
| `artwork-focus--lyrics-hidden.svg` | Downward-return state with explicit hidden cue |
| `artwork-focus--lyrics-visible.svg` | Upward reveal with the active original fixture line over art |
| `lyrics--active.svg` | Synchronized active line, fixture disclaimer visible |
| `lyrics--empty.svg` | Known-empty lyric state and Back action |
| `lyrics--unavailable.svg` | Absent/unavailable lyric data and Back action |

## Interaction notes

- Home horizontal swipes change the selected center destination; a tap opens it. The neighbor labels are previews, not separate small hit targets. Left/right focus navigation changes selection and Enter opens it. Vertical-dominant movement cancels.
- On Now Playing, artwork opens Artwork Focus. Playback controls remain discrete 48×48 (side) and 56×56 (primary) targets. The seeking state shows the full seek hit region; drag follows the pointer, release commits the position, and cancellation returns to the prior playhead.
- In Artwork Focus, Back is outside the art swipe area. An upward image swipe reveals the current lyric line; a downward image swipe hides it. The separately labeled Lyrics button opens the full Lyrics presentation. Back from Focus returns to Now Playing.
- Lyrics Back returns to Artwork Focus. Active, known-empty, and absent/unavailable states remain distinct. Original fixture text always carries the “not released track lyrics” disclaimer.
- The illustrations show state, not a timed production animation. Timing/easing and reduced-motion behavior are specified in the shared motion handoff.

These are design-only vectors. Their inclusion does not imply that HUX PR #44 is merged or that any screen has passed native LVGL/device acceptance.
