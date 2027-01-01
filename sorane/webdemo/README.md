# Sorane Web Demo

Browser demo of the real `src/discui` firmware UI and LVGL 9.6 compiled to single-threaded WebAssembly with Emscripten. Intended for static hosting (such as GitHub Pages) with zero tracking and zero external requests.

## Building

Requires Docker or Podman. The build script uses the pinned `emscripten/emsdk:3.1.74` image:

```sh
sh sorane/webdemo/build.sh
```

Output is written to `output/webdemo/` (`index.html`, `style.css`, `app.js`, `discui.js`, `discui.wasm`, `discui.data`, `assets/IBMPlexSans-Regular.ttf`). With `--out sorane/site/public/demo` the page is named `player.html`, because the website builds its own `/demo/` page as `demo/index.html`.

### Selecting a theme (Open Sky / Vinyl Deck)

Pass `--theme <id>` or set `WEBDEMO_THEME` to rebuild with a different default theme once it exists in `src/discui`:

```sh
sh sorane/webdemo/build.sh --theme opensky-dark
# Future Vinyl Deck theme:
sh sorane/webdemo/build.sh --theme vinyl-deck
```

The LVGL static library is cached under `output/webdemo-cache/lvgl`, so theme rebuilds only recompile `discui` and re-link the WebAssembly bundle.

## Running locally

Serve `output/webdemo/` over HTTP (browsers disallow `fetch()` of `.wasm`/`.data` from `file://`):

```sh
python3 -m http.server 8080 --directory output/webdemo
```

Then open `http://localhost:8080` in a desktop or mobile browser.

## Architecture

- `platform.c` — Emscripten framebuffer flush (`360x360` XRGB8888), rotation/power callbacks, single-threaded `emscripten_set_main_loop` adapter, pointer/key/scroll entry points, and `localStorage` persistence for `/demo/`.
- `discsys.c` — In-memory `discsys` / `discd` fake (volume, screen lock, sleep timer, battery state, EQ preset CRUD, library scan trigger).
- `mpd.c` & `include/mpd/client.h` — In-memory MPD fake with a 6-track invented library (`Aster of Tin`, `Rivulet Atlas`, `The Silt Cartographers`), playlists, queue, search, and tag browsing.
- `media.c` — Code-generated album cover art, vinyl disc texture, synced LRC lyrics, and simulated weather state.
- `index.html`, `style.css`, `app.js` — Device chassis, clickable hardware buttons, keyboard bindings, Daylight/Night and simulated weather shortcuts, and license notices.

## Licensing

- Sorane / discfw UI & demo code: **GPL-3.0-or-later** (`LICENSE`)
- LVGL 9.6.0: **MIT**
- IBM Plex Sans (`IBMPlexSans-Regular.ttf`): **SIL Open Font License 1.1**
- jsmn (`src/discui/jsmn.h`): **MIT**
- Emscripten / musl libc / dlmalloc: **MIT / NCSA**
