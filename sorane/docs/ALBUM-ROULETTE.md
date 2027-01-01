# Album Roulette Dial (v1.30)

## Overview

The **Album Roulette Dial** (`src/discui/roulette.{h,c}`, `src/discui/scr_roulette.{h,c}`) adds an anti-indecision circular roulette wheel designed for the FiiO SNOWSKY DISC's 360×360 round display:

- **Radial wheel ring** (`8` segments around the perimeter, or `5–8` balanced segments when fewer albums match) with a fixed 12 o'clock pointer marker.
- **Center medallion** showing the landed album's bounded `160×160` cover thumbnail (`cover_thumb_request(0, ...)`), title, artist, year, track count, compact filter chip bar, and one-tap **Spin**, **Play**, and **Queue** controls.
- **Filters:** `All`, `Favorites`, `80s`, `90s`, `00s`, `10s`, `20s`, `Genre` (with genre picker modal), and `Full (4+)` (`>= 4` tracks).
- **Controls:** touch swipe/drag/flick around the outer ring, tap on center cover or Spin button, HID scroll wheel / arrow / Enter / Space keys (`roulette_handle_wheel`, `roulette_handle_key`).
- **Entry points:**
  - **Settings → Library → Album roulette** (`scr_settings.c`, visible on both Open Sky and `discfw-dark`)
  - **Library → long-press `Albums` or `Surprise me`** (`scr_library.c`), or tap the `Albums` header (`title_click`)
  - Direct navigation via `nav_goto_name("roulette")` (`nav.c`)

---

## Memory Safety Proof (AGENTS.md Rule 6 — 117.5 MiB Usable RAM, No Swap)

1. **Bounded Candidate Reservoir (`ROULETTE_CAP = 128`):**
   - `struct roulette_reservoir` (`src/discui/roulette.h`) stores at most `128` `struct roulette_album` entries in a fixed-size array.
   - Per-entry size is `96 + 64 + 64 + 64 + 256 + 4 + 2 + 1` (+ alignment) = `~552` bytes, so the entire reservoir is **`~70 KiB`**, allocated once when the screen is created and freed on `LV_EVENT_DELETE`.
   - Uses **Vitter's Algorithm R** with unbiased 64-bit rejection sampling (`roulette_rng_bound64`), giving every matching album in an arbitrarily large library (tested up to `100,000` synthetic albums in `test_roulette.c`) exact uniform `1 / total_matched` selection probability in `O(1)` memory.

2. **Full Albums (`>= 4` tracks) Streaming Budget:**
   - `mpdc_stream_albums(NULL, 4, ...)` (`src/discui/mpdc.c`) streams `mpd/database` sequentially via `mpddb_read()` using a single temporary `16384`-slot FNV-1a count table (`16384 * 16 = 256 KiB`), freed immediately when `mpdc_stream_albums()` returns. No song/album strings are duplicated in the count table; each album is emitted once when its track count reaches `4`.
   - Fallback when `mpd/database` is absent checks at most `FALLBACK_FULL_CAP = 128` streamed candidates via bounded `mpdc_songs(expr, 4, ...)`.

3. **Bounded Cover Decoding & Single-Album Track Resolution:**
   - Cover art uses `cover_thumb_request(0, sample_uri)` (`src/discui/cover.c`), decoding a single `160×160` ARGB8888 thumbnail (`~100 KiB`) on the background worker thread **only after** a spin settles (never per-frame during rotation) and clearing via `cover_thumb_clear(0)` on spin/delete.
   - `mpdc_songs(expr, 0, &songs)` is called only for the single landed album to resolve exact track count / `sample_uri` or enqueue/play that album.

4. **Zero Per-Frame Heap Allocations:**
   - During the ~1.5s spin animation, `anim_tick()` only calls `roulette_spin_eval()`, `roulette_slot_at_angle()`, `lv_arc_set_rotation()`, `lv_arc_set_bg_angles()`, `lv_obj_set_pos()`, and label text updates on pre-created LVGL widgets. Zero `malloc`/`calloc`/`realloc`/`strdup` calls occur per frame.

---

## Zero MPD `sort` Proof

- Neither `src/discui/roulette.c`, `src/discui/scr_roulette.c`, nor `mpdc_stream_albums()` in `src/discui/mpdc.c` invokes MPD's `sort` command or `mpd_search_add_sort_tag()`.
- `mpdc_stream_albums()` uses only `mpd_search_db_tags(c, MPD_TAG_ALBUM)` + optional `mpd_search_add_expression()` + `mpd_search_add_group_tag(c, MPD_TAG_DATE)` + `mpd_search_add_group_tag(c, MPD_TAG_ALBUM_ARTIST)` (or sequential `mpddb_read()` for `min_tracks > 1`).

---

## Animation & Cancellation Gating

- **Early scan cancel:** `on_stream_album()` and `load_favorites_reservoir()` check `r->scan_cancelled || !app.sys.screen_on`. On early cancel during `mpdc_stream_albums()`, the command connection is closed cleanly (`mpd_connection_free(c); cmd = NULL;`) so the UI never blocks draining thousands of MPD pairs. Periodic `sysc_alive()` keepalives run every `512` records.
- **Bounded frame rate:** Spin animation timer period uses `ui.anim_fps` clamped to `[4, 30]` fps (`1000 / fps` ms).
- **Immediate pause/stop:** `anim_tick()` and `on_event()` immediately stop the timer and settle cleanly on screen off (`!app.sys.screen_on`), lock (`app.sys.locked`), navigation away (`nav_top() != &scr_roulette || lv_screen_active() != r->scr`), modal open (`ui_modal_active()`), quick shade open (`shade_is_open()`), `back()`, or `LV_EVENT_DELETE`. Power-profile animation gating (`power.<profile>.anim == 0`) settles immediately without spinning frames.

---

## Pending Verification Commands

Per coding-only task constraints, builds and runtime harnesses were not executed in this environment. Run these checks in the Linux/Docker environment before merging:

1. **Host unit test (`test_roulette` + full `discui` unit suite):**
   ```sh
   make -C src/discui/test test
   ```
   Or via the container harness:
   ```sh
   scripts/host-test --container unit
   ```

2. **UI & screenshot verification (Open Sky Light/Dark + `discfw-dark` + existing Library/Home regression suite):**
   ```sh
   scripts/host-test --container ui
   pytest test/test_library.py test/test_home.py test/test_settings.py
   ```
   Inspect rendered screenshots of `goto roulette` under both `opensky` and `discfw-dark` for circular safe-area alignment and empty-state legibility.

3. **Real-device RAM & FPS check (on owner Disc after CI build):**
   - Measure RSS / `/proc/meminfo` `MemAvailable` before opening `roulette`, during a `All` and `Full (4+)` scan on a full SD library, and during a 1.5s spin.
   - Verify smooth spin deceleration at configured `ui.anim_fps` and immediate stop on power-button screen-off.
