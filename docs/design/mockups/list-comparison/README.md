# Flat list study

This five-screen comparison remains the historical approval record for DE Hybrid + Flat List. The owner has approved that direction for propagation to the relevant list-oriented surfaces. Active Library, Queue, Collections, detail, and shared list-state routes use flat-list SVGs; the former card-style source screens are preserved under [`../../archive/flat-list-before/mockups/`](../../archive/flat-list-before/mockups/). The approved DE Hybrid v1 foundation and unaffected playback/navigation screens remain unchanged. This is a design-only package and does not authorize production implementation.

## Research and provenance

The visual research source is [diskOS 1.2.2 tour](https://github.com/b0hemia/diskOS/blob/main/docs/TOUR.md), especially its Library, Songs, Artists, Album, Up Next, Favourites, and Playlists sections and the screenshots linked there (`docs/tour/library.png`, `all-songs.png`, `artists.png`, `album.png`, `up-next.png`, `favourites.png`, `playlists.png`). The source screenshots were inspected at their native 360×360 resolution on 2026-11-17. No diskOS code, image, screenshot, logo, color theme, wording, or branding is included in this package.

### Patterns observed directly in diskOS

- Library categories are presented as a simple vertical text list; Songs, Artists, Favourites, and Playlists use rows without an individual border around every item.
- Song rows place the title above artist metadata and align duration at the far edge. Artist rows prioritize the name; playlist rows align a count at the edge.
- Album detail gives the album artwork and identity a distinct header above its ordered tracks.
- The Up Next screenshot uses a highlighted current-song surface and dark rounded surfaces for following rows. This is specific to the source screen and is not adopted as a reusable row treatment.
- The source tour describes retained list position on return, scroll gestures, and an A–Z jump control.

### Sorane-specific adaptations

- Warm paper (`#F4EBDD`), raised paper (`#E9DDC8`), walnut ink (`#30241D`), dark secondary text (`#5A4636`), and amber signal (`#B56D2B`) remain the approved DE Hybrid tokens. Editorial serif titles and the existing sans-serif metadata voice remain unchanged.
- One unboxed row component replaces the individual folio/card outlines. Hairline dividers carry grouping; a small amber dot marks current playback; a quiet warm fill marks a selected row. These are Sorane proposals, not diskOS styles.
- Album thumbnails are limited to album lists and album detail context. Artist and track lists stay text-led. Track duration is aligned consistently at the right edge.
- All proposed content and metadata use Sorane's approved fictional fixture (`Still Between`, `Blue Hour`, `Glasshouse`, `Foam Lines`; Mira Sol, Keo Tan, Juniper Vale; `Soft Tides`, `Windowlight`, `Paper Satellites`).
- Every row has a 48 px full-width touch band. The layout is centered to the circular display; no rectangular list is clipped into a circle after layout.
- Existing Sorane gestures and A–Z behavior remain the navigation contract. This study does not import diskOS gesture direction, add a play-all action, or add a new playlist control.

## Row contract

The editable specimen is [`flat-list-row.svg`](flat-list-row.svg). A row is 48 px high, uses 12 px horizontal insets and at least 12 px metadata, and keeps the tap target as one full-width hit area. A thin `#C8B69D` divider is inset from the row edges. Selected rows use a `#E9DDC8` wash; a playing row adds a 4 px `#B56D2B` dot and a concise text status; disabled rows retain their height while lowering text contrast. Pressed uses a temporary `#E0D0B8` paper surface, returning to rest after release. The 32 px cover is optional and reserved for album identities. Text truncates at the available measure; it never pushes duration outside the safe circle.

## Interaction proposal and verification

Scrolling stays within the list interior so it does not take ownership of the existing 24 px edge gesture bands. A 120 ms ease-out settle is proposed after a scroll or A–Z jump, with no extra card entrance or decorative motion. Return from a nested detail retains the originating mode and scroll offset. The existing Sorane A–Z hold-and-slide treatment remains the intended jump mechanism; this study does not adopt diskOS's rim-drag gesture or category navigation. These behaviors are design recommendations, not runtime features. No browser interaction or LVGL behavior is claimed by these static frames.

## Geometry and limits

All five **after** SVGs are native 360×360 circles with a 156 px safe-area guide around (180,180). Proposed row bounds are calculated in screen coordinates and kept within that guide, including the full 48 px row rectangles. The mockups show a static content slice. Smooth scrolling, scroll-position restoration, actual A–Z gesture timing, and hardware input are interaction proposals, not demonstrated runtime behavior.

## Review

Open [`../../review/flat-list.html`](../../review/flat-list.html) for the native-size before/after comparison. Its before side now links to the archived card-style assets; the after side shows the approved flat-row comparison SVGs. Switch among Albums, Artists, Tracks, Queue, and Album Detail, then open any editable SVG from its source link. The complete state inventory in [`../../review/index.html`](../../review/index.html) points to the propagated active list designs.
