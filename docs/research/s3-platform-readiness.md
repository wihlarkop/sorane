# S3 Platform and IPC Readiness

**Status:** source-only research for [S3-PREP-001 #15](https://github.com/wihlarkop/sorane/issues/15). This note is not implementation approval.

**Research baseline:** Sorane `main` at `856d97918128e38d87f5365d876ce3cf0e109851` (merged S2). **Proposed PR base:** that same `main` commit. **Implementation state:** no S3 production source changed. **Research date:** 2026-11-15.

## Executive summary

Sorane now has a useful backend-neutral player seam and an SDL/LVGL host port. Public product and SoC sources identify the SNOWSKY DISC with the Ingenic X2000 family, but they do not identify the installed firmware's exact ABI, toolchain, libc, sysroot, display driver, or input-device protocol. No first-party `mq_player` IPC contract was found in Sorane's S2 API. Those details must be established from authorized, revision-specific evidence before a target adapter or stock-player bridge is implemented.

| Area | Finding | Status |
| --- | --- | --- |
| Product/SoC family | FiiO identifies DISC as X2000; Ingenic describes X2000 as three MIPS ISA cores. | **VERIFIED** |
| Firmware build contract | Exact ISA revision, endianness, ABI/calling convention, libc, loader, toolchain and sysroot used by DISC firmware. | **UNKNOWN** |
| LVGL platform | S2 uses LVGL 9.2.2 with the SDL host display/input/event loop. LVGL offers generic display and input seams. | **VERIFIED** for host/generic APIs; **UNKNOWN** for DISC bindings |
| Stock player IPC | No protocol or operation mapping is defined in Sorane's player interface. | **UNKNOWN**; stock observation is **BLOCKED** by Lab gates |
| Target resource/lifecycle budget | No measured Sorane target heap, stack, frame-buffer, CPU, timing or lifecycle budget was found. | **UNKNOWN** |
| Firmware/QEMU/hardware access | This issue authorizes research only; Lab reports stock-runtime work remains gated. | **BLOCKED** pending separate Lab and owner authorization |

“Verified” here means supported by the cited source at its stated scope. It does not mean device execution, ABI compatibility, or hardware acceptance.

## Research scope and evidence method

Reviewed the current `AGENTS.md`, [candidate roadmap](../ROADMAP.md), [parallel-execution playbook](../operations/parallel-execution.md), [ROADMAP-001 #2](https://github.com/wihlarkop/sorane/issues/2), [S3-PREP-001 #15](https://github.com/wihlarkop/sorane/issues/15), and the S2 player API and host integration at the baseline SHA. Public product/manufacturer and upstream technical documentation were used for external claims. Lab issue statuses below were refreshed on 2026-11-15. No firmware was downloaded or extracted; no QEMU, target runtime, or hardware was accessed; no build or test was run.

Status definitions:

- **VERIFIED** — directly supported by the cited source, limited to that source's scope.
- **UNKNOWN** — evidence was not found or is insufficient to establish the claim.
- **BLOCKED** — verification or implementation requires an unmet external gate or separate authorization.
- **PROPOSED** — a future design or measurable acceptance suggestion, not an existing behavior or owner-approved threshold.

## S3-A — MIPS target, toolchain and ABI

### Findings

| Finding | Status | Evidence and limits |
| --- | --- | --- |
| FiiO's DISC product page identifies the platform as an X2000 dual-core chip with a custom Linux-based OS. | **VERIFIED** | [FiiO DISC product page](https://www.fiio.com/DISC). Product-level description only; it does not specify the binary ABI or SDK. |
| Ingenic describes X2000 as three MIPS ISA cores: two XBurst2 cores and one XBurst0 core. | **VERIFIED** | [Ingenic X2000 specifications](https://www.ingenic.com.cn/products-detail/id-15.html), CPU section. This is SoC capability, not proof which core or execution ABI runs the DISC user process. |
| Exact DISC board revision/stepping and the firmware's selected CPU ISA level are known. | **UNKNOWN** | Neither cited product page identifies the deployed firmware build tuple. |
| Endianness, ELF class/flags, `o32`/`n32`/other ABI, integer and floating-point calling convention, FPU mode, NaN encoding, libc, dynamic loader, compiler/binutils versions, and sysroot are known. | **UNKNOWN** | No target binary, SDK/sysroot, or authoritative DISC build manifest was inspected. |
| The README's proposed “MIPS32r2 FP64/NaN2008” describes the firmware ABI. | **UNKNOWN** | The [repository README at the baseline](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/README.md) is not a firmware build record; do not turn its proposal into compiler flags without corroboration. The official X2000 product specification establishes MIPS ISA cores, but not these ABI details. |
| A reproducible Sorane target cross-build currently exists. | **UNKNOWN** (source inspection: absent) | Baseline [CMakeLists.txt](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/CMakeLists.txt) configures the native host preview; no target toolchain file or target sysroot was found. No cross-build was attempted. |

The official [GCC MIPS options reference](https://gcc.gnu.org/onlinedocs/gcc-14.3.0/gcc/MIPS-Options.html) treats ISA selection (`-march`), ABI (`-mabi`), and endianness (`-EB`/`-EL`) as distinct controls. CMake's [toolchain manual](https://cmake.org/cmake/help/latest/manual/cmake-toolchains.7.html) and [`CMAKE_SYSROOT`](https://cmake.org/cmake/help/latest/variable/CMAKE_SYSROOT.html) document cross-compiler and target-root configuration. These references explain what a future reproducible build must record; they do not identify the DISC values.

### Required evidence before target build work

Obtain an owner-authorized, revision-specific toolchain contract from a legitimate source: compiler and binutils identity/version/hash, target triple, ABI and ISA flags, endianness, FPU/calling convention, libc and loader, sysroot identity/hash, and the exact headers/libraries needed by LVGL and the platform. Confirm compatibility against the target runtime through Lab's permitted evidence path. Do not infer it from chip marketing, a generic Ingenic package name, or the README proposal.

## S3-B — LVGL display, input and event-loop architecture

### Findings

| Finding | Status | Evidence and limits |
| --- | --- | --- |
| S2 initializes LVGL, uses SDL ticks, creates a 360×360 LVGL SDL window, registers a mouse input device, runs the LVGL timer handler, and sleeps briefly in the host loop. | **VERIFIED** | Baseline [`src/main.c`](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/src/main.c), [`CMakeLists.txt`](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/CMakeLists.txt), and [`config/lv_conf.h`](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/config/lv_conf.h). Host-only. |
| S2 pins LVGL 9.2.2 and enables its SDL driver; the upstream SDL window driver owns SDL setup, event polling and close/deinitialization behavior for that port. | **VERIFIED** | Pin in baseline CMake and [LVGL SDL window source at the pinned revision](https://github.com/lvgl/lvgl/blob/7f07a129e8d77f4984fff8e623fd5be18ff42e74/src/drivers/sdl/lv_sdl_window.c). Preserve one clear owner for each lifecycle action in any future host refactor. |
| LVGL 9.2 exposes generic display flush and input-device read interfaces. | **VERIFIED** | [LVGL 9.2 display porting](https://lvgl.io/docs/9.2/porting/display.html) and [input porting](https://lvgl.io/docs/9.2/porting/indev.html). API availability does not establish the DISC driver or controller behavior. |
| LVGL needs a monotonic elapsed-time source or a regularly advanced tick. | **VERIFIED** | [LVGL 9.2 tick interface](https://lvgl.io/docs/9.2/porting/tick.html). The target clock source and scheduling guarantees remain unknown. |
| DISC display controller, actual resolution/rotation, pixel format/stride, touch controller, coordinate calibration, device event source, OS event loop and LVGL driver are known. | **UNKNOWN** | Product pages confirm a round touchscreen, not its low-level driver contract. No device files or physical probes were accessed. |
| A Sorane-owned platform abstraction/lifecycle module exists in S2. | **UNKNOWN** (source inspection: absent) | `main.c` directly composes SDL, LVGL and the mock. The S2 source has no target display/input adapter or `sorane_ui_deinit()` API. |

### Proposed module boundary (not implemented)

After the owner approves a target/runtime contract, keep UI and player presentation independent from device-specific APIs:

```text
src/main.c                 composition root; ordered init/unwind
src/platform/platform.h    Sorane lifecycle and platform capability contract
src/platform/host_sdl.c    existing SDL clock/window/mouse integration
src/platform/display_lvgl.c LVGL display registration, buffers and flush
src/platform/input_lvgl.c  physical input conversion into LVGL indev events
src/platform/device_*.c    later, only for verified OS/device interfaces
src/ui.c / src/screens/*   display/input-system agnostic UI
src/player.h               backend-neutral playback operations
src/player_stock.c         later adapter; never called from display code
```

The names are illustrative. One accountable integration owner should freeze public platform/player headers before parallel implementation. The display owner alone controls LVGL display buffers/flush and the input owner alone controls controller-to-LVGL event mapping. `main.c`, `CMakeLists.txt`, `config/lv_conf.h`, and shared public headers remain serialized parent-owned paths unless a dedicated contract issue assigns one writer.

## S3-C — Stock `mq_player` IPC and capability mapping

### Findings

| Sorane operation/data | S2 contract state | Stock mapping status |
| --- | --- | --- |
| Snapshot identity, metadata, playback state, duration, position, queue and revision | Present as UI-facing snapshot fields in `src/player.h` | **UNKNOWN**: no stock message/schema/units/consistency guarantee found |
| Play/pause, previous/next, track selection | UI-facing backend operations exist | **UNKNOWN**: no command, transport, acknowledgement or error semantics established |
| Progress, seek and volume | S2 exposes mock-side progress and capability-gated operations | **UNKNOWN**: stock units, ranges, timing and volume scale not established |
| Read-only queue | S2 models read-only queue access | **UNKNOWN**: no stock queue read operation or ordering/ownership semantics established |
| Capability bits | Current contract is backend-neutral | **UNKNOWN**: no evidence that stock supports any specific operation/capability through an external interface |

The baseline [`src/player.h`](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/src/player.h) explicitly keeps IPC out of the S2 interface. [`src/player.c`](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/src/player.c) dispatches through backend operations, and [`src/player_mock.c`](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/src/player_mock.c) is deterministic mock behavior, not protocol evidence.

**IPC verification is BLOCKED** until the Lab has an authorized, identified stock runtime and first-party evidence. Lab [M1-02 #46](https://github.com/wihlarkop/snowsky-disc-lab/issues/46) currently refuses the V2.57 ancillary set because `manifest_self_reference_unverifiable`; [M1-03 #47](https://github.com/wihlarkop/snowsky-disc-lab/issues/47) has not performed gated extraction; [M1-04 #48](https://github.com/wihlarkop/snowsky-disc-lab/issues/48) blocks stock `mq_ui`/`mq_player` runtime/QEMU work pending prerequisites and authorization. Their current status is not evidence of a protocol.

Before an adapter issue can be marked ready, require a revision-specific, legitimately obtained source or trace and a mapping table for every operation: endpoint/transport, request and response schema, IDs, units/ranges, acknowledgement/timeout semantics, errors/disconnect/reconnect, queue ownership, and lifetime. A capability may be advertised only after its operation is supported and failure behavior is defined. Unknown operations must stay unsupported. No guessed queue names, offsets, command values, structures, or private IPC.

## S3-D — Resource, lifecycle, errors and Lab gates

### Source findings

| Finding | Status | Evidence and limits |
| --- | --- | --- |
| Mock player allocates one context with `calloc` and frees it during backend destruction. | **VERIFIED** | Baseline [`src/player_mock.c`](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/src/player_mock.c) and [`src/player.c`](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/src/player.c). Static catalog data is not a device allocation profile. |
| UI creates LVGL objects/groups/timer and has no explicit UI deinit function in the reviewed S2 source. | **VERIFIED** | Baseline [`src/ui.c`](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/src/ui.c). Host shutdown depends on LVGL/SDL teardown; target shutdown behavior is not demonstrated. |
| Host `lv_conf.h` selects CLIB allocation, 32-bit LVGL color and SDL support; project config does not set a target heap, framebuffer, stack or thread budget. | **VERIFIED** | Baseline [`config/lv_conf.h`](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/config/lv_conf.h) and CMake. The host 32-bit color setting does not define a target buffer format. |
| Player operation results are not consistently surfaced as user-visible error/reconnect states; UI callbacks ignore some backend results. | **VERIFIED** | Baseline `src/ui.c` and `src/player.h`/`src/player.c` source review. This is an implementation observation, not a claim that stock IPC errors have been tested. |
| DISC peak/steady heap, stack, CPU, framebuffer/transient buffers, event latency, startup time, and teardown budget are known. | **UNKNOWN** | No target profile or approved numeric budget was found; no measurement was run. |

### Current Lab prerequisites (refreshed 2026-11-15)

| Lab issue | Current status relevant to Sorane | Consequence |
| --- | --- | --- |
| [M1-01 #45](https://github.com/wihlarkop/snowsky-disc-lab/issues/45) | Partial firmware-free reproducibility foundation; target/runtime identity and stock integration evidence remain incomplete. | Does not establish Sorane ABI or runtime acceptance. |
| [M1-02 #46](https://github.com/wihlarkop/snowsky-disc-lab/issues/46) | **BLOCKED**: V2.57 ancillary set rejected with `manifest_self_reference_unverifiable`; no renewed ZIP/extraction authority. Research-only [PR #41](https://github.com/wihlarkop/snowsky-disc-lab/pull/41) remains open and does not change the gate. | Do not download, extract or execute firmware. |
| [M1-03 #47](https://github.com/wihlarkop/snowsky-disc-lab/issues/47) | Actual extraction not performed; depends on cleared intake, trusted runner and separate authorization. | No stock rootfs or binaries available for this research. |
| [M1-04 #48](https://github.com/wihlarkop/snowsky-disc-lab/issues/48) | Stock `mq_ui`/`mq_player` QEMU remains **BLOCKED** by prerequisites and authorization. | No stock IPC observation or runtime claims. |
| [M1-07 #51](https://github.com/wihlarkop/snowsky-disc-lab/issues/51) | Trusted runtime is unverified; Windows/WSL QEMU acceptance is NOT RUN. Issue records an earlier low-memory diagnostic and preserves its 8-GiB available-memory guard. | Historical memory measurements are not a current host reading or a Sorane target budget. |

### Proposed measurable acceptance (all **PROPOSED**, not measured or approved)

Before target acceptance, the owner/Lab should approve the hardware/runtime profile and numeric budgets. Record build identity, measurement method, workload and raw results for each run.

1. **Build and ABI:** from a clean checkout, record compiler/binutils versions and hashes, target triple, all ABI/ISA flags, sysroot ID/hash, and dependency provenance. Produce a target ELF and inspect its class, data encoding, machine/ABI flags, interpreter and dynamic dependencies; compare each against authoritative target evidence. No host headers or libraries may enter the target link.
2. **Display and input:** record panel dimensions, rotation, stride, pixel format, buffers and bytes per buffer. Render test patterns at corners, center and circular safe-area edge; verify flush completion for every frame. Calibrate the full physical input range into LVGL coordinates and verify corner/center touches, press/move/release/cancel and clean input teardown. Require observed device results, not SDL-only behavior.
3. **Player mapping:** for each supported `sorane_player_ops` operation and capability, capture the versioned request/response evidence, units, timeout and failure outcomes. Exercise unavailable capabilities, malformed responses, timeout, disconnect and reconnect. Unsupported behavior must return a defined failure and must not be advertised as available.
4. **Lifecycle and errors:** exercise cold start, each init failure, stop during playback/UI interaction, repeated start/stop (candidate: 100 cycles), player disconnect and recovery. Verify no leaked Sorane-owned process/thread/file descriptor/queue/timer and that each failure has a bounded, actionable UI/log result. Record stop-to-exit timing; establish its pass threshold with the approved runtime profile.
5. **Resources and responsiveness:** measure peak and steady heap, allocator failures/fragmentation, per-thread stack high-water, frame and transient buffer bytes, CPU by process/core, first-frame latency and input-to-visible-response latency under named idle, navigation, artwork and playback workloads. Compare to explicit owner-approved RAM/CPU/latency budgets with an agreed safety margin. **No numeric device budget is asserted here.**
6. **Startup and frame timing:** report cold-start-to-UI-ready and UI-ready-to-first-complete-frame for 30 cold starts, including median/p95/max and build identity. Candidate starting targets for owner review: UI-ready p95 ≤5 s and first complete frame ≤1 s after UI-ready. For a defined navigation workload, report frame-time p95; ≤50 ms (20 FPS) is a candidate target only if compatible with the actual panel refresh and approved power budget. These are not current measurements or accepted device limits.
7. **Later Lab QEMU gate:** only after Lab M1-01/02/03/04/07 and trusted-runner gates are cleared and the owner separately authorizes it, record exact firmware/rootfs identity and hash, QEMU/tool versions and isolation configuration, launch command, process tree, display/input path, player process identity, timestamped IPC evidence, resource profile, exit status and cleanup. Acceptance requires repeatable launch of the approved exact artifacts, demonstrated UI frame/input and only evidence-backed stock player operations, successful stop/reap with no leaked guest resources, and a Lab-reviewed evidence bundle. QEMU operation or its thresholds are not authorized by this document; Lab policy controls the run.
8. **Evidence tier:** native Windows/Linux host preview and mock checks remain useful for generic logic. They cannot satisfy MIPS ABI, target display/input, stock IPC, QEMU or real-device acceptance.

## Proposed dependency-aware S3 implementation plan

This is a plan for later owner-scoped issues, not authorization to create those issues or begin implementation. Preserve strict merged dependencies; a Draft PR or green host CI does not unlock a dependent device task.

```text
S3-PREP-001 #15 (this research, reviewed and merged)
                  │
                  ▼
Owner selects target/runtime scope + approves ABI/platform ADR and evidence sources
                  │
       ┌──────────┼───────────────┐
       ▼          ▼               ▼
S3-A toolchain   S3-B generic     S3-D lifecycle/resource
and target build platform seam    measurement harness
       └──────────┬───────────────┘
                  ▼
        verified target integration candidate
                  │
Lab #45/#46/#47 gates cleared and authorized runtime available
                  │
                  ▼
     Lab #48 stock observation + authoritative IPC contract
                  │
                  ▼
     Owner-approved S3-C stock adapter/capability mapping
                  │
                  ▼
   separately reviewed QEMU and, later, physical acceptance
```

Ordering details:

- **Owner contract gate first:** select the actual target process/OS, ABI and lawful SDK/sysroot source; decide whether the immediate deliverable is host architecture work, a target cross-build, or a target runtime. Capture decisions in one ADR before public header changes.
- **S3-A:** after that gate, own compiler/sysroot/toolchain configuration and reproducible target build. It blocks target linking in B/D/C. Use only authorized SDK/toolchain material; do not use an unverified firmware dump as a substitute.
- **S3-B:** freeze the platform API with the parent, then own display/input/event adapters. Its generic contract can be developed independently of stock IPC; hardware bindings and target acceptance require S3-A plus verified, authorized driver/OS interfaces.
- **S3-D:** own lifecycle/error/resource instrumentation and acceptance evidence, with separate paths from B's adapter. Host-only harness preparation can run after the lifecycle contract is agreed; target measurements depend on S3-A and the selected platform adapter in B.
- **S3-C:** strictly waits for Lab #45/#46/#47 gates to clear, #48 to produce first-party stock-process/IPC evidence, the ABI/platform contract to be accepted, and separate owner authorization. Only then map verified operations into the existing backend-neutral `sorane_player_ops` seam. Keep unknown operations unsupported.
- Keep QEMU and physical checks as separate Lab/owner-approved acceptance stages after code review; they are not implied by this prep or by target compilation.

## Proposed parallel writer ownership

One accountable parent/integrator owns the dependency DAG, shared API decisions, integration, and Draft PR. Workers use separate worktrees/branches from the reviewed base. Do not assign overlapping writers to the monolithic UI, public player API, entry point, build configuration or shared workflow.

| Future workstream | Requested ownership boundary | Serialized/shared paths reserved to parent | Dependency and stop condition |
| --- | --- | --- | --- |
| S3-A MIPS build | `cmake/toolchains/*`, target dependency manifests, target-specific build notes | `CMakeLists.txt`, shared workflow, `config/lv_conf.h`, public API | Stops if ABI/sysroot provenance is unverified; no guessed flags. |
| S3-B platform | `src/platform/display_*`, `src/platform/input_*`, platform-private sources | platform public header until frozen; `src/main.c`; UI; common CMake | Stops before any unverified hardware API or proprietary driver. |
| S3-C stock IPC | `src/player_stock.c`, `src/ipc/*`, protocol-specific fixtures/docs | `src/player.h`, shared capability enums, UI and build integration | Stops until Lab gates, first-party IPC evidence and owner authorization clear. |
| S3-D lifecycle/resources | `tools/profile/*`, `docs/performance/*`, platform-independent instrumentation module if separately scoped | `src/main.c`, shared platform lifecycle header, build workflow | No target measurements until a trusted, authorized target runner exists. |
| Parent integration | shared public headers, `src/main.c`, CMake/workflows, cross-workstream API, final assembly | — | Single writer for shared paths; integrate only reviewed worker outputs. |

The exact S3 issue set and paths must be rechecked against merged code and live PR/worktree state before dispatch. This table does not reserve future files or authorize their creation now.

## Future implementation prompt (do not execute from this research PR)

```text
Implement only the owner-approved S3 issue against the latest verified Sorane main.
First read current AGENTS.md, the exact implementation issue, ADR, Lab gate statuses,
and the approved target ABI/toolchain/platform evidence. Use one accountable integrator
and independent worktrees with file-disjoint owners. Keep shared public headers,
src/main.c, CMakeLists.txt, lv_conf.h and shared workflows single-writer until their
contracts are frozen. Do not infer target flags or IPC behavior. Do not access, download,
extract, execute, or distribute vendor firmware; do not run stock QEMU or access hardware
unless the separate Lab gates and explicit owner authorization for that exact action are
already satisfied. Preserve Windows/Linux host preview and firmware-free smoke. Measure
only the acceptance criteria approved by the issue, report UNKNOWN/BLOCKED honestly, create
one focused Draft PR linked to that issue, and stop for independent exact-HEAD review.
Do not merge or start another issue automatically.
```

## Research execution provenance

Live GitHub verification found `main` still at `856d97918128e38d87f5365d876ce3cf0e109851`, issue #15 open, and existing [PR #14](https://github.com/wihlarkop/sorane/pull/14) still Draft/open on older base `c7e27fed2cbbd21bf2ee7c15b46028cc63b53906`; its only changed path is `docs/research/disc-v257-feature-inventory-20261115.md`, so it does not overlap this note. The parent is the sole writer/integrator on `research/s3-prep-001`; the four workers were read-only, all based on the exact S2 merge SHA. Requested worker model/effort followed Sorane's Luna policy; effective runtime identity and effort were **UNVERIFIED** by the available harness.

| Track | Requested worker/effort | Isolated branch/worktree | Reserved paths and expected output |
| --- | --- | --- | --- |
| S3-A MIPS/toolchain | `s3a_mips_toolchain`, Luna High | `research/s3prep-a`, `build-win/s3prep-worktrees/s3-a` | Read-only repo/upstream research; findings on target ISA/ABI/toolchain evidence and unknowns. No source writes. |
| S3-B LVGL platform | `s3b_lvgl_platform`, Luna Medium | `research/s3prep-b`, `build-win/s3prep-worktrees/s3-b` | Read-only host LVGL/SDL source and upstream API research; platform/event-loop boundary and unknowns. No source writes. |
| S3-C stock IPC | `s3c_stock_ipc`, Luna High | `research/s3prep-c`, `build-win/s3prep-worktrees/s3-c` | Read-only S2 API and authorized Lab-status research; operation/capability readiness matrix. No source writes or stock runtime access. |
| S3-D resources/Lab | `s3d_resource_lab_gates`, Luna Medium | `research/s3prep-d`, `build-win/s3prep-worktrees/s3-d` | Read-only S2 lifecycle/resource and live Lab gate audit; measured-budget unknowns and proposed criteria. No source writes or probes. |
| Parent integration | Owner-selected model/effort; runtime identity not asserted | `research/s3-prep-001`, `build-win/s3prep-worktrees/integrator` | Sole write reservation: `docs/research/s3-platform-readiness.md`; integrate findings and prepare one Draft PR. |

Workers did not edit repository files. No firmware access, build, test, QEMU, device probe or implementation occurred.

## Sources

- Sorane [AGENTS.md](../../AGENTS.md), [roadmap](../ROADMAP.md), [parallel-execution playbook](../operations/parallel-execution.md), [ROADMAP-001 #2](https://github.com/wihlarkop/sorane/issues/2), and [S3-PREP-001 #15](https://github.com/wihlarkop/sorane/issues/15).
- Sorane S2 source pinned to [`856d97918128e38d87f5365d876ce3cf0e109851`](https://github.com/wihlarkop/sorane/tree/856d97918128e38d87f5365d876ce3cf0e109851): [CMakeLists.txt](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/CMakeLists.txt), [main.c](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/src/main.c), [ui.c](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/src/ui.c), [player.h](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/src/player.h), [player.c](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/src/player.c), [player_mock.c](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/src/player_mock.c), [LVGL config](https://github.com/wihlarkop/sorane/blob/856d97918128e38d87f5365d876ce3cf0e109851/config/lv_conf.h).
- FiiO [SNOWSKY DISC product page](https://www.fiio.com/DISC); Ingenic [X2000 specifications](https://www.ingenic.com.cn/products-detail/id-15.html).
- Upstream [LVGL 9.2 display porting](https://lvgl.io/docs/9.2/porting/display.html), [input porting](https://lvgl.io/docs/9.2/porting/indev.html), [tick porting](https://lvgl.io/docs/9.2/porting/tick.html), [pinned SDL window source](https://github.com/lvgl/lvgl/blob/7f07a129e8d77f4984fff8e623fd5be18ff42e74/src/drivers/sdl/lv_sdl_window.c).
- GNU [GCC MIPS options](https://gcc.gnu.org/onlinedocs/gcc-14.3.0/gcc/MIPS-Options.html); CMake [toolchain manual](https://cmake.org/cmake/help/latest/manual/cmake-toolchains.7.html) and [`CMAKE_SYSROOT`](https://cmake.org/cmake/help/latest/variable/CMAKE_SYSROOT.html).
- SNOWSKY DISC Lab [#45](https://github.com/wihlarkop/snowsky-disc-lab/issues/45), [#46](https://github.com/wihlarkop/snowsky-disc-lab/issues/46), [#47](https://github.com/wihlarkop/snowsky-disc-lab/issues/47), [#48](https://github.com/wihlarkop/snowsky-disc-lab/issues/48), [#51](https://github.com/wihlarkop/snowsky-disc-lab/issues/51), and research-only [PR #41](https://github.com/wihlarkop/snowsky-disc-lab/pull/41).
