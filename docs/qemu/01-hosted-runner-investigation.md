# QEMU-01 GitHub-hosted runner investigation

**Status: BLOCKED / NOT RUN.** This note records feasibility evidence only; it is not a runner receipt or QEMU result. Inspected PR #45 at `0025f23788826b9797f0286539cb85cb97d13926` (base `ec95e52a07d6b72a85dcf6fbd217b4a4c63dd66f`) and the repository's current default-branch `host-preview.yml` blob `9a14745b19389d304456aa398d26694d1ef86999`.

## Existing workflow and dispatch

The current `.github/workflows/host-preview.yml` runs on `pull_request` and pushes to `main`. Its Ubuntu job installs SDL2/CMake dependencies, builds the host preview with two parallel jobs, and runs the synthetic host smoke. It has no QEMU steps and no `workflow_dispatch` trigger. Therefore an ordinary PR run does not build the MIPS toolchain or execute `qemu-mipsel`.

GitHub documents that `workflow_dispatch` only works when the workflow file is present on the default branch. A new manual workflow added only to this unmerged PR cannot be dispatched on this branch. A bounded explicit dispatch (for example, an input that defaults false plus a required target ref) or a label-gated opt-in job could avoid running the heavy build on every PR, but either needs a workflow change outside QEMU-01's current reserved paths. No such approved workflow change or manual runner dispatch is available in this worktree/session.

## Runner properties and gates

The Sorane repository is private and user-owned. GitHub's current documentation lists standard private-repository `ubuntu-latest` runners as a fresh VM with 2 vCPUs, 8 GB RAM, and 14 GB SSD. The recipe invokes musl-cross-make with `-j2`, but no run measured free disk, actual memory/CPU limits, build duration, or artifact size. Resource capacity is therefore **NOT VERIFIED** for this recipe.

GitHub states that hosted runners have public internet access by default. GitHub's documented Azure VNet egress controls are organization-level and available only on larger runners; no configured runner group, VNet, or applicable setup was found for this user-owned repo. The default `ubuntu-latest` runner does not establish the required network-denied QEMU phase.

A network-namespace wrapper (create an isolated namespace before launching QEMU, then drop to a non-root UID with no-new-privileges) is a possible design to test: it could leave the GitHub runner agent connected while isolating the QEMU subprocess. **This is only a proposal.** No runner was available to verify namespace creation, effective UID/capabilities, absence of routes/interfaces, outbound connection denial, or that the namespace cannot be escaped. The runner script's JSON fields are assertions and cannot stand in for those checks.

The source scripts reject root for build/probe execution and the QEMU wrapper applies CPU, address-space, file-size, core-dump, and wall-clock limits. These code-level controls do not prove a disposable runner, non-privileged process, disk budget, or network isolation. The existing Actions workflow uses `sudo` for apt setup; no QEMU job identity or limits were observed.

## Opt-in run design to consider after authorization

A future one-off run should use an explicit, non-default trigger (manual dispatch from a workflow already on default branch, or an explicitly applied opt-in label), an exact PR ref, a short job timeout, `permissions: contents: read`, no repository secrets/OIDC, pinned actions, and no persisted checkout credentials. It should preflight runner image, UID/capabilities, free disk and cgroup limits before fetching/building. Build may access only the pinned public source URLs; before the smoke, create and verify the QEMU process's network isolation, then run the existing bounded wrapper as non-root and capture compiler/readelf/QEMU hashes, versions, ELF output, stdout, exit and time limits. Upload only the text receipts after QEMU exits. Do not treat CI success for the SDL2 host preview as QEMU evidence.

## Evidence disposition

| Gate | Status | Evidence |
| --- | --- | --- |
| Disposable hosted Linux VM | **Documented capability; actual run NOT RUN** | GitHub documents standard private `ubuntu-latest` as a fresh VM; no QEMU workflow job was run. |
| Capacity for pinned build | **NOT VERIFIED** | 2 vCPU / 8 GB / 14 GB documented; actual free disk, memory, duration, and output size not measured. |
| Non-root QEMU process | **NOT VERIFIED** | Script checks euid, but no hosted job observed euid, capability set, or privilege-drop behavior. |
| Network-denied QEMU phase | **BLOCKED / NOT VERIFIED** | Hosted runners have public internet access by default; no namespace/firewall experiment or managed egress configuration was available. |
| Compiler, real MIPS ELF, readelf, QEMU smoke and receipts | **NOT RUN** | No runner was dispatched; no binaries or output were produced. |

No compiler, ELF, QEMU output, receipt, firmware, device, or proprietary binary was created or accessed. QEMU-01 remains **BLOCKED / NOT RUN** pending an authorized workflow path and verified runner preflight. QEMU-02 remains out of scope.

## Official references

- [GitHub-hosted runners: VM and resource specifications](https://docs.github.com/en/actions/reference/runners/github-hosted-runners)
- [GitHub-hosted runner network access](https://docs.github.com/en/actions/concepts/runners/private-networking)
- [Azure private networking for hosted runners](https://docs.github.com/en/organizations/managing-organization-settings/about-azure-private-networking-for-github-hosted-runners-in-your-organization)
- [Manually running a workflow](https://docs.github.com/en/actions/how-tos/manage-workflow-runs/manually-run-a-workflow)
- [Workflow events and `workflow_dispatch`](https://docs.github.com/en/actions/reference/workflows-and-actions/events-that-trigger-workflows)