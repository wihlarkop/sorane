# Library Search proposal

The owner approved all three states on November 18, 2026, at reviewed HEAD `1c3a8ea08d2e47b582d5fea769240e98a8526f89`. The host preview implements the approved contract in [Draft PR #53](https://github.com/wihlarkop/sorane/pull/53).

Open the single 360×360 SVG at these views in a browser:

- [Library with the proposed Search entry](library-search.svg#entry)
- [Search results with duplicate track titles](library-search.svg)
- [Search with no matches](library-search.svg#empty)

## Keyboard and mouse contract

- Place one labeled Search action in the Library root header with a 64×48 px pointer target. Its magnifier occupies 20×20 px. Tab can focus it, with an amber outline and accessible name “Search Library.” Activate with Enter or a mouse click. Preserve the current Library category and list position. Opening Search focuses the query field. No new Home destination is proposed.
- Enter characters via host SDL text input. Process committed text, leaving pre-edit composition to the host IME where supported. Preserve valid UTF-8, reject a paste or insertion that would exceed 128 bytes and never split a multibyte character. Backspace removes a complete code point. Query updates keep focus in the field. At zero bytes, show the field placeholder “Title, artist or album” and the bounded first page of matches. A nonempty query with zero results shows “No matches.”
- Results use quiet metadata and a trailing duration column for tracks. Elide long labels before the duration column at a complete UTF-8 character boundary and preserve the full label for accessibility. Duplicate track titles remain separate rows with distinct artist and album metadata. Each row is 48 px high and can receive mouse or keyboard focus. Scroll results with the wheel or vertical drag. Tab moves into the results, Up and Down move between them, and Enter or a click activates the focused row using the original stable ID. Tracks open Now Playing using the Library playback path, albums and artists open their existing details. Returning from the destination restores the query, result focus and scroll position.
- Escape and the existing right-edge left swipe leave Search and restore the prior category and list position. An active IME composition gets the first Escape. The query field owns text selection within its bounds. Search results own vertical scroll with no A–Z hold or horizontal category switching. The Library outside Search keeps its existing gestures.
- All visible samples use original host demo metadata. Essential interactive rectangles are (218,86,64,48) for the Library launcher, (78,89,204,48) for the query field, and (74,150,212,48) plus two successive 48 px rows for the list. A 2 px focus stroke inset by 2 px stays inside those bounds. The footer is 12 px and all essential elements stay inside radius 156. Inherit the existing reduced-motion route transitions.

## Backend contract

Initialize the caller-owned demo projection once per catalog lifetime. It borrows immutable demo strings and allocates no heap memory. The current projection holds 26 items in a 64-item capacity, approximately 4 KiB on a 64-bit host. Keep the projection stationary until all result pointers are finished. Searches cover each item's title, artist and album fields, with ascending result order by kind (track, album, artist) and then original stable ID bytes. Missing display metadata remains empty. Up to 32 results are returned and the API reports whether the limit hid more. ASCII case is folded, while non-ASCII bytes match literally. Accent folding, Unicode normalization and transliteration are outside this contract.

The mockup illustrates five matches, with the first three visible. The preview uses the existing Montserrat and CJK font stack. Track duration sits beside the title to leave a full rail for artist and album metadata. Search uses committed SDL text with a 128-byte query cap. IME composition indicators and cancellation use SDL events, with candidate rendering left to the operating system.