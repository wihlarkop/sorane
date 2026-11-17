# Gesture-first interaction and motion

This screen-set follow-up keeps the approved v1 tokens and replaces visible Back, carousel-arrow, Library-tab, and Lyrics-action controls with gestures. Previous and Next are the explicit exception: Now Playing keeps direct tap targets beside Play/Pause. The frozen v1 files remain unchanged. The current gallery uses gesture-first component and icon sheets; Back and Menu glyphs are not presented as current navigation.

## Navigation gestures

| Surface | Gesture | Result |
| --- | --- | --- |
| Home | Horizontal swipe left/right starting outside the 24 px edge bands | Move the selected destination through Now Playing, Library, Queue, and Collections; tap the selected card or press Enter to open it. The left edge is reserved for Menu; the right edge is reserved for return where a parent exists. |
| Any non-Home page or nested view | Swipe left starting within 24 px of the right edge, at least 48 px and horizontally dominant | Return to the previous route. Album/artist detail restores its Library tab and position; collection detail restores its category; Queue returns to Now Playing; Artwork Focus returns to Now Playing; Lyrics returns to Artwork Focus. |
| Any page | Swipe right starting within 24 px of the left edge, at least 48 px and horizontally dominant | Open Global Menu. Its route rows remain named tap targets. |
| Global Menu | Swipe left starting within 24 px of the right edge | Dismiss the overlay and restore the exact origin. There is no visible Close or Back button in this gesture-first variant. |
| Now Playing transport | Tap Previous or Next (48×48 px each); tap Play/Pause (56×56 px). Playing shows Pause; paused shows Play. | Direct track and playback actions with distinct media glyphs. The buttons sit below seek with separated hitboxes. |
| Now Playing artwork | Optional horizontal swipe within the artwork, away from both edge zones and the transport row | May change tracks alongside Previous/Next buttons. **NOT VERIFIED** in the browser preview; do not treat as the only track-navigation path. Tap artwork opens Artwork Focus. |
| Artwork Focus | Upward swipe on the artwork | Open Lyrics. Downward swipe returns to the hidden-Lyrics Artwork Focus state. A leftward right-edge swipe returns to Now Playing. |
| Lyrics | Right-edge leftward swipe | Return to Artwork Focus with the lyric overlay visible. Vertical lyric scrolling is **NOT VERIFIED** in the browser preview. |
| Library | Horizontal swipe across the list content, away from edge zones and the alphabet rail | Change Albums, Artists, or Tracks. The selected mode is written in the screen heading. |
| Library A–Z | Hold the alphabet rail for 450 ms, then slide along the rail; 10 px movement before activation cancels the hold | Preview the nearest populated bucket; release commits. The rail has its own gesture area. Browser scrub timing is **NOT VERIFIED**. |
| Queue | Vertical swipe within the list | Scroll Queue. A right-edge leftward return gesture starts outside the list interaction. |
| Collections | Tap Favorites, Playlists, or Album Artists; tap a collection row | Open the named category or collection. A right-edge leftward return gesture restores its parent. |

Return means a leftward swipe starting within the rightmost 24 px. A rightward swipe starting within the leftmost 24 px opens Global Menu. Home carousel and Library mode swipes start outside those bands; A–Z owns its own rail, so these routes do not share gesture origins. On Now Playing, optional artwork swipes start in the artwork, while track buttons and seek are below it; right-edge return remains reserved. This separates gesture origins, though the optional artwork track swipe still needs a convincing browser demonstration.

## Keyboard, focus, and touch

- With the screen preview focused, Left/Right changes Home and Library modes, maps to Previous/Next status previews on Now Playing, Enter opens the selected Home destination, Space toggles Play/Pause, Escape/Backspace returns, and M opens Global Menu. Previous/Next keyboard actions do not change the static track fixture and are **NOT VERIFIED** as playback behavior. These mappings do not add on-screen navigation buttons.
- Use a visible double focus ring on the remaining tappable controls and menu rows. Selected, pressed, and disabled states retain text/shape cues in addition to color.
- Previous/Next hit targets are 48×48 px; Play/Pause is 56×56 px. Their glyphs and focus outlines stay within the 156 px safe radius.
- A future device input review must map return/menu gestures and A–Z scrubbing to available hardware controls for users who cannot perform gestures. This package does not claim a device input adapter exists.

## Motion and reduced motion

- Preserve approved v1 timing: Home selection 220 ms, screen/Lyrics transition 180 ms, transport press 90 ms in and 140 ms return, seek settle 120 ms, and reduced-motion cue 90 ms.
- Use ease-out and short opacity or cardinal movement. Gesture recognition remains immediate; do not delay or animate text updates.
- Reduced motion removes spatial translation and uses a 90 ms opacity/state cue. No continuous record rotation, lyric drift, or decorative auto-advance is introduced.
- Artwork Focus and Lyrics stay visually distinct: dark Focus, warm light/dark lyric surfaces as specified in the approved tokens, active line emphasized after the route transition.

Browser verification for this repair confirms the four Now Playing mockups, 48/56/48 px overlay targets, Previous/Next button activation, and Play/Pause state switching. The browser drag helper delivered pointer-down but no pointer-up, so Home and Library swipes, left/right edge gestures, and Artwork Focus-to-Lyrics swipes are **NOT VERIFIED** in this run. Their intended zones and destinations are specified above. Previous/Next changing track content, optional artwork track swipes, Lyrics vertical scrolling, A–Z hold timing, seek-to-player integration, and hardware alternatives also remain **NOT VERIFIED**. All states and interactions are design previews, not LVGL acceptance.

## Approved flat-list rollout

All Library modes/details, Queue, Collections/details, and shared list-loading/no-match/error states use the approved [Flat List Row contract](kit/flat-list-contract.md). The list interior owns vertical scrolling. Library mode swipes start away from the two 24 px edge bands and the dedicated A–Z rail; the rail keeps its 450 ms hold, movement threshold, commit-on-release, and restore-on-cancel semantics. Nested detail return restores the originating mode/category and scroll index/offset. Scroll release uses a 120 ms ease-out settle; reduced motion removes spatial travel. Flat row hit targets and focus outlines fit the full r=156 safe radius. The browser gallery presents static scroll slices only: vertical scrolling, position persistence, gesture arbitration, focus transfer to hardware input, and LVGL behavior remain **NOT VERIFIED**.
