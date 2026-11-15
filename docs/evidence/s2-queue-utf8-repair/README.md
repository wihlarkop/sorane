# S2 Queue and UTF-8 repair — native preview captures

These optimized PNGs are 360×360 frames captured from the native LVGL 9.2.2 + SDL2 software renderer on Windows using `SDL_RenderReadPixels`. They show the integrated Draft PR #12 source, not conceptual mockups. The capture harness and build output are local-only; no capture code or third-party asset was added to Sorane.

- `s2-now-playing-playing.png` — Now Playing while mock playback is running; pause icon shown.
- `s2-now-playing-paused.png` — paused playback; play icon shown.
- `s2-queue.png` — current track and top of the read-only up-next list.
- `s2-queue-scrolled.png` — lower Queue entries, including Japanese metadata.
- `s2-library-tracks.png` — Library Tracks category.
- `s2-alphabet-active.png` — active long-press overlay before release.

The frames are visual evidence for source review only. They do not represent owner Windows manual acceptance or device behavior.