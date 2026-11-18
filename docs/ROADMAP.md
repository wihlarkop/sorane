# Sorane — Candidate Roadmap (Owner Review Draft)

**Status: DRAFT / PARTIAL OWNER DECISIONS.** Prepared 2026-11-15. The owner has selected **A — Quiet Signal** for Sorane v0.1 and requires **one cohesive independent-subagent batch and one Windows manual acceptance pass PER completed host milestone (S1, then S2)**, not per feature and not once after both milestones together. Exact v0.1 feature scope, gesture defaults, interface, QA and issue execution remain subject to review; this direction choice does not authorize source implementation. The canonical approval/dispatch issue is [ROADMAP-001 #2](https://github.com/wihlarkop/sorane/issues/2). [AGENTS.md](../AGENTS.md) defines the issue-first PR/agent rules.

## Approved host preview integration

[HOST-EXT-01 #52](https://github.com/wihlarkop/sorane/issues/52) integrates the standalone lyrics, catalog search, and artwork fallback modules with the DE Hybrid host preview. HUX-04 and Design Kit are merged and HUX-04 passed the owner's eight Windows acceptance checks. The Library Search UI follows the [owner-approved 360 × 360 design](design/search/README.md) and is in Draft PR #53 for independent source review. See the [host integration handoff](operations/parallel-execution.md#host-extension-handoff) for scope and acceptance evidence.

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
| S3-07 | **Versioned capability/provider adapters**: keep UI state and commands separate from `stock-ipc-vX`, any later officially published FiiO API/SDK, and supported community-service backends; declare features and unsupported methods per firmware | **ARCHITECTURE REQUIREMENT, minimal seam only** |

**Blockers:** stock-player IPC and QEMU execution are separate gates. No guessed proprietary struct fields or unverified version-specific offsets. Device-side package is not automatically safe when the MIPS linker succeeds.

### S4 — QEMU, compatibility, and controlled hardware acceptance

| ID | Candidate | Recommendation |
| --- | --- | --- |
| S4-01 | Register Sorane as a generic external UI candidate in SNOWSKY DISC Lab without hardcoding special host privileges | **REQUIRED DEVICE PATH** |
| S4-02 | Run reviewed Sorane build with stock `mq_player` in QEMU; verify fresh frames, input, metadata and IPC, correct shutdown | **BLOCKED on Lab M1** |
| S4-03 | Actual short audio/PCM, SD catalog and playlist scenarios with version-specific fixtures/evidence | **BLOCKED on Lab M1** |
| S4-04 | Firmware profiles and compatibility results: V2.57 initial, others only after independently established contracts | **BLOCKED on measured evidence** |
| S4-05 | Owner-controlled physical device testing: touch, real buttons, DAC/headphone, battery, suspend, heat/performance and recovery | **BLOCKED on hardware approval** |
| S4-06 | **FiiO Control compatibility matrix**: supported firmware, app version, discovery, playlist/control/transfer/wallpaper functions, privacy and state sync tested on stock vs Sorane; unsupported cases must be explicit | **BLOCKED on verified protocol and separate owner/device acceptance** |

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
| S7-08 | **FiiO Control / FiiO Link interoperability**: research the first-party Wi-Fi remote-discovery/control path, inspect only authorized/documented source or legally reviewed protocol behavior, decide whether an existing stock service can be preserved or a narrowly scoped compatibility adapter is necessary | **RECOMMENDED PRIORITY: research during S3, implementation only after evidence** |
| S7-09 | Remote-control security/state continuity: on-network discovery, pairing/authentication if available, access controls, command arbitration with local touchscreen, reconnection, album/playlist/cover transfer permissions and opt-out | Research / depends on S7-08 |

Avoid implementing unofficial DRM bypass, distributing unlicensed SDK binaries, or committing provider secrets. Resource, battery and network limits remain device acceptance issues.

**Source grounding for FiiO Control research (not Sorane compatibility proof):** FiiO says Wi-Fi remote control arrived with DISC firmware V2.40 and requires FiiO Control v4.5.0+; the phone and DISC need the same Wi-Fi network. Android app 4.6.0 (2026-09) adds DISC image transfer. See [FiiO DISC firmware announcements](https://forum.fiio.com/note/showNoteContent.do?id=202601311712087234434&tid=17), [FiiO Japan DISC functions](https://fiio.jp/products/snowsky-disc), [FiiO Control release notes](https://forum.fiio.com/phoneNote/showNoteContent.do?id=202105071628040377809). diskOS's [RE catalogue](https://github.com/b0hemia/diskos/blob/v1.2.2/docs/RE_CATALOGUE.md) associates stock FiiO Link with multicast UDP discovery and TCP control, **not an openly specified Sorane API**. The function's process owner, auth/pairing, data transfer, stock-service longevity and coexistence under replacement `mq_ui` are **UNVERIFIED**; do not call these Sorane-supported from source hints alone.

### S8 — Distribution, updates and ecosystem

| ID | Candidate | Recommendation |
| --- | --- | --- |
| S8-01 | Reproducible versioning, provenance, license/attribution inventory and release notes | Before first release |
| S8-02 | Owner-approved firmware-/key-enrollment-aware **Sorane UI-only signed SD update**; first install/full flash treated separately | After device gates |
| S8-03 | Safe package preparation, explicit owner confirmation, documented recovery and actual post-install version readback | After device gates |
| S8-04 | Register compatibility and update candidate metadata in Lab's eventual Community Update Center | Later |
| S8-05 | Contributor onboarding, sample themes/extensions and documented source integration boundaries | Later |
| S8-06 | **Official FiiO firmware update coexistence**: distinguish vendor firmware online/local ZIP update from Sorane update, inventory current main/recovery/player/UI/kernel identities; prepare backup/recovery and Sorane compatibility preview before owner uses the official update path; expect Sorane may need re-install/rebuild after a firmware update | **REQUIRED OPERATIONS DESIGN before Sorane device release; NOT auto-flash** |
| S8-07 | **Sorane-only updates**: candidate release discovery and provenance, app-only package/signing/key enrollment, local owner confirmation, verified compatibility and atomic rollback/recovery **only where independently supported**; transport can be project-supported SD or opt-in Wi-Fi (not automatically both) | **REQUIRED UPDATE CHANNEL after device acceptance** |
| S8-08 | **Future FiiO open-source/API adoption**: intake published upstream repository/SDK/API/BSP under its real license and revision; map capability/provider implementations, migrate verified adapters without rewriting Sorane screens; keep proprietary stock compatibility as a separately scoped fallback where lawful | **OPTIONAL / CONDITIONAL on genuine first-party publication** |
| S8-09 | **Installed-base and recovery decisions**: distinguish Sorane update, Sorane reinstall, UI-family switch, stock restore and official firmware upgrade; show exactly supported paths, versions and risk; never assume a third-party installer/key/signature or rollback can be reused | **REQUIRED OPERATIONS DESIGN before hardware update** |

## Update pathways and official-source adaptability (design proposal)

**There are three fundamentally separate upgrade decisions**; never silently present them as the same generic OTA:

| Requested action | Intended owner experience | Must establish first | Safe fallback |
| --- | --- | --- | --- |
| **A. FiiO official firmware** (stock system/base) | Lab/Sorane may **check and explain** a vendor announcement, exact device/kernel/recovery/base compatibility and the steps to use FiiO's official procedure. No autonomous Sorane firmware writer. | Official vendor ZIP/provenance, exact version and install requirements, power/backup/recovery, what the vendor update overwrites, whether Sorane will remain bootable. | Update with the verified **official** process or defer; treat Sorane as potentially overwritten/incompatible, then reinstall a separately compatible Sorane version only after new acceptance |
| **B. Sorane application/UI-only** | Compare Sorane releases, explain required stock base, verify signed package and update **only Sorane-owned app files** with explicit user action. | Independently implemented project-specific key enrollment, package format/signature/rollback behavior and actual installed-state identification. No assumptions about diskOS/Disco! keys. | Preserve last accepted Sorane build; rollback only where tested; otherwise follow documented restore/reinstall |
| **C. First installation / change from another custom UI / full image** | Offer compatibility advice and project-specific safe installation or restore instructions, not one-click "update". | Exact existing UI/firmware and image/boot hook identity, migration and keys, recovery image and owner consent; separate higher-risk review. | Use the appropriate tested installer/stock restore instructions, not an assumed interchangeable update bundle |

**Official vendor update today:** [FiiO's own DISC update guide](https://www.fiio.com/newsinfo/1111807.html) documents **Online Update** via Settings → System Settings → System Update → Online Update with sufficient charge/Wi-Fi, and **Local Update** by placing the unmodified firmware ZIP at the root of a supported TF card and selecting Local Update. This is a **stock-device instruction**, not proof that either menu survives a replacement UI or that custom UI persists after a vendor update. The published 2026-09-11 firmware [V2.57 change log](https://forum.fiio.com/note/showNoteContent.do?id=202601311712087234434&tid=17) includes FiiO Link and indexing changes; compatibility must be scoped to each firmware base.

**Third-party reference, not drop-in implementation:** diskOS v1.2.2 [INSTALL](https://github.com/b0hemia/diskos/blob/v1.2.2/docs/INSTALL.md) describes separately signed **app-only Wi-Fi updates** from its own key and a distinct full-image installer/stock restore. Sorane may study this design subject to its GPL/protocol/licensing boundaries, but cannot assume diskOS keys, install image or update service apply to Sorane. Earlier suggested signed SD updates are **only a candidate transport**, not a guaranteed supported stock mechanism. Do not promise automatic rollback until Sorane owns a validated implementation and physical recovery plan.

**If FiiO publishes parts of its source or SDK someday:** no first-party DISC source release or formal compatible developer ABI was independently confirmed for this proposal. Treat publication as **conditional**. Keep the C/LVGL screens, navigation, player state and capability contracts owned by Sorane; introduce only thin **versioned provider adapters** (`stock-ipc-v2.57` / `official-sdk-vN` / supported community implementations) behind an explicit feature-query interface. Source intake must verify author, licensing/redistribution rights, source/version provenance, public headers versus proprietary blobs, device/kernel ABI and build/link obligations. Official releases may cover only kernel/BSP or a limited SDK, **not** all player/UI functionality; do not infer that a Linux kernel source package gives a public `mq_player` API. Test each adapter on a reviewed firmware profile, keep known-good compatibility separately, and only then migrate.

**Interaction with the Lab:** Lab's multi-firmware registry and eventual Community Update Center may provide version intelligence, test receipts, update eligibility and local staging; Sorane remains responsible for its application UX and device-specific signed delivery. Neither project auto-installs vendor firmware, signs with someone else's key or claims a shared recovery pathway without proof.

## Confirmed design choice and preferred development cadence (2026-11-15)

- **Visual direction SELECTED:** **A — Quiet Signal** (dark-first, minimal modern, original artwork, restrained cool accent, high readability and low visual noise). Specific typography, accent, layout measurements, and gesture edge cases remain to be decided. Do not mix in Afterimage or Side B without a separate owner choice.
- **Milestone-batch cadence SELECTED:** Codex uses separate file-owned workers and one integrated runnable candidate **for each milestone**. Complete S1 screens/gestures first, independently review the S1 PR, and request **one S1 PowerShell preview/checklist**. Then after required merge/acceptance, complete S2 player/queue/music workflows and request **one S2 PowerShell preview/checklist**. Do not interrupt the owner for per-feature tests, and do not defer S1 manual preview until S2 is finished.
- **Engineering checks remain active:** lightweight CI configure/compile/link and firmware-free headless smoke during work and at final integration; the owner-delayed visual QA is **not** permission to defer fixing compile errors or falsely claim UI behavior. Keep QEMU, stock IPC and device acceptance separate and blocked until their own gates.
- **Dependency/issue safety:** [S1 milestone issue #6](https://github.com/wihlarkop/sorane/issues/6) and [S2 milestone issue #8](https://github.com/wihlarkop/sorane/issues/8) are **separate** accountable batches/PRs/Windows checkpoints; S2 depends on S1 source merge AND S1 owner manual acceptance. Each milestone may use parallel file-disjoint workers behind a stable minimal interface. Do not simultaneously write monolithic `src/ui.c`, shared player contract or CMake.
- **Current status:** PR #1 host baseline, PR #4 governance and PR #5 corrected Quiet Signal UX were all independently reviewed and **merged**. S1 implementation is explicitly authorized as #6; S2's previously approved host-only scope was moved to #8 but is **WAITING on S1 merge and owner QA**. S3+ device/firmware implementation remains unapproved.

## Concrete milestone QA checkpoints (owner revision, 2026-11-15)

| Milestone | GitHub issue | Acceptance cadence |
| --- | --- | --- |
| S1 — UI Experience | [#6](https://github.com/wihlarkop/sorane/issues/6) | One complete Windows preview **after all S1 UI/Library/A–Z features**, not after every feature |
| S2 — Music Workflows | [#8](https://github.com/wihlarkop/sorane/issues/8) | After S1 source merge + S1 owner QA, one complete Windows preview **after all S2 mock player/Queue/music-workflow features** |
| S3 — Stock/device adapter | Future issue only after owner scope and Lab prerequisites | Milestone-specific acceptance; host-only Windows preview is insufficient for stock MIPS/QEMU/device claims |

**Automated compile/link and firmware-free smoke checks continue during every milestone.** The owner performs interactive Windows QA at milestone completion, with extra runs only for issues actually found. The previous combined S1+S2 batch contract is superseded; no auto-start of S2 or S3.

## Recommended first usable MVP and what to omit

A reasonable **host-only Sorane v0.1** comprises **S1 (#6)**: Quiet Signal Now Playing/Library/categories/detail, circle-safe navigation and long-press alphabet scrub backed by a small truthful demo fixture, followed by **S2 (#8)**: a separated mock player backend, richer deterministic library, read-only Queue, progress/state behavior and extended demo metadata. **Each milestone has its own integrated Windows PowerShell manual QA checkpoint.**

The initial v0.1 is **host-only**, not a downloadable DISC firmware/update. Deliberately defer Spotify, Google Cast, AirPlay sending, extension hot-loading, cross-fork installation and general-purpose OTA/flash to independent future feasibility issues. Do not delay making the UI beautiful just because stock QEMU acceptance is separately blocked.

## Dynamic dependency and parallel plan (candidate)

```text
S0-01 (existing preview Draft PR #1) ───> S1 navigation shell ──> S1 screens
                                   |                  \──> S1 scrub gesture behavior
                                   └──> S2 player contract ──> S2 mock/catalog & queue
                                                |                    |
                             screen + model interface (merged) ──> host UX integration

S2 player contract + audited stock protocol + S3 toolchain ──> S3 MIPS/IPC device UI
S3 provider/capability seam ──> reviewed FiiO Control integration research and later exact-protocol adapter
S4 hardware+remote acceptance ──> Sorane-specific signed UI-only update path
Verified official upgrade/recovery matrix ──> owner-guided official firmware compatibility update
Future FiiO public source/SDK + license/ABI validation ──> optional replacement adapter (never unconditional)
Lab M1 accepted + Sorane real MIPS/IPC ──> S4 stock QEMU acceptance
S4 + owner hardware authorization ──> S4 physical acceptance
Physical compatibility + signing/installer review ──> S8 UI-only delivery
```

**Milestone execution:** S0 preview is merged. Run S1 (#6) with parallel file-disjoint UI subagents and one integrated S1 Draft PR/Windows manual preview after all S1 features; only after S1's required source merge and owner manual QA, run S2 (#8) with its own parallel workers, separate Draft PR and Windows manual preview. If `src/ui.c` remains monolithic, one writer owns it. S3+ is not yet authorized and requires relevant Lab/QEMU/hardware acceptance rather than assuming a Windows host preview is equivalent. No global wave barrier across truly independent tasks; the **S1→S2 edge is a real dependency**.

## Questions for owner selection

These are open decisions, **not defaults silently encoded in source**:
1. **DECIDED:** A — Quiet Signal (minimal modern, dark-first baseline). Still choose exact accent, font and whether to add a light variant later.
2. Primary library: album-first, artist-first, or dashboard with direct shortcuts?
3. Do we want the **stock-style long-press + horizontal alphabet scrub** as the v0.1 gesture (recommended), with an alternative mode to jump A–Z by touch?
4. Progress/queue controls: swipe up/down, a dedicated button, or top tab? Hardware-key behavior must be separately observed.
5. Which later extras matter first: lyrics, EQ, themes, Internet radio, AirPlay, Cast, Spotify feasibility or extensible apps?
6. Should future releases initially support only stock V2.57, or formally set multiversion compatibility as a later Lab objective (recommended)?
7. Is **FiiO Control compatibility** a required feature for the first Sorane **device release** (recommended), even though it is not part of the host-only v0.1?
8. Update preference when the stock base changes: user-guided official FiiO upgrade and Sorane reinstall as necessary (safer initial choice), versus later separately approved integration?
9. If FiiO publishes source/SDK, should the Lab/Sorane review it for an officially supported adapter before considering any new custom firmware architecture (recommended)?

**Process after owner review:** revise this draft → mark selected capabilities in ROADMAP-001 → create scoped implementation GitHub Issues (one per safely independent deliverable) with exact dependencies/write reservations → Codex produces one Draft PR per issue → ChatGPT exact-HEAD review → owner visual/device QA as needed.
