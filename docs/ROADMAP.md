# Sorane — Candidate Roadmap (Owner Review Draft)

**Status: DRAFT / NOT AN EXECUTION ORDER.** Prepared 2026-11-15 for owner feedback. No candidate below has been accepted into implementation scope merely because it appears here. Feature issue selection, sequencing, experience decisions and visual identity await the owner. The canonical approval/dispatch issue is [ROADMAP-001 #2](https://github.com/wihlarkop/sorane/issues/2). [AGENTS.md](../AGENTS.md) defines the issue-first PR/agent rules.

## Product position and acceptance tiers

**Sorane = an original, lightweight, round-screen SNOWSKY DISC music-player UI** that ultimately can use the stock `mq_player`, plus optional host-specific services. It is not a complete device OS, a stock audio-engine rewrite, or a replacement for [SNOWSKY DISC Lab](https://github.com/wihlarkop/snowsky-disc-lab).

Acceptance is deliberately layered:
1. **Desktop preview:** C + LVGL/SDL2; Windows PowerShell/VS2022 first, Linux also supported. Mock tracks, navigation and controls. Does *not* play real audio.
2. **Reviewed MIPS device UI build:** cross-compile, exact ABI/firmware requirements, platform/input adapter; successful compilation ≠ boot.
3. **Lab stock-player QEMU:** separate owner-authorized, firmware-approved stock `mq_ui` / `mq_player` interaction, IPC, audio and input evidence. Depends on Lab's still-unfinished M1 gates.
4. **Real DISC:** input, battery/performance/thermal, DAC, music storage, sleep/wake, update/recovery verified on physical hardware with owner permission. QEMU is not certification.

The public project can progress stages 1/2 without waiting on every Lab milestone. No device-ready release until the relevant 3/4 gates pass.

## Milestone candidates

Legend: **BASE** = working source exists but Draft/unmerged; **RECOMMENDED MVP** = recommended by ChatGPT, not owner-selected; **OPTIONAL** = later; **BLOCKED** = cannot be device-accepted before platform evidence.

### S0 — Native development baseline

| ID | Candidate | Recommendation | Exit evidence |
| --- | --- | --- | --- |
| S0-01 | Windows 11 PowerShell + VS2022/MSVC + pinned LVGL/SDL2 native preview | **BASE — [Draft PR #1](https://github.com/wihlarkop/sorane/pull/1)** | Actual Windows Now Playing/Library owner screenshots, independent exact-head build CI, then PR merge |
| S0-02 | Linux native preview and headless smoke on exact build | **BASE — Draft PR #1** | Linux build/smoke records; not hardware success |
| S0-03 | Slim CMake dependencies, license/pin audit, repeatable commands and release artifact naming | Recommended | No redundant LVGL demos, clear build steps and source hashes |
| S0-04 | Basic app lifecycle: exit, recoverable demo session, no window hang, deterministic mock dataset | Recommended | Owner preview navigation + explicit exit, clean shutdown observation |

**Dependency:** S0-01 reviewed/merged before S1/S2 production source changes. Documentation/design research can proceed independently without modifying its source.

### S1 — Sorane design language, circle-first navigation

| ID | Candidate | Recommendation |
| --- | --- | --- |
| S1-01 | **UX concept/design brief:** 2–3 visual directions, typography, palette, album art treatment, window-to-circle safe margins, controls, accessibility and reference sketches | **RECOMMENDED MVP (design first)** |
| S1-02 | Reusable UI components and navigation shell for a 360×360 round touchscreen | **RECOMMENDED MVP** |
| S1-03 | Polished **Now Playing**: actual mock cover image, title/artist, play state, progress/time, repeat/shuffle display, responsive layout | **RECOMMENDED MVP** |
| S1-04 | **Album Library**: browse albums, artists and tracks; album detail, track selection and Back behavior | **RECOMMENDED MVP** |
| S1-05 | **Alphabet scrubber** matching the intended *hold then slide left/right* interaction: normal vertical scrolling; long-press enters A–Z; horizontal movement previews letter; release jumps to nearest matching album; clear feedback/gesture cancellation | **RECOMMENDED MVP** |
| S1-06 | Gesture and hardware-key UX specification (tap, long-press, drag, vertical scroll, back, lock, volume) with conflict/edge-case handling | **RECOMMENDED MVP** |
| S1-07 | Touch targets, contrast and truncated/long title behavior on circle edges; scalable font preview | **RECOMMENDED MVP** |
| S1-08 | Motion system: transitions, album art animation and reduced-motion/low-power fallback | **OPTIONAL** |

Alphabet behavior is a **proposed Sorane design**, not a verified implementation or exact reverse-engineered stock gesture specification. Test pointer press/drag in Windows; later validate touch-controller event behavior on real hardware.

### S2 — Music workflows and backend boundary (host mock first)

| ID | Candidate | Recommendation |
| --- | --- | --- |
| S2-01 | **Player backend interface**: read-only state, play/pause/prev/next, seek, volume, shuffle/repeat, events, connection/error states; independent mock and eventual stock transport | **RECOMMENDED MVP** |
| S2-02 | Deterministic mock catalog with albums/artists/tracks, long labels, duplicate names, emoji/non-Latin, track metadata and artwork placeholders; no personal music required | **RECOMMENDED MVP** |
| S2-03 | Playback queue: view/up next, add/clear/reorder if future actual player supports it | **RECOMMENDED MVP (initial UI)** |
| S2-04 | Album/artist/track A–Z grouping + precomputed letter jump-index; non-Latin/numeric bucket, empty-letter behavior and stable ordering | **RECOMMENDED MVP** |
| S2-05 | Local search/filter/sort in preview with an optional on-screen keyboard model | **LATER** |
| S2-06 | Favorites/liked tracks and personal playlists, then persistence when storage integration exists | **LATER** |
| S2-07 | Folder browsing / file-based discovery including SD card paths | **LATER** |
| S2-08 | Recently played, resume last track, new albums, listening history | **LATER** |

**Strict seams:** S1 is UI presentation; S2-01 is player contract; S2-02 is synthetic data. Coordinate the public API in one reviewed design/contract issue before separate writers change the same `src/ui.c`.

### S3 — MIPS platform port and stock-player integration

| ID | Candidate | Recommendation |
| --- | --- | --- |
| S3-01 | Pin and review MIPS32 toolchain, ABI, sysroot, license and dependencies, without bundling private firmware | **REQUIRED DEVICE PATH** |
| S3-02 | Device-oriented display/input/runtime platform adapter separated from SDL2 preview | **REQUIRED DEVICE PATH** |
| S3-03 | Evidence-scoped IPC contract with stock `mq_player`, including message formats, error handling, queues and version compatibility | **REQUIRED DEVICE PATH** |
| S3-04 | Implement real adapter for verified play/pause, track metadata, seek and volume only where exact firmware contract supports it | **REQUIRED DEVICE PATH** |
| S3-05 | SD library metadata, cover art/file handling, settings persistence on actual device using reviewed rights/perms | **REQUIRED DEVICE PATH** |
| S3-06 | Process lifecycle and resource budget: startup, crash, reconnection, clean shutdown and RAM/CPU/frame-timing evidence | **REQUIRED DEVICE PATH** |

**Blockers:** stock-player IPC and QEMU execution are separate gates. No guessed proprietary struct fields or unverified version-specific offsets. Device-side package is not automatically safe when the MIPS linker succeeds.

### S4 — QEMU, compatibility, and controlled hardware acceptance

| ID | Candidate | Recommendation |
| --- | --- | --- |
| S4-01 | Register Sorane as a generic external UI candidate in SNOWSKY DISC Lab without hardcoding special host privileges | **REQUIRED DEVICE PATH** |
| S4-02 | Run reviewed Sorane build with stock `mq_player` in QEMU; verify fresh frames, input, metadata and IPC, correct shutdown | **BLOCKED on Lab M1** |
| S4-03 | Actual short audio/PCM, SD catalog and playlist scenarios with version-specific fixtures/evidence | **BLOCKED on Lab M1** |
| S4-04 | Firmware profiles and compatibility results: V2.57 initial, others only after independently established contracts | **BLOCKED on measured evidence** |
| S4-05 | Owner-controlled physical device testing: touch, real buttons, DAC/headphone, battery, suspend, heat/performance and recovery | **BLOCKED on hardware approval** |

No firmware/license bypass or proprietary binaries in GitHub Actions. A PC mock or QEMU pass is **not** an actual DAC/USB/Bluetooth/wakeup PASS.

### S5 — Device usability and playback polish

| ID | Candidate | Recommendation |
| --- | --- | --- |
| S5-01 | Output/volume UX (headphone/USB/Bluetooth where genuinely supported) and safe maximum volume | Recommended after device IPC |
| S5-02 | Repeat/shuffle/seek/progress and now-playing resume matching observed stock behavior | Recommended |
| S5-03 | Stock-supported EQ presets / equalizer settings; no DSP claim without actual evidence | Later |
| S5-04 | Gapless playback, replay-gain and crossfade feasibility separately evaluated (may require more than UI) | Later/research |
| S5-05 | Battery, charging, sleep timer, lock-screen, auto-suspend, clock and playback-on-wake UI | Recommended |
| S5-06 | Bluetooth/headphone connection indicators and error recovery where stock supplies events | Later |
| S5-07 | File-format metadata/codec status (FLAC, MP3, AAC etc) based on observed player support | Later |

### S6 — Personalization, discovery and richer music experience

| ID | Candidate | Recommendation |
| --- | --- | --- |
| S6-01 | Themes (dark/light/accent and a small set of Sorane themes), custom fonts with redistribution checks | Later |
| S6-02 | Lyrics: synchronized LRC and fallback plain-text lyrics, with visible rights/encoding handling | Later |
| S6-03 | Album artwork: embedded cover fallback, caching, responsive thumb/full cover, graceful missing image | Recommended |
| S6-04 | Optional visualizers, vinyl/CD-style animation, low-FPS/power-safe fallback | Later |
| S6-05 | Audiobook/podcast chapter navigation and bookmarks | Optional |
| S6-06 | User-selectable home widgets, concise quick settings and configurable hardware shortcuts | Optional |
| S6-07 | Localization and readable long/non-Latin metadata, text encoding and sorting | Recommended from first library |

### S7 — Network and optional apps/features (opt-in, feasibility first)

| ID | Candidate | Recommendation |
| --- | --- | --- |
| S7-01 | Wi-Fi connectivity/status and per-feature network/privacy permissions (only where supported) | Later |
| S7-02 | AirPlay **receiver** UI using supported stock-player capability on reviewed firmware | Research |
| S7-03 | AirPlay **sender** with separate process/audio/network pipeline; no implicit receiver equivalence | Research |
| S7-04 | Google Cast/Beam integration with discovery/session/HTTP media flow and licensing checks | Research |
| S7-05 | Internet radio/network stream browser with validated URLs, timeouts, certificate/resource bounds | Optional |
| S7-06 | Spotify/other streaming integration **feasibility and lawful API/SDK path only**; no unsupported certification or bypass | Research / optional |
| S7-07 | Optional companion-service and app extension interfaces, but only when a real Sorane host contract exists | Later |

Avoid implementing unofficial DRM bypass, distributing unlicensed SDK binaries, or committing provider secrets. Resource, battery and network limits remain device acceptance issues.

### S8 — Distribution, updates and ecosystem

| ID | Candidate | Recommendation |
| --- | --- | --- |
| S8-01 | Reproducible versioning, provenance, license/attribution inventory and release notes | Before first release |
| S8-02 | Owner-approved firmware-/key-enrollment-aware **Sorane UI-only signed SD update**; first install/full flash treated separately | After device gates |
| S8-03 | Safe package preparation, explicit owner confirmation, documented recovery and actual post-install version readback | After device gates |
| S8-04 | Register compatibility and update candidate metadata in Lab's eventual Community Update Center | Later |
| S8-05 | Contributor onboarding, sample themes/extensions and documented source integration boundaries | Later |

## Recommended first usable MVP and what to omit

A reasonable **first owner-reviewable Sorane v0.1** is **S0 plus S1-01 through S1-07, S2-01 through S2-04 and S6-07**: one compelling Now Playing screen, album/artist/track navigation, long-press alphabet scrub, realistic synthetic library, explicit mock player state and reliable Windows PowerShell preview.

The initial v0.1 is **host-only**, not a downloadable DISC firmware/update. Deliberately defer Spotify, Google Cast, AirPlay sending, extension hot-loading, cross-fork installation and general-purpose OTA/flash to independent future feasibility issues. Do not delay making the UI beautiful just because stock QEMU acceptance is separately blocked.

## Dynamic dependency and parallel plan (candidate)

```text
S0-01 (existing preview Draft PR #1) ───> S1 navigation shell ──> S1 screens
                                   |                  \──> S1 scrub gesture behavior
                                   └──> S2 player contract ──> S2 mock/catalog & queue
                                                |                    |
                             screen + model interface (merged) ──> host UX integration

S2 player contract + audited stock protocol + S3 toolchain ──> S3 MIPS/IPC device UI
Lab M1 accepted + Sorane real MIPS/IPC ──> S4 stock QEMU acceptance
S4 + owner hardware authorization ──> S4 physical acceptance
Physical compatibility + signing/installer review ──> S8 UI-only delivery
```

**Parallel initially:** design concept proposals, review of platform capabilities and catalog fixture design can be **read-only**, while #1 is in review. After preview is merged, separate disjoint module writers can implement presentation components and mock player backend concurrently **only after a shared interface is merged and they own nonoverlapping paths**. If `src/ui.c` remains monolithic, assign one writer. No global wave barrier; issue-level prerequisites still must be independently reviewed/merged.

## Questions for owner selection

These are open decisions, **not defaults silently encoded in source**:
1. Visual direction: **minimal modern**, **Japanese/J-rock editorial**, or **analogue vinyl/CD**? Light/dark option?
2. Primary library: album-first, artist-first, or dashboard with direct shortcuts?
3. Do we want the **stock-style long-press + horizontal alphabet scrub** as the v0.1 gesture (recommended), with an alternative mode to jump A–Z by touch?
4. Progress/queue controls: swipe up/down, a dedicated button, or top tab? Hardware-key behavior must be separately observed.
5. Which later extras matter first: lyrics, EQ, themes, Internet radio, AirPlay, Cast, Spotify feasibility or extensible apps?
6. Should future releases initially support only stock V2.57, or formally set multiversion compatibility as a later Lab objective (recommended)?

**Process after owner review:** revise this draft → mark selected capabilities in ROADMAP-001 → create scoped implementation GitHub Issues (one per safely independent deliverable) with exact dependencies/write reservations → Codex produces one Draft PR per issue → ChatGPT exact-HEAD review → owner visual/device QA as needed.
