# Sorane Next Hardening Plan (`mpdc.c`, `pager.c`, `cover.c`, and Wave 4 Fault Matrix)

Grounded static audit of `discfw` commit `ce6f658` inside `C:\Users\Edo\Project\sorane\.worktrees\next`.
Background: Report C (`C-core-performance.md` §3.3, §5.2, §5.3, §5.5, §6).
**Scope note:** This document audits existing files and defines fixes and tests; `src/discui/*` and `src/sorane/*` have **not** been modified here.

---

## 1. Executive Summary of Verified Risks

| Component | Severity | Root Cause | Exact Location |
|---|---|---|---|
| `mpdc.c` | High | Unchecked `realloc`, `strdup`, `malloc`, `calloc`, and `strpool` returns across library/queue/playlist paths; error leak in `mpdc_playlists()` | `src/discui/mpdc.c:29-89, 467-469, 500-503, 540-557, 578-580, 642-646, 722, 745, 762, 952-957, 975-980, 999-1004, 1156-1157, 1207-1211, 1263-1265, 1405-1409, 1456` |
| `mpdc.c` + `discsys` | High | Synchronous `mpd_run_load()` (`LOAD_TIMEOUT_MS = 30000`) on UI thread vs `discsys` `SIGKILL` watchdog (~20 s) | `src/discui/mpdc.c:18, 1067-1068`, `src/discsys/main.c:11`, `src/discsys/server.c:19, 435-453` |
| `pager.c` | High | Zero page eviction until `pager_free()`; unchecked `strdup`/`calloc` (NULL `playlist` silently targets live queue); unpooled per-item strings | `src/discui/pager.c:22, 30-31, 40-42`, `src/discui/mpdc.c:880-887` |
| `cover.c` | High | `decode_png()` allocates up to **24 MiB RGBA** while holding up to **12 MiB file** (~**36.5 MiB** peak incl. `out`) with **no** `MemAvailable - HighAtomic` check | `src/discui/cover.c:20-21, 142-165, 184-190, 246-271` |
| `cover.c` | Medium | Unchecked `malloc`/`calloc` in placeholder/vinyl helpers; `read_file()` sets `*len = n` even when `malloc(n)` fails | `src/discui/cover.c:185-190, 458, 474, 520` |

---

## 2. `src/discui/mpdc.c` Allocation & OOM Audit

### 2.1 Core helpers & `items_add()` / `item_from_db()`

| Lines | Call | Issue / Consequence on OOM |
|---|---|---|
| `29-32` | `xstrdup()` → `strdup(s ? s : "")` | Returns `NULL` unchecked; callers treat result as non-NULL string. |
| `34-42` | `item_str()` / `item_shared()` → `strpool_add()` / `strpool_intern()` | Both return `NULL` when `mmap()` fails (`src/common/strpool.c:44-89`). No caller checks for `NULL`. |
| `58` | `items_pooled()` → `it->pool = strpool_new()` | Unchecked. If `strpool_new()` returns `NULL`, `item_str()`/`item_shared()` silently fall back to per-string `xstrdup()`, turning arena allocations into unpooled heap fragmentation without warning. |
| `70-76` | `items_grow()` → `it->v = realloc(it->v, it->cap * sizeof(*it->v))` | Unchecked; overwrites `it->v` with `NULL` (leaking prior buffer) and returns `&((struct item *)NULL)[it->n++]` (immediate segfault). Also grows `cap` before confirming `realloc` succeeded. |
| `84-89` | `items_add()` → `item_str()` / `item_shared()` | Unchecked. `x->uri == NULL` later crashes `strrchr`/`strcmp`/`nat_cmp` (e.g., `label_of()` `L102`, `uri_cmp()` `L1296`). |
| `1405-1409` | `item_from_db()` → `item_str()` / `item_shared()` | Same unchecked `NULL` strings from `strpool`. |
| `1456` | `scan_song()` → `item_from_db(it, items_grow(it), s)` | Passes `items_grow(it)` directly without `NULL` check. |

### 2.2 Directory, queue, playlist, tag, and album helpers

| Lines | Function | Calls | Issue / Consequence |
|---|---|---|---|
| `423, 440, 445` | `mpdc_uri_for_path`, `mpdc_path_for_uri` | `strdup()` | Unchecked (callers may receive `NULL` on OOM). |
| `467-469` | `db_songs_in()` | `realloc(v, ...)`, `strdup(...)` | Overwrites `v` on failure (leak + NULL deref); `strdup` unchecked. |
| `500-503` | `mpdc_listall()` | `realloc(*paths, ...)`, `realloc(*is_dir, ...)`, `strdup()` | Both `realloc`s overwrite pointers in place; partial failure leaves mismatched capacities/NULL deref. |
| `540, 549, 557` | `mpdc_resolve()` | `calloc(n + 1, ...)`, `strdup()` | `uris` unchecked; immediate `uris[i] = ...` segfault on OOM. |
| `578-580` | `recv_values()` | `realloc(v, ...)`, `strdup()` | Overwrites `v` in place; `strdup` unchecked. |
| `642-646` | `mpdc_dir_tracks()` | `realloc(*names, ...)`, `realloc(*labels, ...)`, `strdup()` ×2 | Overwrites pointers in place; unchecked `strdup`. |
| `722, 745` | `mpdc_play_uris()`, `mpdc_append_uris()` | `ok = calloc(n ? n : 1, sizeof(bool))` | Unchecked; `add_batch()` writes `ok[i + j] = true` (`L692`). |
| `762` | `playlist_rewrite()` | `malloc(...)` | Checked (`L765-766`) — **good pattern to replicate**. |
| `952-957` | `split_tabs()` | `dup = strdup(...)`, `realloc(v, ...)`, `strdup(tok)` | All unchecked; `strtok_r(NULL, ...)` / `v[n++]` crash on OOM. |
| `975-980` | `mpdc_playlists()` | `realloc(v, ...)`, `strdup(...)` | Unchecked allocations; **leak bug at `L979-980`**: if `!mpdc_check("listplaylists")`, returns `-1` without freeing `v[0..n-1]` or `v`. |
| `999-1004` | `mpdc_playlist_order_set()` | `s = calloc(1, len)` | Unchecked; `strcat(s, ...)` crashes immediately on OOM. |
| `1156-1157` | `names_order()` | `malloc` ×3 (`idx`, `v`, `key`) | All unchecked; `idx[i] = i` crashes immediately on OOM. |
| `1207-1211` | `mpdc_list_tag()` | `realloc(out->v, ...)`, `realloc(out->key, ...)`, `strdup()` ×2 | Overwrites pointers in place; unchecked `strdup`. |
| `1263-1265` | `list_albums()` | `realloc(out->v, ...)`, `strdup()` ×2 | Overwrites `out->v` in place; unchecked `strdup`. |

### 2.3 Hardening fix pattern for `mpdc.c`

1. Use temporary pointer for every `realloc`:
   ```c
   size_t ncap = it->cap ? it->cap * 2 : 64;
   struct item *nv = realloc(it->v, ncap * sizeof(*nv));
   if (!nv)
       return NULL;
   it->v = nv;
   it->cap = ncap;
   ```
2. Change `items_add()`, `item_from_db()`, `scan_song()`, and `items_grow()` to return `bool` / `NULL`-checked pointer and abort the current scan cleanly (calling `items_free(out)` and surfacing `SOR_FAILED` with `ENOMEM` / `SOR_ERR_OOM` in `libsorane`).
3. Fail closed in `items_pooled()` if `strpool_new()` returns `NULL` rather than silently switching to per-string `strdup()`.
4. Fix the `mpdc_playlists()` error leak at `L979-980`.
5. Keep `mpdc_db_songs()` / `mpdc_all_songs()` strictly scoped to the open screen (already done via `items_free()`), and never cache a full song list globally.
6. Ensure `mpddb` format guard (`src/common/mpddb.c:168-176, 216-227`) remains covered by host tests when pinning MPD versions.

---

## 3. `src/discui/pager.c` Eviction & Allocation Audit

`src/discui/pager.c` is 45 lines total, with `PAGE = 100` (`L6`):

| Line(s) | Code | Issue |
|---|---|---|
| `22` | `char *name = playlist ? strdup(playlist) : NULL;` | Unchecked `strdup`. If `playlist != NULL` and `strdup` fails, `p->playlist` becomes `NULL`, which `mpdc_list_len(NULL)` interprets as **the live playback queue** instead of the requested playlist. |
| `30-31` | `p->pages = calloc(...); p->state = calloc(...);` | Unchecked; `pager_at()` (`L40`) dereferences `p->state[k]` immediately. |
| `40-42` | `if (p->state[k] == P_EMPTY) { ... }` | **No eviction policy.** Once a page transitions from `P_EMPTY` to `P_LOADED` or `P_FAILED`, it stays in RAM until `pager_free()` (`L10-18`). Scrolling through a 16k queue loads all 160 pages permanently for the screen's lifetime. |
| `mpdc.c:880-887` | `mpdc_list_range()` | Zeroes `out` without calling `items_pooled(out)`, so every row in every loaded page allocates separate `malloc`/`strdup` strings (`uri`, `title`, `artist`, `album`, `albumartist`), multiplying allocator overhead and heap fragmentation. |

### Hardening fix design for `pager.c`

1. Return `bool` from `pager_open()` and fail cleanly on `strdup`/`calloc` failure (never substitute `NULL` for a playlist name!).
2. Add bounded LRU page cache (e.g., `MAX_RESIDENT_PAGES = 12`, covering 1,200 rows; ~200–300 KiB worst case instead of unbounded MB):
   - Track `uint64_t stamp` and `unsigned pin` per page (or `last_used` monotonic counter incremented on `pager_at()`).
   - Before loading page `k`, if `resident >= MAX_RESIDENT_PAGES`, evict the oldest unpinned `P_LOADED` page via `items_free(&p->pages[victim])` and reset `p->state[victim] = P_EMPTY`.
3. Pool strings per page (or share a small per-page `strpool`, wait — check `strpool.c:8` `CHUNK = 256 KiB`! A 256 KiB mmap chunk per 100-row page would *waste* RAM! Instead keep `malloc`/`strdup` with eviction, OR add a smaller chunk size parameter e.g. `8 KiB` for paged views).
4. Allow bounded retry for `P_FAILED` pages (e.g., cooldown timestamp rather than permanent failure for the lifetime of the screen).

---

## 4. `src/discui/cover.c` Memory Peak & PNG Decode Audit

### 4.1 Current constants & resident footprint (`ce6f658`)

- `SIZE = 360` (`L18`) → one decoded ARGB8888 cover = `360 * 360 * 4 = 518,400 B` (~0.49 MiB).
- `CACHE = 4` (`L19`) → 4 × 518,400 B = **2.07 MiB**.
- Worker `last_buf` (`L289, 318`) → **0.49 MiB**.
- `cover_placeholder()` (`L458`) → **0.49 MiB**.
- `vinyl_disc()` (`L23, 474`) → `180 * 180 * 4 = 129,600 B` (**0.12 MiB**).
- `vinyl_label()` (`L24, 520`) → `86 * 86 * 4 = 29,584 B` (**0.03 MiB**).
- **Total resident ARGB buffers:** ~**3.21 MiB** (before heap metadata).

### 4.2 Peak decode memory (worst case)

| Path | Exact Calculation | Peak RAM |
|---|---|---|
| `decode_png()` (`L142-165`) | `MAX_FILE` compressed buffer (`12 MiB`, `L20`) + `rgba = malloc(PNG_IMAGE_SIZE(img))` at `MAX_PIXELS = 6 Mi` (`6,291,456 × 4 = 24 MiB`, `L21, 154`) + `out` (`0.49 MiB`, `L160`) | **~36.5 MiB** (+ libpng inflate state) |
| `decode_jpeg()` (`L100-140`) | `MAX_FILE` (`12 MiB`) + `rgb` at `MAX_PIXELS` (`6,291,456 × 3 = 18 MiB`, `L128`) + `out` (`0.49 MiB`, `L134`) *(mitigated in practice by `scale_denom` up to 8× at `L121-122`)* | **~30.5 MiB** worst case |
| Memory check | None | No `/proc/meminfo` or `/proc/pagetypeinfo` (`HighAtomic`) check anywhere in `cover.c` |

On a 117.5 MiB device with **no swap**, **33–35 MiB MPD RSS** (54.5k library), and up to **16 MiB kernel `HighAtomic` reservation**, a single **36.5 MiB** PNG decode can trigger the Linux OOM killer.

### 4.3 Minor bugs noticed in `cover.c`

- `L185-190` (`read_file()`): sets `*len = n;` even when `buf == NULL` (returns `NULL` with stale `*len`). Also `ftell(f)` returning `>= MAX_FILE` drops silently.
- `L458, 474, 520` (`cover_placeholder()`, `vinyl_disc()`, `vinyl_label()`): unchecked `malloc`/`calloc` before pixel loops.
- `L372, 424, 426, 541`: unchecked `strdup()` in `insert()`, `cover_request()`, `cover_init()`.
- `L262`: `embedded()` checks `realloc` properly — **good pattern to keep**, though note `n` can grow up to `MAX_FILE` (`12 MiB`) in `1 MiB` steps.

### 4.4 Hardening fix design for `cover.c`

1. **Usable-memory gate before decode** (matching Report C §6):
   - Compute `usable = MemAvailable - HighAtomic` (reading `/proc/meminfo` + `/proc/pagetypeinfo`, reusing the same helper as `soranectl` / `tools/sorane-bench.py`).
   - Hard cap decode peak at **`<= 16 MiB`**.
   - Skip decode (return placeholder / `NULL`) if `usable - estimated_peak < 12 MiB`.
2. **Row-by-row PNG decode (eliminate 24 MiB `rgba` buffer):**
   - Replace libpng's simplified `png_image_finish_read()` all-at-once buffer (`L154-155`) with `png_create_read_struct` / `png_read_info` + streaming row buffer (`width * 4` bytes, e.g., `2400 * 4 = 9.6 KiB`) feeding a streaming box-filter accumulator directly into the `360×360` output buffer!
   - Also validate image dimensions (`width`, `height`) from header **before** allocating any buffer, and reject absurd aspect ratios or decompression bombs (e.g., `file_len` vs `width * height` check).
3. **Stream folder images from disk** instead of loading the entire 12 MiB file into RAM before decoding (`FILE *` + libpng custom read callback / `jpeg_stdio_src`). That removes the 12 MiB compressed buffer peak too!
4. **Add NULL checks** on `cover_placeholder()`, `vinyl_disc()`, `vinyl_label()`, `insert()`, `cover_request()`, `cover_init()`, and only assign `*len = n` in `read_file()` when `buf != NULL`.
5. Keep `cover.c` RAM cache small (4 entries, ~2 MiB); do **not** add an unbounded SD disk cache in v1.

---

## 5. Wave 4 Soak & Fault-Injection Test Matrix

Run telemetry during every scenario using [`tools/sorane-bench.py`](../../tools/sorane-bench.py):

```sh
# 1. Print read-only probe script and copy/run on Disc (writes only /tmp/sorane-bench.log):
python tools/sorane-bench.py device-probe-script --interval 1 > probe.sh

# 2. Generate synthetic test libraries (1k / 10k / 30k / 60k, with CJK, long paths, multi-disc, covers):
python tools/sorane-bench.py gen-library --out ./bench-30k --count 30000 --with-covers

# 3. Evaluate captured snapshots against Report C §6 provisional budgets:
python tools/sorane-bench.py parse-telemetry --meminfo meminfo.txt --pagetypeinfo pagetypeinfo.txt --smaps smaps.txt --status status.txt --stat stat.txt --mode idle
```

### 5.1 Soak & stress matrix

| ID | Scenario | Duration / Scale | Key Signals / Pass Criteria |
|---|---|---|---|
| S1 | Idle baseline on Now Playing | 10 min | `usable_bytes >= 25 MiB` (provisional); UI+core RSS `<= 12 MiB`; `majflt` ≈ 0/min |
| S2 | FLAC playback, screen off | 60 min soak | Flat `VmRSS` / `Private_Dirty` (no leak); `majflt` ≈ 0/min; battery drain logged for #63 |
| S3 | Open Songs & scroll end-to-end | 1k / 10k / 30k / 60k | UI+core RSS `<= 20 MiB` at 30k (provisional); first rows `<= 300 ms`; full open `<= 1 s`; no crash |
| S4 | Large queue scroll (16k items) | Full top-to-bottom | Verify `pager.c` evicts old pages; `Private_Dirty` stays bounded |
| S5 | Rapid track skip | 30 skips @ 2 Hz | Confirmed state matches final track; no stuck overlay; no UI hang |
| S6 | Cover churn + `CoverStress_LargePNG` | 50 album changes + 2400×2400 PNG | Decode peak `<= 16 MiB`; skipped cleanly if `usable - peak < 12 MiB`; no OOM kill |
| S7 | BT + Wi-Fi concurrent playback | 30 min | Audio stable; no runaway RSS in `bluealsa` / `wpa_supplicant` / `discui` |
| S8 | Large playlist load (5k tracks) | 10 runs | No `discsys` watchdog kill; median & p95 reported |

### 5.2 Card-pull fault matrix

| ID | Fault Condition | Expected Recovery / Pass Criteria |
|---|---|---|
| C1 | Pull microSD while idle | Graceful mount-lost event; UI stays alive; no crash |
| C2 | Pull microSD mid-FLAC playback | MPD stops cleanly with error; UI shows error/stopped state, not frozen |
| C3 | Pull microSD during Songs DB scan (`mpddb`) | `scan_db()` / `mpddb_read()` returns error cleanly; no segfault, no partial corrupt list |
| C4 | Pull microSD during cover `read_file()` | Returns `NULL`, placeholder shown; worker thread stays healthy |
| C5 | Re-insert microSD after C1–C4 | Mount recovers cleanly; library/playback resumes without reboot |

### 5.3 Bluetooth-drop fault matrix

| ID | Fault Condition | Expected Recovery / Pass Criteria |
|---|---|---|
| B1 | Headset powered off mid-playback | Output drops cleanly; no busy loop; error/disconnected state visible |
| B2 | Out-of-range disconnect + return | Clean reconnect or explicit failure status (no misleading permanent "ok") |
| B3 | Unsupported codec selection / negotiation failure | Explicit failure result surfaced; falls back safely |
| B4 | Rapid connect/disconnect loop (10 cycles) | No leaked fds, no hung `discsys` thread, flat RSS |
| B5 | AVRCP metadata stall | Playback continues; UI remains responsive to physical keys/touch |

### 5.4 Power-cut, service-kill & watchdog matrix

| ID | Fault Condition | Expected Recovery / Pass Criteria |
|---|---|---|
| P1 | `kill -9` MPD during `play` | UI sees `idle_lost()`, drops both conns, retries every 1 s, refreshes cleanly on respawn |
| P2 | `SIGSTOP` MPD for 25 s during playlist load | **Expected to FAIL before Step 4** (reproduces `discsys` ~20 s `SIGKILL` watchdog hazard); **MUST PASS after Step 4** |
| P3 | Restart `discsys` during active UI | Screen forced on as fail-safe; reconnects via `hello ui` and recovers full snapshot |
| P4 | Simulated crash during `ui.state` / `.m3u8` write | Atomic temp + `fsync` + `rename` leaves either old or new complete file, never truncated |
| P5 | Unexpected power loss during idle / playback | Clean boot; SD card intact (read-only mount); settings file valid |

> [!WARNING]
> **Do NOT run unscheduled mid-flash NAND power-cut tests on the Disc.** As documented in [`MIGRATION-AND-RESTORE.md`](MIGRATION-AND-RESTORE.md) §4, `discflash` rewrites `mtd2` in ascending order starting at block 0, so a mid-write power cut requires PC mask-ROM recovery (`discfw-flasher`).

### 5.5 Provisional budget table (Report C §6 — revise after first device baseline)

| Metric (30k songs) | Provisional Limit | Measured |
|---|---|---|
| UI + core RSS, idle on Now Playing | `<= 12 MiB` | *(pending device run)* |
| UI + core RSS, Songs open | `<= 20 MiB` | *(pending device run)* |
| Core alone (CLI, connected, idle) | `<= 2 MiB` private | *(pending device run)* |
| Usable memory (`MemAvailable - HighAtomic`), idle | `>= 25 MiB` | *(pending device run)* |
| Usable memory, worst scenario | `>= 12 MiB` | *(pending device run)* |
| Cover decode peak | `<= 16 MiB` (skip if usable after `< 12 MiB`) | *(pending device run)* |
| UI thread blocked by core | 0 I/O; no frame gap `> 100 ms` | *(pending device run)* |
| Command → confirmed result (idle MPD) | p95 `<= 150 ms` (excl. rate change) | *(pending device run)* |
| Open Songs | `<= 1 s`, first rows `<= 300 ms` | *(pending device run)* |
| Major faults (`majflt`) in steady playback | `~0 / min` | *(pending device run)* |
