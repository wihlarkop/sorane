# Sorane Next Offline-First Scrobbler (`v1.11`)

An opt-in, offline-first scrobbler inside `src/discsys/` that overrides the weak `listen_counted()` symbol from `src/discsys/listen.c`, persists counted plays durably under `/usr/data/discfw/`, and submits them over HTTPS when Wi-Fi is connected and the device clock is valid.

Supports **ListenBrainz** (token auth) and **Last.fm** (API key + API secret + session key).

---

## Status & Verification Scope

This implementation is **coding only** on branch `wihlarkop/v111-scrobbler` (based on `7a387fb`). No builds, compilers, test suites, Docker runs, mock-server tests, or on-device tests have been executed yet. See [Pending Verification](#pending-verification) below.

---

## Configuration

### 1. Opt-in settings (`settings`)

Defined in `src/common/settings_schema.c` under page `playback`:

| Key | Type | Default | Values | Description |
|-----|------|---------|--------|-------------|
| `scrobble.enabled` | `bool` | `0` | `0` / `1` | Master opt-in switch. No entries are queued and no network traffic is sent when `0`. |
| `scrobble.service` | `enum` | `both` | `both`, `listenbrainz`, `lastfm` | Which configured service(s) receive counted plays. |

English strings mirrored in `src/discui/lang/id.tsv`:
- `Scrobble played tracks`
- `Scrobble service`

No secrets are stored in `settings`, exposed through `discsys` `get`/`list`/`schema`, or included in settings backups.

### 2. Dedicated `0600` secrets file (`/usr/data/discfw/scrobble.conf`)

Create `/usr/data/discfw/scrobble.conf` (respecting `DISC_DATA_DIR` on host tests) with **strict mode `0600`**:

```ini
# ListenBrainz user token (Settings -> MusicBrainz/ListenBrainz User Token)
listenbrainz_token=<your-listenbrainz-token>

# Last.fm API credentials + obtained session key (auth.getSession)
lastfm_api_key=<your-lastfm-api-key>
lastfm_api_secret=<your-lastfm-api-secret>
lastfm_session_key=<your-lastfm-session-key>
```

Security enforcement in `src/discsys/scrobble.c`:
- Opened with `O_RDONLY | O_NOFOLLOW` and verified with `fstat()` (`S_ISREG`).
- Refuses to load if any group/other permission bit is set (`(st.st_mode & 0077) != 0`).
- Rejects files larger than `16 KiB` or values containing ASCII control characters.
- Secret values are never logged to syslog or returned over IPC/`soranectl`.
- In-memory secret buffers (`creds`, `Authorization` header, Last.fm `api_sig` input, POST body) are zeroed with a volatile scrub helper before reuse or shutdown.

### 3. Backup exclusion list (for `flasher-app` & backup tools)

Exclude the following files and key names from unencrypted settings backups/exports:

- **Files under `/usr/data/discfw/`:**
  - `scrobble.conf` (contains credentials)
  - `scrobble.queue` (listening history queue; optional to exclude for privacy)
- **Exact secret key names inside `scrobble.conf`:**
  - `listenbrainz_token`
  - `lastfm_api_key`
  - `lastfm_api_secret`
  - `lastfm_session_key`

---

## Setup Guides

### ListenBrainz
1. Copy your user token from ListenBrainz account settings.
2. Add `listenbrainz_token=<token>` to `/usr/data/discfw/scrobble.conf` and run `chmod 600 /usr/data/discfw/scrobble.conf`.
3. Enable scrobbling: `scrobble.enabled=1` and `scrobble.service=listenbrainz` (or `both`).
4. Run `soranectl scrobble reload` and verify `lb_configured=1` and `lb_token=****` via `soranectl scrobble status`.

### Last.fm
1. Create a Last.fm API account to obtain `api_key` and `api_secret`.
2. Obtain a session key (`sk`) via the standard Last.fm desktop/web `auth.getToken` + `auth.getSession` flow (performed off-device so the user never enters their Last.fm password on the Disc).
3. Add `lastfm_api_key`, `lastfm_api_secret`, and `lastfm_session_key` to `/usr/data/discfw/scrobble.conf` with mode `0600`.
4. Enable scrobbling: `scrobble.enabled=1` and `scrobble.service=lastfm` (or `both`).
5. Run `soranectl scrobble reload` and verify `lfm_configured=1` via `soranectl scrobble status`.

---

## Security & Privacy Guarantees

- **Pinned HTTPS endpoints only** (no configurable URLs / no SSRF):
  - ListenBrainz: `https://api.listenbrainz.org/1/submit-listens`
  - Last.fm: `https://ws.audioscrobbler.com/2.0/`
- **Strict TLS verification** via `libcurl` + OpenSSL (`BR2_PACKAGE_LIBCURL_OPENSSL=y`, `BR2_PACKAGE_CA_CERTIFICATES=y`):
  - `CURLOPT_SSL_VERIFYPEER = 1L`
  - `CURLOPT_SSL_VERIFYHOST = 2L`
  - `CURLOPT_CAINFO = "/etc/ssl/certs/ca-certificates.crt"` (when readable)
  - `CURLOPT_PROTOCOLS_STR = "https"` / `CURLOPT_REDIR_PROTOCOLS_STR = "https"` (fallback to `CURLPROTO_HTTPS` on older libcurl)
  - `CURLOPT_FOLLOWLOCATION = 0L` (never follows redirects with auth headers or tokens)
  - `CURLOPT_CONNECTTIMEOUT = 8L`, `CURLOPT_TIMEOUT = 20L`, `CURLOPT_NOSIGNAL = 1L`
  - Response bodies hard-capped at `64 KiB` to protect the 117.5 MiB RAM budget.
- **Zero extra crypto dependencies:** Last.fm MD5 `api_sig` uses GLib's `g_compute_checksum_for_string(G_CHECKSUM_MD5, ...)`.
- **Masked status output:** `discsys` returns `****` (never raw values or prefixes) for configured secret fields, and `soranectl scrobble status` enforces the same masking defensively.

---

## Offline Queue, Storage & Memory Safety

- **Location:** `/usr/data/discfw/scrobble.queue` (via `disc_data_path("scrobble.queue")`). Works even when the SD card is mounted read-only (never touches SD or `/dev/cs43131*`).
- **Format:** UTF-8 TSV with backslash escaping (`\\`, `\t`, `\n`, `\r`), fields truncated safely on UTF-8 codepoint boundaries (max 512 raw bytes per field):
  ```
  <unix_ts>\t<duration_s>\t<pending_mask>\t<artist>\t<album>\t<title>\n
  ```
  `pending_mask` is a bitmask (`1` = ListenBrainz, `2` = Last.fm, `3` = both), so partial success against one service never re-submits or drops the track for the other service.
- **Hard bounds:**
  - Max **500 entries**
  - Max **256 KiB** total encoded size
  - When full, the oldest entry is evicted with a rate-limited `LOG_WARNING` syslog message and `dropped` counter increment.
- **Atomic writes:** Writes to `scrobble.queue.new` with `O_NOFOLLOW` and mode `0600` (`fchmod`), then calls `disc_finish_atomic()` (`fflush` + `fsync` + `fclose` + `rename` + parent dir `fsync`). When empty, unlinks the queue file and fsyncs the parent directory.
- **Non-blocking main loop:** All HTTP requests and queue fsyncs run on a single GLib worker thread (`GThread`). `listen_counted()` only enqueues in memory and wakes the worker via `GCond`. Shutdown sets an atomic stop flag (checked in `CURLOPT_XFERINFOFUNCTION`), joins the worker, and flushes any dirty queue state.
- **Monotonic entry IDs:** Removing submitted entries matches by monotonic `uint64_t id`, so concurrent `clear` or ring eviction during an in-flight POST cannot delete the wrong entry.

---

## Submission, Retry & Error Semantics

Explicit outcomes (`enum scrobble_outcome` in `src/discsys/scrobble.h`):

| Outcome | Meaning |
|---------|---------|
| `DONE` | All tracks in batch accepted (HTTP 200; Last.fm `ignored == 0`). |
| `PARTIAL` | Last.fm HTTP 200 with some tracks accepted and some permanently ignored by Last.fm filters (`@attr.ignored > 0`). |
| `RETRY` | Transient error (curl network error, timeout, HTTP 429, HTTP 5xx, Last.fm errors `8, 11, 16, 29`, or single-track isolation triggered). |
| `REJECTED` | Permanent HTTP 400/413/422 (dropped after single-track isolation), or auth failure (HTTP 401/403 or Last.fm errors `4, 9, 10, 13, 14, 15, 26`). |
| `FAILED` | Local failure (e.g., `curl_easy_init` or allocation failure). |
| `UNAVAILABLE` | Disabled, missing credentials, stopped during shutdown, or not yet run. |

Behavior details:
- **Clock sanity:** Both enqueue (`listen_counted()`) and submission check `gmtime_r(&ts, &tm) && tm.tm_year + 1900 >= 2024`. Entries are skipped/deferred when the device clock is unset.
- **Wi-Fi reconnect:** `server.c:wifi_status_poll()` calls `scrobble_on_wifi(connected)` on link state changes. Reconnecting clears transient backoff timers and triggers an immediate flush (without overriding an `auth_paused` state).
- **Exponential backoff:** Transient failures back off `30s -> 60s -> 120s -> ... -> 3600s` per service independently.
- **Auth pause (no endless 401/403 retries):** On HTTP 401/403 or Last.fm auth/key errors, that service sets `auth_paused=1`, stops sending requests, and keeps queued entries intact until the user fixes `scrobble.conf` and runs `soranectl scrobble reload` (or `flush`).
- **Batch isolation:** ListenBrainz and Last.fm submit up to 50 tracks per batch. On HTTP 400/413/422 (or Last.fm error `6`) for a multi-track batch, the service temporarily switches to batch size 1 so a single malformed track cannot drop 49 good tracks.

---

## `soranectl scrobble` CLI

Always connects directly to `discsys` and sends plain `scrobble <verb>` (never `hello ui`):

```sh
soranectl scrobble status [--json] [--sock PATH] [--timeout MS]
soranectl scrobble flush [--sock PATH] [--timeout MS]
soranectl scrobble clear [--sock PATH] [--timeout MS]
soranectl scrobble reload [--sock PATH] [--timeout MS]
```

---

## Compatibility with `v1.2` Listening Stats

`src/discsys/listen.c` previously gated `listen_counted()` solely on `play.listen_recording`. That line is updated to:

```c
bool enabled = set_get_bool("play.listen_recording");
bool scrobble = set_get_bool("scrobble.enabled");
bool counted = (enabled || scrobble) && duration > 30 && seconds >= MIN(duration / 2, 240u);
```

- `play.listen_recording` still exclusively controls local monthly TSV stats under `<music_root>/.discfw/listening/YYYY-MM.tsv`.
- `scrobble.enabled` exclusively controls `scrobble.c` queueing and HTTPS submission.
- Either feature can be turned on or off independently without affecting the other.

---

## Buildroot & Packaging Changes

- `src/discsys/Makefile`: added `libcurl` to `PKGS`.
- `package/discsys/Config.in`: selected `BR2_PACKAGE_LIBCURL` and `BR2_PACKAGE_CA_CERTIFICATES`.
- `package/discsys/discsys.mk`: added `libcurl ca-certificates` to `DISCSYS_DEPENDENCIES`.
- `configs/disc_defconfig`: already enables `BR2_PACKAGE_LIBCURL_OPENSSL=y` and `BR2_PACKAGE_CA_CERTIFICATES=y` (no defconfig edit needed).
- `docker/hosttest.Dockerfile`: already installs `libcurl4-openssl-dev` and `ca-certificates`.

---

## Pending Verification

The following checks have **not** been run in this coding-only task and remain required before merging/flashing:

1. **Host compile & unit tests (Linux/Docker):**
   ```sh
   scripts/host-test --container unit
   scripts/host-build discsys
   scripts/host-build all
   ```
   Verify zero compiler warnings under `-Wall -Wextra -std=gnu11` (`discsys`) and `-Wall -Wextra -Wpedantic -std=c11` (`soranectl`), and confirm `test_settings.c` passes with the new schema keys.
2. **UI / sys pytest regression checks:**
   ```sh
   scripts/host-test --container ui -- test_sys.py test_settings.py test_soranectl.py
   ```
   Verify `test_every_schema_page_is_reachable`, `test_schema_describes_every_setting`, and `soranectl` usage/exit-code checks pass.
3. **Mock-server integration tests (to be added/run in host test container):**
   - ListenBrainz `single` (1 track) and `import` (batch > 1) JSON schema, UTF-8 escaping, `Authorization: Token`, and `duration_ms`.
   - Last.fm `track.scrobble` batch up to 50, ASCII-sorted MD5 `api_sig` verification (including index ordering `artist[10]` vs `artist[2]`), URL-encoding of UTF-8 / spaces / ampersands, and `@attr.accepted` / `@attr.ignored` parsing.
   - Offline queueing -> Wi-Fi reconnect flush; `scrobble.queue` cap at 500 entries / 256 KiB drops oldest with warning.
   - HTTP `401`/`403` and Last.fm errors `4`/`9`/`10`/`13` pause service without retrying endlessly and retain queue.
   - HTTP `400` batch isolation drops only the bad track.
   - HTTP `429`/`500`/timeout trigger exponential backoff (`30s`..`3600s`).
   - Clock unset (`< 2024`) skips enqueue and submission.
   - Insecure `scrobble.conf` permissions (e.g. `0644`) are rejected with `conf_err` and zero secrets loaded.
   - Verify no secret substrings ever appear in syslog, `soranectl scrobble status`, `soranectl scrobble status --json`, `discsys list`, or `discsys schema`.
   - AddressSanitizer / UBSan / LeakSanitizer clean run (`scripts/host-build test-asan` and `discsys` under ASan).
4. **Full Buildroot firmware build (GitHub Actions):**
   - Trigger manual `workflow_dispatch` on `.github/workflows/build.yml` (`build_mainline=false`).
   - Verify `discsys` links cleanly against target MIPS32r5 + FP64 + NaN2008 + uClibc-ng `libcurl` + OpenSSL and passes `check-abi.sh`.
5. **Real-device verification (after owner gates pass):**
   - Verify `/etc/ssl/certs/ca-certificates.crt` resolves real TLS certificates for `api.listenbrainz.org` and `ws.audioscrobbler.com` with peer/host verification enabled.
   - Verify `discsys` RSS and `/usr/data` UBIFS headroom remain within budget while queueing 500 tracks and flushing a 50-track batch over Wi-Fi.
   - Verify `scrobble.conf` persists across reboot with `0600` mode and `scrobble.queue` survives power cut mid-session.
   - Verify `play.listen_recording=0` with `scrobble.enabled=1` still scrobbles without writing SD TSV files, and `play.listen_recording=1` with `scrobble.enabled=0` writes TSV files with zero network traffic.
   - Verify `flasher-app` backup/export code excludes `scrobble.conf` and the 4 listed secret keys (separate follow-up check in `flasher-app`).
