# libsorane Step 1–2 Extraction Plan (`src/discui/` → `libsorane`)

Verified directly against `discfw` commit `ce6f658` and background audit `C-core-performance.md` (§1, §3, §4, §5, §6).
This is a reviewable plan only; **`src/discui/` and `src/common/` have not been modified yet** until `discui` can be compile-tested with LVGL headers in Linux/WSL2.

---

## 0. Watchdog & Memory Hazards (Front and Center)

Before moving any code off the UI thread, keep these three verified device constraints visible in every Step 1–4 review:

1. **discsys watchdog SIGKILL hazard (`~20 s` vs `30 s` playlist load):**
   - `src/discsys/main.c:11` defines `PING_S 5`, firing `server_ping_ui()` every 5 s (`main.c:37-40, 71`).
   - `src/discsys/server.c:19` defines `UI_MISSES 3`; `server_ping_ui()` (`server.c:435-453`) sends `SIGKILL` (`kill(cl->pid, SIGKILL)` at `server.c:447`) when `++cl->missed > UI_MISSES` (≈ 20 s without `pong`).
   - Meanwhile `src/discui/mpdc.c:18` sets `LOAD_TIMEOUT_MS 30000`, and `mpdc_playlist_play()` (`mpdc.c:1067-1068`) calls `mpd_run_load(c, name)` **synchronously on the UI thread**.
   - **Rule:** Any `soranectl` CLI must send plain `hello`, **never** `hello ui` (`ui_role = false`), so it never takes over the UI role or subscribes to the watchdog. Step 4 moves all MPD I/O and playlist loads to the core/worker thread, eliminating the hang.

2. **`HighAtomic` kernel reservation:**
   - Linux has 117.5 MiB usable of 128 MiB with no swap/zram (`C-core-performance.md` §5.1).
   - Upstream Disco measured the kernel holding back up to **16 MB in `HighAtomic`** (from `/proc/pagetypeinfo`) while still counting it inside `MemAvailable`.
   - **Budget metric:** usable memory = `MemAvailable - HighAtomic`. Keep `>= 25 MB` idle and `>= 12 MB` worst-case; cap cover decode peak at `<= 16 MB` and skip decode if usable memory after decode would fall below `12 MB` (`struct sor_config` defaults: `cover_mem_reserve_bytes = 12 MiB`, `cover_mem_budget_bytes = 16 MiB`).

3. **`smaps` private dirty pages + major page faults:**
   - The stock kernel is 4.4, which lacks `smaps_rollup`; measure per-process `VmRSS`, `VmHWM`, and private dirty pages from `/proc/<pid>/smaps`, alongside major page faults (`majflt`).
   - Major page faults rising above `~0 / min` in steady playback are the early warning for flash thrashing / OOM killer pressure.

---

## 1. Verified Coupling Inventory (`ce6f658`)

Counts below were measured directly from `src/discui/` in commit `ce6f658`:
- **`lv_` lines:** case-sensitive lines matching `\blv_\w+` (matches Report C).
- **`LV_/hdr` lines:** lines matching `\blv_\w+`, `\bLV_\w+`, or `#include <lvgl/lvgl.h>`.
- **`app.` lines:** lines referencing the global `struct app app`.
- **`mpd` refs:** total count of `mpdc_*` / `mpd_*` tokens.

| File | LOC | `lv_` lines | Extra `LV_` / header lines | `app.` lines | `mpd` refs | Direct UI / sideways calls | Step 1–2 Bucket |
|---|---:|---:|---|---:|---:|---|---|
| `app.h` | 154 | `101, 111, 117, 128, 153, 154` (6) | `2` (`#include <lvgl/lvgl.h>`) | 0 | 1 | Declares both core state and LVGL/UI prototypes | **Step 1 split** |
| `mpdc.h` | 111 | none (0) | none (0) | 1 | 59 | `L2`: `#include "app.h"` (pulls in `lvgl.h`) | **Step 1 retarget include** |
| `mpdc.c` | 1591 | `25, 313, 316, 329, 344` (5) | none (0) | 57 | 355 | `cover_request` (`248`), `lyrics_request` (`249`), `state_set` (`258, 706, 838, 1005`), `state_get` (`338, 981, 1075`), `app_notify` (`267, 293, 312, 332, 756`), `loop_watch`/`loop_unwatch` (`303, 328`) | **Step 2 timer + notify shim** |
| `sysc.c` | 356 | `17, 80, 321, 332, 347, 354` (6) | none (0) | 91 | 0 | `ui_toast` (`43, 54, 272, 301`), `disp_set_active` (`76, 345`), `lock_update` (`77`), `state_save` (`85, 293`), `ota_overlay_update` (`174`), `lowbat_update` (`188`), `ui_volume_overlay` (`236, 298`), `ui_restart` (`279`), `disp_set_rotation` (`281`), `lyrics_invalidate` (`283, 289`), `fsdir_invalidate` (`288`), `ui_shutdown_overlay` (`294`), `app_notify` (`79, 100, 189, 228, 233, 242, 245, 248, 251, 254, 257, 261, 264, 269, 284, 286, 290`), `loop_events`/`loop_watch`/`loop_unwatch` (`22, 330, 338`) | **Step 2 timer + UI callback split** |
| `fsdir.c` | 574 | none (0) | none (0) | 0 | 8 | `L2`: `#include "mpdc.h"`; `set_get_bool` (`35`), `disc_music_root` (`216, 527`) | **Already LVGL-free** |
| `sort.c` | 183 | none (0) | none (0) | 0 | 0 | `L1`: `#include "mpdc.h"`; `set_get` (`137`) | **Already LVGL-free** |
| `groups.c` | 111 | none (0) | none (0) | 0 | 0 | `set_get_enum` (`64`); pulls `mpdc.h` via `groups.h` → `pager.h` | **Already LVGL-free** |
| `pager.c` | 45 | none (0) | none (0) | 0 | 2 | Pulls `mpdc.h` via `pager.h` | **Already LVGL-free** |
| `scan.c` | 129 | none (0) | none (0) | 3 | 0 | `L1`: `#include "mpdc.h"`; `disc_music_root` (`32, 51`), `disc_run_path` (`55`), `mono_ms` (`91`) | **Already LVGL-free** (needs `mono_ms` + state snapshot) |
| `through.c` | 99 | `98` (`lv_layer_top()`) (1) | none (0) | 5 | 10 | `L98`: `app_listen(lv_layer_top(), ...)`; `set_get_bool` (`20, 44`) | **Step 2 tiny listener shim** |
| `state.c` | 155 | `18, 65, 93, 94, 95, 112, 144` (7) | none (0) | 1 | 0 | `disc_data_path` (`108, 129`); includes `ui.h` (`2`) | **Step 2 timer shim** (+ later split playback vs nav keys) |
| `lyrics.c` | 345 | none (0) | none (0) | 2 | 28 | `loop_wake` (`213`), `app_notify` (`230, 310, 322`); includes `ui.h` (`2`) | **Step 2 notify shim** |
| `plimport.c` | 469 | `44, 285, 286, 329, 339, 383, 384, 464, 465, 466` (10) | none (0) | 1 | 4 | `loop_wake` (`116`), `ui_toast` (`189, 280, 404, 408`), `app_notify` (`244`), `nav_push` (`246`), `ui_confirm_more` (`420, 448`), `app_listen` (`466`) | **Step 2 timer + UI prompt split** |
| `cover.c` | 543 | `29, 35, 47, 352, 431, 451, 453, 465, 467, 510, 512` (11) | `50` (`LV_IMAGE_HEADER_MAGIC`), `51` (`LV_COLOR_FORMAT_ARGB8888`) | 1 | 14 | `loop_wake` (`337`), `app_notify` (`357`); includes `ui.h` (`2`) | **Step 2 buffer/UI split** (L1–434 core plain ARGB buffer; L436–537 vinyl/placeholder UI; L539–543 `cover_init`) |

**Note on `cover.c`:** Report C counted 11 lowercase `lv_` lines. On `ce6f658`, lines `50` and `51` also use uppercase `LV_IMAGE_HEADER_MAGIC` and `LV_COLOR_FORMAT_ARGB8888`, so **13 lines** reference LVGL symbols in total.

---

## 2. Classification Summary

### Already LVGL-free (zero shims once headers split in Step 1)
- `src/discui/fsdir.c` (574 LOC)
- `src/discui/sort.c` (183 LOC)
- `src/discui/groups.c` (111 LOC)
- `src/discui/pager.c` (45 LOC)
- `src/discui/scan.c` (129 LOC — needs `mono_ms()` declaration and player state fields without `app.h`)
- *(Also already LVGL-free UI helpers, staying in UI: `md.c` (85 LOC), `disctrack.c` (145 LOC).)*

### Tiny timer / listener / notify shims (Step 2)
- `mpdc.c`: 5 `lv_timer` lines (`25, 313, 316, 329, 344`) + sideways hooks (`cover_request`, `lyrics_request`, `state_set`/`state_get`, `app_notify`)
- `through.c`: 1 `app_listen(lv_layer_top(), ...)` line (`98`)
- `state.c`: 7 `lv_timer` lines (`18, 65, 93, 94, 95, 112, 144`)
- `lyrics.c`: 0 LVGL symbols; only `app_notify` (`230, 310, 322`) + `loop_wake` (`213`) + `#include "ui.h"` (`2`)
- `plimport.c`: 10 `lv_timer`/`app_listen` lines + `ui_toast` / `ui_confirm_more` / `nav_push` callbacks moved behind UI callback interface

### Larger UI-side decoupling (still Step 2)
- `sysc.c`: 6 LVGL lines (`17, 80, 321, 332, 347, 354`) plus direct UI calls (`ui_toast`, `ui_volume_overlay`, `ui_shutdown_overlay`, `ui_restart`, `lock_update`, `ota_overlay_update`, `lowbat_update`, `disp_set_active`, `disp_set_rotation`, `lv_refr_now`). Emit typed events/callbacks instead so the UI decides presentation.
- `cover.c`: Split lines `1–434` (folder/embedded art lookup, JPEG/PNG decode, 4-entry RAM cache returning plain `uint8_t *` ARGB8888 + dimensions) from lines `436–537` (`cover_placeholder`, `vinyl_disc`, `vinyl_label`, and `lv_image_dsc_t` wrapping).

---

## 3. Minimal Step 1 Diff Plan (Mechanical, Reviewable vs Upstream)

Goal: compile the zero-LVGL files (`fsdir.c`, `sort.c`, `groups.c`, `pager.c`, `scan.c`) without `-I$(HOST_LVGL)/include` and without changing any runtime behavior.

1. **Extract LVGL-free types header** (`src/discui/core_types.h`, later replaced directly by `<sorane/types.h>` in Step 3):
   - Move from `src/discui/app.h`:
     - `enum ps` (`L10`)
     - `enum app_ev` (`L12-29`)
     - `struct song` (`L30-35`)
     - `struct mpdstate` (`L37-50`)
     - `enum out` (`L52`)
     - `struct sysstate` (`L54-92`)
     - `struct batstate` (`L94-98`)
     - `int64_t mono_ms(void);` (`L119`)
     - `typedef void (*fd_cb)(int fd, short revents, void *ctx);` and `loop_*` prototypes (`L122-126`)
   - Leave in `src/discui/app.h`:
     - `#include "core_types.h"`
     - `#include <lvgl/lvgl.h>` (`L2`)
     - `struct fonts` (`L100-102`)
     - `struct app` (`L104-112`) with the exact same fields and `extern struct app app;` (`L114`)
     - `app_listen` (`L117`), `disp_create` (`L128`), `theme_apply` (`L153`), `accent_color` (`L154`), and remaining UI prototypes.
2. **Retarget `src/discui/mpdc.h:2`:**
   - Replace `#include "app.h"` with `#include "core_types.h"`.
   - Zero changes to any struct layout or function signature in `mpdc.h` (`struct item`, `struct items`, `struct names`, `struct album`, `struct albums`, `mpdc_*`).
   - Add `#include "core_types.h"` (or keep `mpdc.h`) where `discui` files compile; `ui.h` continues to `#include "app.h"`.
3. **Remove unused `#include "ui.h"` where Step 2 prepares the boundary** (deferred from pure Step 1 for `mpdc.c`, `sysc.c`, `state.c`, `lyrics.c`, `plimport.c`, `cover.c`, `through.c` until callbacks replace `ui_*` / `app_listen`).
4. **Update `src/discui/test/Makefile`:**
   - Verify `test_sort`, `test_pager`, `test_groups`, `test_fsdir` build **without** `-I$(HOST_LVGL)/include` and without `-DLV_KCONFIG_IGNORE -DLV_CONF_INCLUDE_SIMPLE` (keeping those flags only for any test that explicitly includes `app.h` / `ui.h`).
5. **Confirm `src/sorane/include/sorane/types.h` and `core.h` match `core_types.h` field-for-field:**
   - Every buffer size in `struct sor_song`, `struct sor_player`, `struct sor_system`, and `struct sor_battery` matches `src/discui/app.h` byte-for-byte for lossless snapshot copying.

---

## 4. Minimal Step 2 Diff Plan (Timers, Notify, Sideways Hooks)

Goal: zero `lv_*` / `LV_*` references in all 12 core-candidate `.c` files while keeping `discui` **single-threaded** with identical runtime behavior.

1. **Introduce minimal loop timer interface** (in `core_types.h` / `main.c` using `timerfd` or `mono_ms()` deadline list inside the existing `poll()` loop):
   - Replace `lv_timer_t *retry` in:
     - `mpdc.c` (`25, 313, 316, 329, 344`)
     - `sysc.c` (`17, 321, 332, 347, 354`)
   - Replace `lv_timer_t *save_timer` in:
     - `state.c` (`18, 65, 93, 94, 95, 112, 144`)
   - Replace `lv_timer_t *timer` in:
     - `plimport.c` (`44, 285, 286, 329, 339, 383, 384, 464, 465`)
2. **Replace `app_listen(lv_layer_top(), ...)` with LVGL-free listener registration:**
   - `through.c:98`
   - `plimport.c:466`
3. **Break sideways calls in `mpdc.c`:**
   - Convert `cover_request(app.mpd.cur.uri)` (`248`) and `lyrics_request(&app.mpd.cur)` (`249`) into subscribers of `EV_SONG` / `SOR_EV_SONG`.
   - Keep `queue.origin`, `pl.order`, and `pl.mode.*` (`258, 338, 706, 838, 981, 1005, 1075`) accessed through a small state store interface so Step 3 splits playback keys into core while navigation keys stay in UI.
4. **Decouple `sysc.c` direct UI calls:**
   - Replace `ui_toast` (`43, 54, 272, 301`), `ui_volume_overlay` (`236, 298`), `ui_shutdown_overlay` (`294`), `ui_restart` (`279`), `lock_update` (`77`), `ota_overlay_update` (`174`), `lowbat_update` (`188`), `disp_set_active` (`76, 345`), `disp_set_rotation` (`281`), and `lv_refr_now(NULL)` (`80`) with a thin callback/event sink registered by `main.c`.
   - Replace `lyrics_invalidate()` (`283, 289`) and `fsdir_invalidate()` (`288`) with `EV_SETTINGS` / `EV_MOUNT` subscribers.
5. **Decouple `plimport.c` prompts and navigation:**
   - Replace `ui_toast` (`189, 280, 404, 408`), `ui_confirm_more` (`420, 448`), and `nav_push(&scr_playlist, j->name)` (`246`) with core callbacks so core performs import logic and UI owns dialogs and navigation.
6. **Decouple `cover.c` pixel buffer from `lv_image_dsc_t`:**
   - Core returns `{ const uint8_t *argb8888; int w, h, stride; }`; UI wraps it in `lv_image_dsc_t` and keeps `cover_placeholder()`, `vinyl_disc()`, and `vinyl_label()` (`L436-537`) on the UI side.
7. **Stop on Step 2 boundary before Step 3:**
   - Run full verification checklist below and commit Step 1–2 as upstreamable PRs against `discfw` before introducing `sor_op` / worker threads in Steps 3–4.

---

## 5. Verification Checklist

### Automated checks (host Linux/WSL2)
- [ ] `make -C src/sorane check-no-lvgl test` — passes with `SORANE_CHECK_CFLAGS="-Wall -Wextra -Werror -std=c11"`, zero LVGL includes, `test_result` green with UBSan enabled.
- [ ] `make -C src/common test` — all **14 libdisc unit tests** pass (`test_text`, `test_kv`, `test_settings`, `test_eq`, `test_mpddb`, `test_charset`, `test_lrc`, `test_doc`, `test_tagread`, `test_lyrics`, `test_strpool`, `test_release`, `test_m3u`, `test_missing`).
- [ ] `make -C src/discui/test test` — all **6 discui helper tests** pass (`test_sort`, `test_pager`, `test_groups`, `test_fsdir`, `test_disctrack`, `test_md`), with `test_sort`, `test_pager`, `test_groups`, and `test_fsdir` compiled **without** `HOST_LVGL`.
- [ ] Host integration suite (`test/test_*.py`) — all **351 pytest functions across 20 files** pass with ASan + UBSan against real MPD 0.24.8 + `discsys --fake-hw` + headless `discui`:
  - `test_queue`, `test_playlists`, `test_eq`, `test_library`, `test_settings`, `test_sys`, `test_ota`, `test_bt`, and remaining test modules.
  - Zero sanitizer reports, zero unexpected exits, zero LVGL/GLib warnings.
- [ ] Confirm `Stack(discui=False)` remains usable for the future headless `soranectl --json` fixture.
- [ ] Check Step 2 `src/discui/` core files contain zero `lv_` / `LV_` symbols and zero `#include <lvgl/lvgl.h>`.

### Fault & memory checks (before declaring Step 4 complete)
- [ ] **Watchdog hazard test:** pause MPD with `SIGSTOP` for 25 s during playlist load / skip. UI must remain responsive to `!ping` and NOT be killed by `discsys` (`server.c:447`).
- [ ] **CLI role safety check:** verify `soranectl` sends `hello` (never `hello ui`) and never triggers `discsys` UI takeover or watchdog kill.
- [ ] **Memory telemetry (device, 1 s interval):** log `/proc/meminfo` (`MemAvailable`, `Cached`), `HighAtomic` from `/proc/pagetypeinfo`, and per-process `VmRSS`, `VmHWM`, private dirty pages from `/proc/<pid>/smaps`, `utime+stime`, and major page faults (`majflt`).
- [ ] **Provisional budgets at 30k songs** (Report C §6, to revise after first baseline):
  - UI + core RSS idle on Now Playing `<= 12 MB`; Songs open `<= 20 MB`.
  - Usable memory (`MemAvailable - HighAtomic`) `>= 25 MB` idle, `>= 12 MB` worst scenario.
  - Cover decode peak `<= 16 MB` (skipped if usable memory after decode would drop `< 12 MB`).
  - Command to confirmed result on idle MPD: p95 `<= 150 ms` (excluding sample-rate change).
  - Steady-playback major page faults: `~0 / min`.
