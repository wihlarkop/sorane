---
title: Interactive Web Demo
description: How the browser WebAssembly demo works and how to build it into public/demo/.
---

The [Live Web Demo](/demo/) compiles the real `src/discui` firmware interface and LVGL 9.6 to **single-threaded WebAssembly** using Emscripten (`emscripten/emsdk:3.1.74`).

## Features of the browser demo

- Runs 100% locally in your browser with **zero tracking** and **zero external requests**.
- Uses an in-memory MPD & `discsys` simulation with an invented 6-track library, generated cover art, synced LRC lyrics, and simulated weather shortcuts (Clear / Rain / Snow).
- Persists demo settings, EQ presets, and favorites in browser `localStorage`.

## Controls

- **Mouse / Touch:** Click or drag on the `360x360` round screen; swipe right from the left edge for Back; swipe down from the top for Quick Shade; press and hold rows for context menu.
- **Keyboard:** `Space` (Play/Pause), `Up`/`Down` (Volume), `Left`/`Right` (Prev/Next), `Esc` (Back), `P` (Screen on/off), `L` (Lock screen), `S` (Screensaver), `1`/`2` (Daylight/Night).

## Licenses

| Component | License |
| --- | --- |
| Sorane / discfw UI | GPL-3.0-or-later |
| LVGL 9.6.0 | MIT |
| IBM Plex Sans | SIL Open Font License 1.1 |
| jsmn | MIT |
| Emscripten / musl / dlmalloc | MIT / NCSA |

## Building the WASM bundle into `public/demo/`

The compiled bundle is committed, so the website build does not need Emscripten. To rebuild `sorane/site/public/demo/` after changing the UI, use Docker or Podman:

```sh
sh sorane/webdemo/build.sh --out sorane/site/public/demo
```

Because `sorane/webdemo` uses single-threaded Emscripten (`emscripten_set_main_loop` without `SharedArrayBuffer`), it does **not** require `Cross-Origin-Opener-Policy` or `Cross-Origin-Embedder-Policy` headers—only the standard `application/wasm` MIME type and `'wasm-unsafe-eval'` in the `/demo/` Content-Security-Policy.
