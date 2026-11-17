# Library mockups

Editable 360×360 SVG studies using the frozen DE Hybrid v1 tokens and `docs/design/content-fixture.md` dataset.

| Asset | Route/state |
| --- | --- |
| `library--albums.svg` | Library root, Albums selected; three album folios |
| `library--artists.svg` | Library root, Artists selected; artist index |
| `library--tracks.svg` | Library root, Tracks selected; visible track rows and six-track count |
| `library--scrub-active.svg` | A–Z long-press has armed; horizontal slide currently at P |
| `library--scrub-cancelled.svg` | Press cancelled before commit; existing Library selection retained |
| `library--scrub-released.svg` | Scrub released at P; Paper Satellites remains selected in the list |
| `album-detail--selected.svg` | Soft Tides album detail; Still Between is the current/selected track |
| `artist-detail--default.svg` | Keo Tan artist detail; Windowlight and its tracks |

Tabs and detail views are Library states, not independent root routes. A–Z scrubbing is an overlay interaction; the cancelled state does not alter selection, and release commits the resolved bucket.
