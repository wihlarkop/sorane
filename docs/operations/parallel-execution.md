# Sorane Parallel Execution Playbook

Operational companion to [AGENTS.md](../../AGENTS.md), candidate [roadmap](../ROADMAP.md) and [ROADMAP-001 #2](https://github.com/wihlarkop/sorane/issues/2). Adapted from Adevyn/AlgoNaru/Movryn/SNOWSKY DISC Lab: issue-first, dependency-aware maximum-safe parallelism, separate worktrees, one Draft PR per issue and independent ChatGPT exact-HEAD review.

**This playbook is NOT an implementation order.** Owner must select a named issue or bounded phase/wave first; unselected roadmap candidates stay **PROPOSED**.

## A. Issue creation template

```markdown
# S1-xx: outcome-oriented task title
Owner approval: date/specific scope; PROPOSED until approved
Milestone: S0/S1/...
Goal and user-visible behavior:
Preconditions (STRICT): issue numbers + verified merged commit SHAs
Optional research prerequisites: ...
File ownership / concurrency conflicts: ...
Expected source changes:
- ...
Acceptance:
- Native Windows PowerShell commands and observed UI states
- Safe CMake/CI/build evidence; actual PASS/FAIL/NOT RUN
- Screenshots if taken, circle safe area, gestures, Back/navigation, input and error states
Security and exclusions:
- No proprietary firmware or hardware writes, unsupported source claims, secrets
Parallel eligibility: independent peers / must serialize if shared paths
Handoff: one Draft PR, exact base/HEAD, prerequisite merge SHAs, manual owner QA
```

1. **Source of truth:** ROADMAP-001 #2 owns selected features and the canonical DAG. The issue owns its bounded contract; ADRs own cross-issue architecture; `docs/ROADMAP.md` is the *draft feature catalogue*, not a second execution queue.
2. **No duplicates:** check existing PRs, issues, merges and whether upstream code already covers the behavior. The original preview [PR #1](https://github.com/wihlarkop/sorane/pull/1) is merged and supplies the S0 baseline; do not duplicate it.
3. **Status:** `PROPOSED → SELECTED → READY → DRAFT_PR → REVIEWED → MERGED`; with `BLOCKED`, `PARTIAL`, `DEFERRED_OWNER_QA` as real alternatives. Labels are tracking aids, never authority or proof.
4. **Closure:** an issue closes only when it has satisfied its own approved acceptance; partially merged source is documented, not silently treated as all planned features.

## B. Preflight for any multi-agent dispatch

- Inspect remote `main`, current PR #1 (if open), repository issue/PRs, dependencies and approved owner scope; verify all strict predecessor **PRs merged** to target base. A finished branch, green CI or design document alone is not enough.
- Build a writer-reservation table and share it before spawning:

| Issue | Owner and model/effort | Exact base + merged prereqs | Worktree/branch | Reserved files | Checks and stop |
| --- | --- | --- | --- | --- | --- |
| Example S1 UI | direct worker A | latest merged S0 + approved UI shell | isolated A | `src/screens/now_playing.c` only | native build, draft PR, STOP |
| Example S2 mock | direct worker B | merged player interface | isolated B | `src/player/mock.c` only | state/host checks, draft PR, STOP |
| Example platform | root integrator | merged requirements | isolated C | CMake, shared `src/main.c` | serialized, draft PR, STOP |

These are **examples, not standing authorizations**; `src/screens/` and `src/player/` do not yet exist. Before the app is split, **`src/ui.c` has one writer**. Design-only independent analyses may happen in parallel without colliding on source or inventing separate merge authority.

- **Maximize independent READY work:** A ∥ B when independent; C after A merges if C only depends on A, even if B remains active; D after A + B if both required. No blanket wait for whole wave. Never implement a dependency early by stacking Draft PRs on unmerged feature branches.
- Respect real local CPU/RAM headroom, especially CMake's LVGL/SDL2 native builds on the owner's 16 GB Windows machine. Source-only reviews may be parallel; multiple local heavy compiles and firmware-backed Lab work are not implied.
- Parent owns global agent budget, branch/file reservations, cancellation and handoff. Optional grandchildren ONLY when harness verifies support. If no nested support, use flat direct agents. Do not claim model identity proven when runtime identity is unverified.
- Shared files (serialized): `AGENTS.md`, `docs/ROADMAP.md`, ROADMAP-001, `CMakeLists.txt`, `config/lv_conf.h`, `.github/workflows/host-preview.yml`, `src/main.c`, current `src/ui.c`, and any common player API/config schema. Isolated branches do not eliminate logical write conflicts.

## C. Codex handoff: Draft PR, then STOP

- Link the implementing GitHub issue, exact source base and HEAD SHA, verified prerequisite merges, owned files, user-facing behavior, screenshots/recordings when legitimately produced, actual commands/CI outcomes, and any unknowns.
- Keep the existing **Windows VS2022 PowerShell**, Linux native and SDL2 headless smoke paths. A test policy from other repos does not remove these builds. Compile/smoke PASS is not owner visual acceptance.
- Use real mock UI events and explicit backend boundaries, not fake live audio, fake Bluetooth or claimed hardware support. Report visual clipping, gestures, title overflow, scroll interactions and exit as owner review items.
- `--smoke` is only a headless startup check, not actual GUI behavior. Only the owner may record actual Windows UI results from their machine. **Preview exactly once per completed host-previewable milestone** (S1 then S2), not per individual feature and not once after combined S1+S2. Any additional manual run is for a real observed defect.
- Codex must not merge/mark-ready/close or auto-dispatch future issues. ChatGPT reviews exact remote HEAD; actionable defects repaired in same Draft PR; verify again before permitted merge.
- A UI-ready release needs later verified stock IPC, MIPS runtime, Lab QEMU and physical acceptance. No vendor firmware, proprietary assets, real device detection, firmware updates or flash actions in host-preview work.

## D. Milestone checkpoints and issue boundaries (owner cadence, 2026-11-15)

| Milestone | Scope boundary | When Codex hands off | Owner acceptance |
| --- | --- | --- | --- |
| **S1 — UI Experience** | [#6](https://github.com/wihlarkop/sorane/issues/6): Quiet Signal shell, Now Playing/Library UI, album/artist/track detail, letter scrub with a minimal truthful mock fixture | Integrated S1 Draft PR, exact-HEAD ChatGPT review and working Windows/Linux build/smoke; STOP | **One** S1 Windows PowerShell preview + a consolidated UI/gesture checklist after all S1 features |
| **S2 — Music Workflows** | [#8](https://github.com/wihlarkop/sorane/issues/8): player model/mock contract, richer library, read-only Queue, progress/state polish | **After #6 required source merge and S1 manual QA**, one integrated S2 Draft PR and exact-HEAD review; STOP | **One** S2 Windows PowerShell preview + a consolidated music-state/queue checklist after all S2 features |
| **S3 — Device/stock integration (not authorized)** | Future separately scoped milestones under Lab trust/runtime constraints | Only after owner scope, verified prerequisite merges, rights and trusted runtime admission | Windows preview can verify host-facing UI only; **real MIPS ABI / stock player IPC / QEMU acceptance requires separately authorized execution and evidence**, never a fabricated Windows PASS |

- Each *milestone* has one owner-facing manual QA checkpoint; feature writers continue firmware-free build, link and smoke checks without requiring the owner to repeatedly open the Windows application.
- Each milestone may contain several independent file-disjoint child agents in parallel with one accountable integrator. Do not prematurely mix S2 functionality into S1 merely to avoid a milestone handoff.
- Keep independent issue DAG scheduling where tasks truly do not depend on the preceding milestone; **S2 as currently scoped explicitly depends on S1**. Do not treat this cadence as an artificial global synchronization barrier across unrelated project areas.
- After a milestone's integrated Draft PR passes independent review, ask for its single manual preview; record outcome and merge/close only per project policy. Block the dependent milestone when acceptance is failing/NOT RUN.
- If the user already launched Codex with the **old combined #6 contract**, the parent must fetch the refreshed issue body and AGENTS.md before further work, re-scope any unmerged changes, and report overlap rather than silently treating stale tasks as approved.

## E. Design handoff before implementation

One owner-scoped **design-only** issue may ask Codex to produce **2–3 original UI concepts**, interaction diagrams, circle-safe layout geometry, navigation map and a decision table for the proposed MVP. Design agents may perform independent read-only research/concept options; one writer integrates a concise design document and/or permitted mock/reference visuals. They **must not** change `src/ui.c`, create executable features, invent UI package compatibility or declare owner design approval.

After owner selects a direction and accepts the roadmap, convert chosen features into small implementation issues with true DAG and file reservations. Then Codex implements the authorized independent READY set.

## Host extension handoff

[HOST-EXT-01 #52](https://github.com/wihlarkop/sorane/issues/52) uses base `0eaaae499a673f3806cd932f6ba680632e1c6741`. That base contains the HUX-04 merge after the owner's Windows 8/8 acceptance and the merged DE Hybrid kit at `b2a1ba900c0be8bf5e685b11a42fd63123f6d528`.

| Worktree under `build-win/host-ext` | Branch | Worker commit | Ownership |
| --- | --- | --- | --- |
| `lyrics` | `codex/host-ext-lyrics` | `54fa2f166d2f9d8934552110de30655357e72ee3` | LRC, demo fixtures and Artwork Focus/Lyrics |
| `search` | `codex/host-ext-search` | `5c53c5587db13db092f79a46415663687831f773` | Catalog projection, fixtures and Search proposal |
| `artwork` | `codex/host-ext-artwork` | `cbd13cd5c4eb56596d4ea2ad1857a098ba474709` | Artwork renderer, LVGL cache and Now Playing |
| `integration` | `codex/host-ext-52` | See the draft PR | Build, SDL fixture, docs and serialized Artwork Focus image wiring |

Three child agents ran concurrently with the parent. They inherited the session model and effort. The runtime did not report their effective identities. The integrator wired the Artwork Focus image after the Lyrics worker released that screen.

- **Lyrics** uses original in-memory LRC for Last Train, Slowly with cues at 2.0, 6.0 and 12.5 seconds. Blue Distance has no lines, Paper Satellites has a deliberately malformed fixture and A Map of Glass retains the demo fallback. The view owns at most one parsed document and copies lines into bounded buffers before display. The parser caps input at 64 KiB and 4,096 timestamps.
- **Artwork** uses one cache per view, keyed by stable track ID and fixed dimensions. Now Playing and Artwork Focus retain 38,880 and 58,800 pixel bytes respectively, plus metadata and alignment. Track changes regenerate the cover on the UI thread. Missing IDs get a generic motif. Resource failures keep the decorative artwork. CPU time and heap high-water marks were not profiled.
- **Search** projects 26 items into a 64-item caller-owned catalog without heap allocation. The [360 x 360 design and interaction contract](../design/search/README.md) was approved at `1c3a8ea08d2e47b582d5fea769240e98a8526f89`. The approved Search UI continues in the same draft.

### Host verification

Windows MSVC Release build, SDL dummy smoke and CTest (10/10) passed. The native Windows SDL fixture passed using scripted events through the Windows SDL backend and saved 33 frames at 360 x 360. The fixture covers the Home carousel, right-edge Back, hold A-Z, Queue, Collections, opening Artwork Focus, vertical swipes, keyboard Up/Down, lyric timing, pause/seek and fallback states. Frame inspection caught a metadata overlap in Lyrics, which was fixed by placing the metadata above the synchronized lines. The Search proposal was rendered separately. See the draft PR for the exact-HEAD hosted checks. No device verification was part of this batch.

### Consolidated Windows acceptance

After independent review of the exact draft HEAD, run from that checkout in PowerShell.

```powershell
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64
cmake --build build-win --config Release --parallel 2
ctest --test-dir build-win -C Release --output-on-failure
& .\build-win\Release\sorane-preview.exe
```

Check warm artwork in Now Playing and Artwork Focus across track changes. In Library Tracks, choose Last Train, Slowly, seek to a known timestamp and swipe up on the artwork. Check timestamp changes while playing, pausing, seeking and reopening Lyrics. Try Blue Distance (Mira Sol), Paper Satellites and A Map of Glass for the empty, invalid and existing demo treatments. Check keyboard Up/Down, right-edge Back, Home wrap, Library hold A-Z, Queue, Collections and exit. Review the Search SVG at the same checkpoint. Owner manual acceptance for #52 is **NOT RUN**.

### Search UI continuation

The owner approved the Library launcher, Results and No Matches at `1c3a8ea08d2e47b582d5fea769240e98a8526f89`. The integrator implemented the Library changes in `build-win/host-ext/search-ui` on `codex/host-ext-search-ui` and applied worker commit `a0caa913de99e927a0ea004e3db8c5ccfbf8dbe3` to the integration branch. Shared input, theme, build, and validation lived in the integration worktree. No subagent was dispatched because the runtime did not expose the requested Luna model.

Windows default Release, SDL dummy smoke, and CTest (10/10) passed. The native Windows SDL fixture exercised the approved launcher and query, empty query and no results, duplicate track selection by keyboard and stable ID, wheel and drag scrolling, album detail and playback return, Escape and right-edge Back, and Library scroll/category restoration. It also covered UTF-8 insertion, malformed sequences, the 128-byte limit, and code-point Backspace. Ctrl+V used the dummy driver's in-process clipboard. Composition cancellation was exercised using scripted SDL editing events. OS IME candidate behavior and accessibility bridges were not tested. The three approved states were captured and inspected at 360 x 360. The PR records exact-HEAD hosted checks and reduced-motion results.

Owner Windows acceptance remains **NOT RUN**. The consolidated Search, Lyrics and Artwork acceptance is reserved for after independent review of the updated HEAD.
