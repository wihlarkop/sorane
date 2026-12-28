# `soranectl` Specification

Status: initial headless diagnostic CLI (Sorane Next, based on `discfw` commit `ce6f658`).
Source: `src/soranectl/main.c`, `src/soranectl/Makefile`.
Background: `reports/C-core-performance.md` (§3.3, §4.4, §4.5, §5.1, §6, §7).

## 1. Purpose and Safety Model

`soranectl` is a read-only, LVGL-free, portable POSIX C11 diagnostic CLI for
inspecting a running `discfw` / Sorane stack without altering playback state,
settings, or UI ownership.

### Critical invariant: plain `hello`, NEVER `hello ui`

When connecting to `discsys` (`DISCSYS_SOCK`, default `/run/discsys.sock`),
`soranectl` **MUST** send:

```text
hello\n
```

It **MUST NEVER** send `hello ui\n`.

In `src/discsys/server.c`, receiving `hello ui`:
1. Clears `clients[i].ui = false` on **every** other connected client (hijacking
   the real UI's role).
2. Calls `screen_ui_started()` and `ota_ui_hello()`.
3. Subscribes the connection to `server_ping_ui()` (`src/discsys/main.c`
   `PING_S = 5`, `src/discsys/server.c` `UI_MISSES = 3`). After more than 3
   missed pings (~20 s), `discsys` calls `kill(cl->pid, SIGKILL)`.

`soranectl` enforces this rule both by construction and with an explicit
guard (`is_forbidden_hello_ui()`) inside `send_all()`.

Plain `hello\n` sets `cl->watch = true` and `cl->ui = false`, returns `ok\n`,
and immediately emits the full `!state k=v ...` snapshot line.

## 2. Exact Paths and Environment Variables (`ce6f658`)

Verified against `src/common/paths.c` and `src/common/include/disc/conn.h`.
Note that runtime overrides use the **`DISC_*`** prefix (not `DISCFW_*`).

| Env var | Default | Used for |
|---|---|---|
| `DISC_RUN_DIR` | `/run` | Runtime sockets & state flags |
| `DISC_DATA_DIR` | `/usr/data/discfw` | Persistent settings, state, MPD DB |
| `DISC_SHARE_DIR` | `/usr/share/discfw` | Shared data (`zones.tsv`, `blobs.tsv`, etc.) |
| `DISC_LIBEXEC_DIR` | `/usr/libexec/discfw` | Helper executables |
| `DISC_MUSIC_ROOT` | `/media/sd` | Music library mount point |
| `DISC_FAKE_HW` | `0` | Fake hardware mode in `discsys` |
| `MPD_HOST` | *(unset)* | Optional MPD socket path (`/…`) or TCP host |
| `MPD_PORT` | `6600` | MPD TCP port when `MPD_HOST` is a hostname/IP |

Default Unix sockets from `src/common/include/disc/conn.h`:

| Macro | Path |
|---|---|
| `DISCSYS_SOCK` | `$DISC_RUN_DIR/discsys.sock` (`/run/discsys.sock`) |
| `DISCD_SOCK` | `$DISC_RUN_DIR/discd.sock` (`/run/discd.sock`) |
| `DISCUI_SOCK` | `$DISC_RUN_DIR/discui.sock` (`/run/discui.sock`) |
| `DISCRTP_SOCK` | `$DISC_RUN_DIR/discrtp.sock` (`/run/discrtp.sock`) |
| `MPD_SOCK` | `$DISC_RUN_DIR/mpd.sock` (`/run/mpd.sock`) |

An optional compile-time override `-DDISCFW_SYS_SOCK="\"/path\""` is supported
by `src/soranectl/Makefile` (`make DISCFW_SYS_SOCK=/custom/discsys.sock`),
and runtime `--sock PATH` overrides the `discsys` socket on any invocation.

Note on headers: `libdisc` headers live in `src/common/include/disc/*.h`
(not `src/include/disc/`).

## 3. Exit Codes

Aligned with Report C §4.4 / §4.5:

| Code | Name | Meaning |
|---:|---|---|
| `0` | `DONE` | All requested operations/checks confirmed cleanly |
| `1` | `FAILED` | Usage error, connect failed/refused, service returned `err`, or required check failed |
| `2` | `UNKNOWN` | Timeout or disconnect **after** sending a request; caller MUST NOT retry blindly |
| `3` | `PARTIAL` | Partial result (e.g., `ok` without `!state`, `schema` incomplete, or `doctor` warnings) |

## 4. Subcommands

Common options:
- `--sock PATH` — override `discsys` socket path
- `--timeout MS` — request timeout in milliseconds (default `3000`, minimum `50`)
- `--json` — machine-readable JSON output (`status`, `caps`)

### 4.1 `status [--json]`

1. Connects to `discsys.sock`, sends plain `hello\n`, waits for `ok` and the
   immediately following `!state ...` line.
2. Probes socket existence/reachability for `discsys`, `discd`, `discui`,
   `discrtp`, and `mpd` (`connect()` + immediate `close()`, no bytes sent).
3. Reads `/proc/meminfo` and `/proc/pagetypeinfo` (`HighAtomic` reservation)
   when running on Linux.
4. Returns `0` DONE, `1` FAILED (connect refused/`err`), `2` UNKNOWN
   (timeout/EOF before `ok`), `3` PARTIAL (`ok` received without `!state`).

#### JSON Schema (`soranectl.status.v1`)

```json
{
  "schema": "soranectl.status.v1",
  "exit_status": "DONE",
  "exit_code": 0,
  "hello_mode": "plain",
  "discsys": {
    "connected": true,
    "sock": "/run/discsys.sock",
    "state": {
      "screen": "on",
      "locked": "0",
      "vol": "40",
      "out": "bt",
      "jack": "0",
      "mpd": "1",
      "mode": "player",
      "missing": ""
    }
  },
  "sockets": {
    "discsys": { "path": "/run/discsys.sock", "exists": true, "reachable": true },
    "discd":   { "path": "/run/discd.sock",   "exists": false, "reachable": false },
    "discui":  { "path": "/run/discui.sock",  "exists": false, "reachable": false },
    "discrtp": { "path": "/run/discrtp.sock", "exists": false, "reachable": false },
    "mpd":     { "path": "/run/mpd.sock",     "exists": true, "reachable": true }
  },
  "memory": {
    "available": true,
    "mem_total_kb": 120320,
    "mem_free_kb": 42000,
    "mem_available_kb": 58000,
    "buffers_kb": 2000,
    "cached_kb": 16000,
    "swap_total_kb": 0,
    "pagetype_available": true,
    "high_atomic_kb": 0,
    "high_atomic_warning": false,
    "usable_est_kb": 58000
  },
  "paths": {
    "run_dir": "/run",
    "data_dir": "/usr/data/discfw",
    "share_dir": "/usr/share/discfw",
    "libexec_dir": "/usr/libexec/discfw",
    "music_root": "/media/sd",
    "boot_mode": "player",
    "missing": ""
  }
}
```

Values inside `discsys.state` are percent-decoded using `kv_decode()` from
`libdisc` (`src/common/kv.c`) and emitted as JSON strings to avoid lossy type
coercion across firmware versions.

### 4.2 `doctor`

Checks:
- Environment overrides (`DISC_RUN_DIR`, `DISC_DATA_DIR`, `DISC_SHARE_DIR`,
  `DISC_LIBEXEC_DIR`, `DISC_MUSIC_ROOT`, `DISC_FAKE_HW`, `MPD_HOST`, `MPD_PORT`).
- Socket reachability (`discsys`, `discd`, `discui`, `discrtp`, `mpd`).
- Plain `hello` handshake with `discsys`.
- Readability of `DISC_DATA_DIR` (default `/usr/data/discfw`) and
  `DISC_MUSIC_ROOT` (plus free space via `statvfs`).
- Memory headroom from `/proc/meminfo` against provisional budgets from
  Report C §6 (`>= 25 MiB` idle budget, `< 12 MiB` critical warning).
- `HighAtomic` reservation from `/proc/pagetypeinfo` (warns at `>= 8 MiB`
  and computes `usable_est_kb = MemAvailable - HighAtomic`).

Exit codes: `0` DONE (no failures or warnings), `1` FAILED (discsys unreachable
or `data_dir` unreadable), `2` UNKNOWN (handshake timed out after send),
`3` PARTIAL (warnings present, e.g., `discd` absent under `--fake-hw`, low
memory, or `HighAtomic` warning).

### 4.3 `watch`

Sends plain `hello\n`, consumes `ok`, and prints every `!`-prefixed event line
with a `CLOCK_MONOTONIC` timestamp until interrupted with `SIGINT` or `SIGTERM`:

```text
[1234.567] !state screen=on locked=0 vol=40 ...
[1239.812] !vol pct=42
```

Uses `poll()` with a 250 ms slice so signals exit cleanly without blocking on
`read()`. Exit `0` on signal interrupt, `1` on connect/`err`, `2` on
unexpected disconnect after `ok`.

### 4.4 `caps [--json]`

Queries `hello` (for `mode`, `missing`, `mpd`) followed by `schema` on the same
connection. Prints:
- Active boot mode and `missing` feature list
- Availability matrix for modes `player`, `storage`, `usbdac`, `btrx`,
  `airplay`, `rtp` (matching `disc_has()` semantics in `src/common/paths.c`)
- Settings schema counts (`total`, `bool`, `int`, `enum`, `str`, `conditional`)
  and every key carrying a `needs=` constraint

JSON schema identifier: `soranectl.caps.v1`.

## 5. Building

```sh
# Against installed libdisc in sysroot/staging:
make -C src/soranectl

# Against local in-tree src/common/libdisc.a:
make -C src/common
make -C src/soranectl LOCAL_LIBDISC=1

# Optional compile-time default socket override:
make -C src/soranectl DISCFW_SYS_SOCK=/tmp/custom/discsys.sock
```

No LVGL, GLib, or `libmpdclient` dependency. Links only `libdisc` (GPL-3.0+).

## 6. Future Integration with `libsorane`

Once `libsorane` (Report C §4) exists:
- `soranectl` becomes a thin frontend over `sor_open(&(struct sor_config){ .read_only = true, ... })`.
- Existing read-only commands (`status`, `doctor`, `watch`, `caps`) map directly
  to `sor_player_get`, `sor_system_get`, `sor_next_event`, and `sor_can`.
- The exit-code contract (`0`/`1`/`2`/`3`) maps directly to `enum sor_status`:
  - `SOR_DONE` -> `0`
  - `SOR_FAILED`, `SOR_REJECTED`, `SOR_UNAVAILABLE` -> `1`
  - `SOR_UNKNOWN` -> `2`
  - `SOR_PARTIAL` -> `3`
- Write subcommands (`play`, `enqueue`, `setting`, `bt`, `wifi`) should remain
  opt-in and wait for confirmed `SOR_EV_RESULT` events rather than trusting
  `discsys`'s asynchronous `ok` replies.
