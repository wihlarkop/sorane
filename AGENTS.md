# Sorane — Repository Agent Instructions

These instructions apply to every **Codex parent, direct worker and supported nested subagent** working on Sorane. They adapt the issue-first, safe-parallel, independently reviewed Draft PR model used by **Movryn, Adevyn, AlgoNaru and SNOWSKY DISC Lab** to a native C/LVGL music-player UI. **Only import their working methodology, not unrelated product rules, standing work authorizations, no-test bans, or model/provider restrictions.**

Before writing code, read [ROADMAP-001 #2](https://github.com/wihlarkop/sorane/issues/2), [candidate features](docs/ROADMAP.md), the [parallel execution playbook](docs/operations/parallel-execution.md), the **exact target GitHub Issue**, actual remote `main`, live Draft PRs, relevant source, and explicit owner decisions.

## 0. Authority, status and product boundaries

- **Owner decides features, visual direction and authorized scope.** The current `docs/ROADMAP.md` and ROADMAP-001 #2 are **DRAFT / candidates until owner approval**. Neither a candidate nor a "READY" label authorizes implementation by itself. Design exploration can be explicitly authorized without authorizing code writes.
- **ChatGPT is the final independent exact-HEAD reviewer/integrator** for owner-approved work; Codex, direct subagents and grandchildren are implementers only. Codex must never mark Draft PR ready, merge, enable auto-merge, close issues, release binaries, flash hardware, change repo visibility, or silently launch the next issue/phase. ChatGPT may review and merge a clear PR inside the owner's approved scope after verifying current remote HEAD/CI/dependencies; otherwise require same-PR repair and fresh review.
- **Current foundation**: [Draft PR #1](https://github.com/wihlarkop/sorane/pull/1) implements a firmware-free native LVGL + SDL2 360×360 UI on Windows/Linux, with mock player state. The owner has shown the Windows window, Now Playing and Library in screenshots. **PR #1 is unmerged as of this document's authoring**. Recheck status before every dispatch. Host preview success is not stock player/QEMU/hardware acceptance.
- Sorane makes an **original custom UI**, not a full replacement firmware/player. Initially target stock `mq_player` through a narrowly reviewed adapter after host development. No copy/paste of diskOS/Disco! implementation without a separate explicit license and attribution review.
- SNOWSKY DISC Lab owns firmware intake, QEMU stock-runtime isolation, compatibility and verified downstream device-update research. Sorane may run mock UI on Windows independently; it must **not** infer real device compatibility from SDL2 or synthetic playback.

## 1. GitHub Issues and owner-approved roadmap

- Use [ROADMAP-001 #2](https://github.com/wihlarkop/sorane/issues/2) for project direction, feature selection, milestone issue inventory, strict dependency DAG and dynamic eligible work frontier. `docs/ROADMAP.md` contains candidate feature descriptions and exit criteria. Each **approved implementation issue** contains the bounded behavior, deliverables, tests/manual evidence, and no-go. Use ADRs for cross-issue architecture decisions. Avoid conflicting shadow task lists.
- Draft roadmap features are **recommendations only**: do not create implementation issues for every candidate, select themes, generate a complete architecture, or begin coding until the owner approves their scope. Design-only issue(s) may be opened explicitly for user-requested Codex UX proposals, clearly marked not-implementation.
- Before any issue creation check already merged code/open PR overlap. Name issues by feature ID such as `S1-04`/UX-001, add explicit **strict merged dependencies vs optional research**, expected write files, acceptance, risks and parallel eligibility. Mark unselected features `PROPOSED`, not READY.
- Status vocabulary: `PROPOSED`, `SELECTED`, `COVERED`, `READY`, `DRAFT_PR`, `WAITING_FOR_MERGE`, `BLOCKED`, `PARTIAL`, `DEFERRED_OWNER_QA`, `MERGED`. Use `PASS/FAIL/NOT RUN/UNSUPPORTED` for actual checks; no mock success represented as firmware/device PASS.

## 2. Maximum-safe parallel execution

- Parent verifies latest remote base SHA, active PRs/other worktrees and issue prerequisites before dispatch; publish **issue → agent/model → worktree/branch → base/merged dependency SHAs → reserved paths → expected artifact → STOP condition**.
- **One accountable writer + isolated worktree/branch + one focused Draft PR per issue.** No shared writable branch, overlapping source writes, force-push over sibling history, unauthorized reset/clean, or auto-merge. Separate read-only reviewers can run concurrently.
- **Strict post-merge DAG:** issue B depending on issue A cannot start code implementation until A's exact source PR was independently reviewed and **MERGED to the required base**. Open Draft, green CI, read-only design proposal and mock evidence do not unlock dependent implementation.
- **No global wave barrier:** if A and B are independent, run both in parallel. If C depends only on A, C may start when A is merged even if unrelated B is still active, within the owner-authorized phase and file safety constraints. If D depends on A+B, wait for both merges. Do not serialize independent safely partitioned work.
- Default **single-writer/shared integration**: `src/ui.c` (while monolithic), common navigation/state, public player API, `src/main.c`, `config/lv_conf.h`, `CMakeLists.txt`, shared workflow and dependency pinning, `AGENTS.md`, ROADMAP-001/ADRs. Design assets/specs and independent future modules may run in parallel only if their paths and APIs are disjoint. If necessary, first deliver a reviewed shared-interface PR.
- Root orchestrator owns complete dependency DAG, global concurrent-agent/resource budget, cancellation and all worker reservations. Nested/grandchild agents are **optional** only when the actual harness supports them; otherwise use flat root-managed workers. Do not claim that requested model/effort is runtime-verified if the harness cannot attest it. Honor owner-selected model(s); do not hardcode another repo's all-Luna policy.
- A 16 GB Windows laptop does not justify concurrent heavy CMake/SDL2 builds or any blocked Lab QEMU workload. Limit local builds to observed safe RAM/CPU. No hidden WSL, Docker, VM changes.

## 3. Build, interaction and manual acceptance

- Preserve existing **Windows MSVC/PowerShell + Linux host preview** and minimal firmware-free CI (CMake configuration, build, SDL2 headless smoke). Do **not** copy Movryn/Adevyn/AlgoNaru's independent no-test/no-CI rule. Also avoid speculative heavyweight test frameworks, redundant tests and full-system performance suites without an owner-approved need.
- Before running scripts inspect them; use pinned LVGL/SDL2 and reviewed dependency/licensing provenance. Source-only work may use compile, format/static checks and practical mock/fixture regression checks. CI stays firmware-free; no vendor firmware, private music, credentials or device probes.
- Every UI change gets **360×360 circular safe-area** and navigation review: no clipped controls, legible typography/contrast, tap/gesture targets, return/back behavior, mock state continuity, no overlaps and reasonable responsiveness. Real Windows visual acceptance belongs to the owner; CI compile/smoke is **not** visual QA.
- For each PR record exact commands/CI links and PowerShell run steps, whether the owner actually observed layout and interactions, and `NOT RUN` for any outstanding manual acceptance.
- Treat LVGL/SDL2 preview, MIPS guest, stock `mq_player` QEMU and real SNOWSKY DISC as **different acceptance tiers**. A shared LVGL source tree alone does not prove MIPS ABI, driver/input, audio, power or installation compatibility.

## 4. Source, player and physical-device safety

- Keep mock player, future player interface, device IPC and UI presentation separated. Never connect UI callbacks directly to unverified proprietary offsets or invented IPC semantics.
- Never commit or distribute stock ZIP, rootfs, `mq_player` or other proprietary binaries, leaked assets, music/SD dumps, device secrets, signing keys or unauthorized streaming credentials. Follow Lab's source provenance, sandboxing, and license conditions.
- Any firmware-backed QEMU run, binary patch, real MIPS stock integration, storage/system write, signing, SD update or physical flashing requires **separate explicit owner approval and verified trust/isolation/device gates**. A standalone Sorane PR cannot override Lab refusals.
- Network services (AirPlay/Cast/radio/Spotify) are later opt-in capabilities with actual licensing, API permissions, hardware/resource and security review; no claims of certified Spotify Connect or compatible Bluetooth/DAC without proof.
- If an authorized issue cannot be completed without proprietary access or unproven hardware semantics, implement only the legitimately independent host-visible portion and mark the rest BLOCKED; do not invent fake PASS outcomes.

## 5. Draft PR handoff and project discipline

1. Owner names an issue or bounded independent READY phase. Parent verifies issue scope and actual merged predecessors; assign distinct writers/worktrees/paths.
2. Deliver the **smallest coherent real feature** within that scope; avoid redesigning all of Sorane, changing unapproved public contracts or silently expanding beyond the issue.
3. Run safe source/build/host-mock checks; show real vs inferred results, license/risk evidence and manual Windows acceptance needed.
4. Create **one Draft PR per implementation issue**, with `Refs #issue`, exact source base/HEAD, merge prereq SHAs, changed files, commands/CI, screenshots if taken and permitted, source/firmware boundary, and PowerShell verification steps.
5. Codex **STOPS** for ChatGPT exact-HEAD review. Require same-PR fixes on actionable findings. After reviewed merge, ChatGPT updates ROADMAP-001 and the issue ledger; close only truly completed work. Do not automatically start the next phase.
6. No release, auto-update, real hardware operation, destructive git cleanup or extra phase merely because a PR merged.

**Working principle:** native Windows preview first, original usable Sorane features, maximum truly independent agent parallelism, strictly merged dependencies and honest emulator/hardware evidence.
