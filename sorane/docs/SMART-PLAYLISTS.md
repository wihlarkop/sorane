# Smart Playlists Engine (v1.22)

Status: **Implemented (coding complete; host/CI build & device verification pending)**.

## Overview

The Smart Playlists engine provides offline, rule-based auto-playlists inside `src/discui/` without SQLite/sticker databases and **without ever invoking MPD's `sort` command**.

### Files

| File | Responsibility |
|---|---|
| [`src/discui/smart_pl.h`](../../src/discui/smart_pl.h), [`src/discui/smart_pl.c`](../../src/discui/smart_pl.c) | Pure C rule evaluator, bounded min-heap, Algorithm R reservoir sampler, listening TSV streaming loader, and M3U save helper (**no `<lvgl.h>`**). |
| [`src/discui/scr_smart_pl.h`](../../src/discui/scr_smart_pl.h), [`src/discui/scr_smart_pl.c`](../../src/discui/scr_smart_pl.c) | LVGL 9.6 screen (`scr_smart_pl`): rule picker, cooperative windowed MPD streaming progress + cancel, result list with **Play all / Shuffle / Save as playlist…**. |
| [`src/discui/scr_playlists.c`](../../src/discui/scr_playlists.c) | Adds a bottom **"Smart Playlists"** pill button on the Playlists screen without altering existing playlist rows or title menu behavior. |
| [`src/discui/nav.c`](../../src/discui/nav.c), [`src/discui/ui.h`](../../src/discui/ui.h) | Registers `scr_smart_pl` (`"smart_pl"`). |
| [`src/discui/lang/id.tsv`](../../src/discui/lang/id.tsv) | Indonesian translations mirroring all new English UI strings. |
| [`src/discui/test/test_smart_pl.c`](../../src/discui/test/test_smart_pl.c), [`src/discui/test/Makefile`](../../src/discui/test/Makefile) | Host unit tests covering all 6 rules, a synthetic 60,000-track mock stream, 7d/30d listening TSV filtering, cancellation, graceful degradation, and M3U export. |

---

## Built-in Rules

| # | ID | Name | Predicate | Selection & Ordering |
|---|---|---|---|---|
| 1 | `recently_added` | **Recently Added** | `last_modified > 0` (fallback `added > 0`) | Bounded top-`N` min-heap (`N <= 200`); `qsort` descending over `<= 200` items at finish. |
| 2 | `favs_unplayed` | **Favorites Unplayed** | Favorites list (`favs_uris`) minus URIs with `counted == 1` in recent 7-day listening TSV | Preserves favorites order, capped at `<= 200` URIs; resolves metadata for `<= 200` URIs via `mpdc_songs_by_uri()`. |
| 3 | `hires` | **Hi-Res Lossless** | `.flac`, `.wav`, `.wv`, `.aiff` (case-insensitive) OR audio format `bits >= 24` or `sample_rate > 48000` | Bounded Algorithm R reservoir sample (`<= 200`) + Fisher-Yates shuffle. |
| 4 | `quick_tracks` | **Quick Tracks** | `duration_ms > 0 && duration_ms <= 180000` (<= 3 min) | Bounded Algorithm R reservoir sample (`<= 200`) + Fisher-Yates shuffle. |
| 5 | `90s_throwback` | **90s Throwback** | Parsed `year_of(date)` in `1990..1999` | Bounded Algorithm R reservoir sample (`<= 200`) + Fisher-Yates shuffle. |
| 6 | `forgotten_gems` | **Forgotten Gems** | Library tracks not seen in recent 30-day listening TSV (`counted` 0 or 1) | Bounded Algorithm R reservoir sample (`<= 200`) + Fisher-Yates shuffle. |

### Graceful Degradation

- **Missing SD card / empty `.discfw/listening` / unset RTC (`year < 2024`):** `smart_pl_load_recent_history()` treats the recent listening set as empty (`0` exclusions) rather than failing, so **Favorites Unplayed** returns favorites and **Forgotten Gems** returns a bounded sample of library tracks.
- **Disconnected MPD:** Returns explicit `SMART_PL_UNAVAILABLE` and shows `"Music service not running"`.
- **No matches:** Returns explicit `SMART_PL_EMPTY` and shows `"No matching songs"`.

---

## Memory Safety & OOM-Free Bounds (117.5 MiB RAM Budget)

1. **Zero full-library allocations:** Tracks are streamed through `smart_pl_feed()` one borrowed `struct smart_pl_song` at a time on the stack. In `scr_smart_pl.c`, MPD is queried in cooperative 250-song windows (`mpd_search_db_songs` + `(base "")` + `mpd_search_add_window(c, cursor, cursor + 250)`) via a 10 ms `lv_timer_t` so each `mpd_song` is freed immediately after feeding and the UI stays responsive for cancellation and `sysc_alive()`.
2. **Hard entry cap (`SMART_PL_MAX_TRACKS = 200`):** Both the min-heap and Algorithm R reservoir allocate at most `200 * sizeof(struct smart_pl_entry)` (~286 KiB total, with fixed `uri[1024]`, `title[128]`, `artist[128]`, `album[128]` UTF-8-safe bounded buffers). Overlong URIs (`>= 1024` bytes) are skipped rather than truncated.
3. **Bounded history hash set (`SMART_PL_HIST_MAX_SLOTS = 16384`):** Listening TSV URIs (`YYYY-MM.tsv`, streamed line-by-line with a fixed 4 KiB stack buffer) are stored as 64-bit FNV-1a/SplitMix64 hashes in an open-addressed table starting at 256 slots (2 KiB) and capped at 16,384 slots (**128 KiB hard ceiling**).
4. **Total worst-case RAM:** `< 420 KiB` even on 54,000–60,000+ track libraries.

---

## Zero MPD `sort` Proof

Neither `smart_pl.{h,c}` nor `scr_smart_pl.{h,c}` calls `mpd_search_add_sort_tag`, `mpd_send_command(..., "sort", ...)`, or any MPD `sort` syntax. All ordering is performed strictly in RAM on the already-bounded `<= 200` result array (`qsort` for `Recently Added`, Fisher-Yates shuffle for reservoir rules).

Verify statically with:

```sh
rg -n "mpd_search_add_sort|\"sort\"" src/discui/smart_pl.c src/discui/scr_smart_pl.c
```

---

## Explicit Outcomes

`enum smart_pl_status` reports every terminal outcome explicitly:

- `SMART_PL_DONE`: Built `>= 1` tracks (or `.m3u` saved).
- `SMART_PL_EMPTY`: Scan succeeded with `0` matching tracks.
- `SMART_PL_CANCELLED`: Cancelled via `smart_pl_cancel()`, external `*cancel` flag, or Back/Cancel navigation mid-scan.
- `SMART_PL_FAILED`: Invalid argument, OOM, MPD protocol error, or playlist save failure (`EEXIST` / I/O).
- `SMART_PL_UNAVAILABLE`: MPD disconnected or database stream unavailable.

---

## Theme & Layout Notes

- **Open Sky (`opensky-light` / `opensky-dark`):** Bottom `"Smart Playlists"` pill uses `discui_opensky_style_dialog_btn(btn, false)`; building overlay uses `discui_opensky_style_glass_card(..., 18)`; `"Play all"` uses `vlist` `accent_tint = true`; playlist icons use `ui_color_icon_playlist()`.
- **`discfw-dark`:** Uses `ui_text_button`, `ui_color_or(...)`, `app.accent`, and standard `vlist` row styling without modifying `scr_library.c` or existing `scr_playlists.c` row/title-menu behavior.
- **Round screen (`360×360`, `r=180`):** Bottom entry pill (`160×34` at `LV_ALIGN_BOTTOM_MID, 0, -22`) and progress card (`260×210` centered) sit cleanly inside the circular bezel.

---

## Pending Verification Commands

Run the following in Linux/Docker CI or on-device (not executed during coding-only implementation):

```sh
# 1. Host unit tests (including 60k-track synthetic mock stream in test_smart_pl)
scripts/host-test --container unit

# 2. Full UI test suite & screenshot verification (Open Sky + discfw-dark)
scripts/host-test --container ui

# 3. Direct standalone run of Smart Playlists unit test with ASan/UBSan
make -C src/discui/test test_smart_pl
UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ./src/discui/test/test_smart_pl

# 4. Static check for zero MPD sort calls
rg -n "mpd_search_add_sort|\"sort\"" src/discui/smart_pl.c src/discui/scr_smart_pl.c
```

### Real-Device Checks (after CI build passes)

1. Open **Playlists -> Smart Playlists** under both **Open Sky** and **discFW Dark**; verify no clipping near the 360×360 bezel.
2. Build each of the 6 rules on a large (~54k-track) SD library while monitoring `VmRSS` / `/proc/meminfo` (`MemAvailable`) to confirm bounded `< 1 MiB` delta and responsive mid-scan **Cancel** / **Back**.
3. Verify **Play all**, **Shuffle**, and **Save as playlist…** (confirm new `.m3u` appears in **Playlists** and plays cleanly via `dtsguard`).
