# Gesture-first interaction and motion

This screen-set follow-up keeps the approved v1 tokens and replaces visible Back, carousel-arrow, Library-tab, Lyrics-action, and previous/next transport controls with direct gestures. The frozen v1 files remain unchanged. The current gallery uses separate gesture-first component and icon sheets; it does not present the older Back/Menu/skip glyph atlas as current navigation. The center Play/Pause action, seek control, content rows, and Global Menu destination rows remain tap targets because they perform distinct actions.

## Navigation gestures

| Surface | Gesture | Result |
| --- | --- | --- |
| Home | Horizontal swipe left/right across the circular page | Move the selected destination through Now Playing, Library, Queue, and Collections; tap the selected card or press Enter to open it. |
| Any non-Home page or nested view | Swipe left starting within 24 px of the right edge, at least 48 px and horizontally dominant | Return to the previous route. Album/artist detail restores its Library tab and position; collection detail restores its category; Queue returns to Now Playing; Artwork Focus returns to Now Playing; Lyrics returns to Artwork Focus. |
| Any page | Swipe right starting within 24 px of the left edge, at least 48 px and horizontally dominant | Open Global Menu. Its route rows remain named tap targets. |
| Global Menu | Swipe left starting within 24 px of the right edge | Dismiss the overlay and restore the exact origin. There is no visible Close or Back button in this gesture-first variant. |
| Now Playing | Horizontal swipe across artwork, away from the edge zones | Previous/next track. Tap artwork to open Artwork Focus. The center Play/Pause and seek remain direct controls. |
| Artwork Focus | Upward swipe on the artwork | Reveal the synchronized Lyrics state. A downward swipe hides the lyric overlay; a right-edge leftward return gesture exits to Now Playing. |
| Lyrics | Vertical movement in the lyric region | Scroll timestamped lines. A right-edge leftward return gesture returns to Artwork Focus. |
| Library | Horizontal swipe across the list content, outside the alphabet rail | Change Albums, Artists, or Tracks. The selected mode is written in the screen heading. |
| Library A–Z | Hold the alphabet rail for 450 ms, then slide along the rail; 10 px movement before activation cancels the hold | Preview the nearest populated bucket; release commits. This rail owns its own horizontal gesture area. |
| Queue | Vertical swipe within the list | Scroll Queue. A right-edge leftward return gesture starts outside the list interaction. |
| Collections | Tap Favorites, Playlists, or Album Artists; tap a collection row | Open the named category or collection. A right-edge leftward return gesture restores its parent. |

Return means a leftward swipe starting at the display’s right edge. A rightward swipe starting at the display’s left edge opens the menu. These start zones keep the directions distinct. Home owns horizontal carousel movement; Library’s A–Z rail owns its hold-and-slide region; list rows own taps; Queue owns vertical scrolling.

## Keyboard, focus, and touch

- The browser gallery maps Left/Right to Home or Library mode changes, Enter to the selected Home destination, and Escape to the same return/menu-dismiss transition. These are preview input mappings and do not add on-screen buttons.
- Use a visible double focus ring on the remaining tappable controls and menu rows. Selected, pressed, and disabled states retain text/shape cues in addition to color.
- Minimum tap target remains 48×48 px, with 56×56 px for the primary Play/Pause action. Gesture start regions use 24 px edge bands and do not require a tiny icon target.
- A future device input review must map the return/menu gestures to available hardware controls for users who cannot perform edge swipes. This design package does not claim a device input adapter exists.

## Motion and reduced motion

- Preserve approved v1 timing: Home selection 220 ms, screen/Lyrics transition 180 ms, transport press 90 ms in and 140 ms return, seek settle 120 ms, and reduced-motion cue 90 ms.
- Use ease-out and short opacity or cardinal movement. Gesture recognition remains immediate; do not delay or animate text updates.
- Reduced motion removes spatial translation and uses a 90 ms opacity/state cue. No continuous record rotation, lyric drift, or decorative auto-advance is introduced.
- Artwork Focus and Lyrics stay visually distinct: dark Focus, warm light/dark lyric surfaces as specified in the approved tokens, active line emphasized after the route transition.

The gallery has working pointer gestures for Home, Library mode, the menu edge zones, Artwork Focus/Lyrics, and return behavior. Track-change, seek, keyboard, and reduced-motion examples are clearly illustrative browser previews, not LVGL acceptance.
