# Library mockups

Editable 360×360 SVGs using the frozen DE Hybrid v1 tokens, the approved Flat List Row contract in `docs/design/kit/flat-list-contract.md`, and the `docs/design/content-fixture.md` dataset. Rows are continuous rather than individually carded. Card-style predecessors are archived in `docs/design/archive/flat-list-before/mockups/library/`.

| Asset | Route/state |
| --- | --- |
| `library--albums.svg` | Library root, Albums selected; shared flat album rows |
| `library--artists.svg` | Library root, Artists selected; shared artist rows |
| `library--tracks.svg` | Library root, Tracks selected; flat track rows and six-track count |
| `library--scrub-active.svg` | A–Z long-press has armed; horizontal slide currently at P |
| `library--scrub-cancelled.svg` | Press cancelled before commit; existing Library selection retained |
| `library--scrub-released.svg` | Scrub released at P; Paper Satellites remains selected in the list |
| `album-detail--selected.svg` | Soft Tides album detail; Still Between is the current/selected track |
| `artist-detail--default.svg` | Keo Tan artist detail; Windowlight and its tracks |

Albums, Artists and Tracks are Library modes reached with horizontal swipes across list content, outside the A–Z rail. Detail views are nested Library states. A–Z scrubbing is a hold-and-slide interaction; cancel restores the prior mode, and release commits the resolved bucket. A right-edge leftward swipe returns from detail without a visible Back button.
