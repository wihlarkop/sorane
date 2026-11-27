# Sorane contributor instructions

## Goal

Sorane is a working custom music-player UI for the FiiO SNOWSKY DISC, built on the existing [diskOS](https://github.com/b0hemia/diskOS) foundation. The priority is to build, install, run and improve Sorane on the actual device using its approved DE Hybrid design and real playback/library functionality.

Sorane is an independent project. Snowsky Disc Lab, QEMU, emulation, reverse engineering and the legacy standalone preview are not prerequisites or acceptance gates. Do not redirect Sorane work into those projects.

## Development

- Start from the latest `main`. Implement useful, end-to-end changes in the existing diskOS UI, player, library, input and navigation architecture. Reuse the existing installer, update and recovery paths rather than replacing them.
- Prioritize the working native `mq_ui` over speculative features, mock backends, new infrastructure, documentation-only milestones or unnecessary review cycles. Continue implementation, dependency setup, build and focused fixes within the agreed scope without repeatedly asking for approval.
- Follow [ui/README.md](ui/README.md), the existing Makefile and [docs/DEV_WORKFLOW.md](docs/DEV_WORKFLOW.md). Use Linux/WSL2 and the documented target toolchain, stock V2.57 sysroot, FFmpeg headers and native dependencies. Locate and prepare required build inputs, resolve build errors, and produce the actual MIPS target binary; do not stop at syntax checks if the build can be completed.
- Local extraction of the owner's official stock V2.57 ZIP is authorized as ordinary Sorane build preparation; no separate Lab intake or extraction approval is required. Use `diskos_installer.firmware_catalogue.verify(zip_path, '257')`, then `diskos_installer.imagebuild.extract_stock_rootfs(...)` and `validate_stock_rootfs(..., allow_override=False)` with the exact V2.57 pin, followed by local `unsquashfs` into a private build cache for `STOCK_SYSROOT`. Preserve diskOS's own verification and stop on its refusals; never bypass its checks or commit the extracted files. No device access is needed for this step.
- Run focused checks appropriate to the changes, including theme/preset checks. Build and verify the real target ELF, embedded helpers and artifact hashes. Use a freshly built, source-matching binary when preparing the Sorane payload; never mistake the unchanged upstream payload or host output for a Sorane build.
- Aim for one cohesive, usable milestone and one consolidated review. Report precise commands, artifacts, results and remaining blockers. Distinguish source validation, successful target build and actual device runtime; never claim unperformed tests passed.
- If a required input is genuinely unavailable, identify the exact missing input and the shortest path to unblock the real build. Do not substitute another project, emulator or mock player.

## Device and repository safety

- Use [agents/AGENTS.md](agents/AGENTS.md), [docs/INSTALL.md](docs/INSTALL.md) and [RECOVERY.txt](RECOVERY.txt) for relevant upstream hardware, installer and recovery requirements. Preserve fail-closed verification, the stock fallback and upstream functionality.
- Local builds, dependency preparation, tests and local installer/payload preparation are normal development work. Do not perform an actual device write, installation or flash until the owner explicitly authorizes that operation; once authorized, use the supported procedure and verify runtime on the target.
- Preserve upstream history, attribution, applicable GPL/third-party notices and corresponding source. Do not commit proprietary stock firmware, root filesystems, credentials or other private device data.

Current priority: complete [issue #54](https://github.com/wihlarkop/sorane/issues/54) by producing a working native Sorane build and progressing to real device acceptance, not further standalone or emulator milestones.
