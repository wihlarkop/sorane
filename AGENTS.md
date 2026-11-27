# Sorane contributor instructions

## Goal

Sorane develops visual themes and targeted UX improvements for the FiiO SNOWSKY DISC on the [diskOS](https://github.com/b0hemia/diskOS) v1.2.3 baseline (`4f04976248dcd73c78d77a3d5b3c73307e6a3c51`). Preserve the original diskOS UI and themes as usable choices. The former DE Hybrid port is superseded; its historical design is not an active design specification.

Sorane is self-contained. Develop and test the native device UI using the existing diskOS build and installer workflow. No external project or host emulator is required.

## Development

- Start from the latest `main`. Develop new themes page by page from the corresponding working diskOS screens, using its theme roles, presets, definitions and theme kits. Agree on the visual design before implementing each page; keep the original layouts and behavior available in the original themes.
- Prefer visual changes first. Change navigation, player/library logic, networking, or add screens only for an identified functional need and within the agreed scope. Reuse the existing installer, update and recovery paths rather than replacing them.
- Prioritize the working native `mq_ui` over speculative features, mock backends, new infrastructure, documentation-only milestones or unnecessary review cycles. Continue implementation, dependency setup, build and focused fixes within the agreed scope without repeatedly asking for approval.
- Follow [ui/README.md](ui/README.md), the existing Makefile and [docs/DEV_WORKFLOW.md](docs/DEV_WORKFLOW.md). Use Linux/WSL2 and the documented target toolchain, stock V2.57 sysroot, FFmpeg headers and native dependencies. Locate and prepare required build inputs, resolve build errors, and produce the actual MIPS target binary; do not stop at syntax checks if the build can be completed.
- Local extraction of the owner's official stock V2.57 ZIP is ordinary, authorized Sorane build preparation. Use `diskos_installer.firmware_catalogue.verify(zip_path, '257')`, then `diskos_installer.imagebuild.extract_stock_rootfs(...)` and `validate_stock_rootfs(..., allow_override=False)` with the exact V2.57 pin, followed by local `unsquashfs` into a private build cache for `STOCK_SYSROOT`. Preserve diskOS's own verification and stop on its refusals; never bypass its checks or commit the extracted files. No device access is needed for this step.
- Run focused checks appropriate to the changes, including theme/preset checks. Build and verify the real target ELF, embedded helpers and artifact hashes. Use a freshly built, source-matching binary when preparing the Sorane payload; never mistake the unchanged upstream payload or host output for a Sorane build.
- Aim for one cohesive, usable milestone and one consolidated review. Report precise commands, artifacts, results and remaining blockers. Distinguish source validation, successful target build and actual device runtime; never claim unperformed tests passed.
- If a required input is genuinely unavailable, identify the exact missing input and the shortest path to unblock the real build. Do not substitute another project, emulator or mock player.

## Device and repository safety

- Use [agents/AGENTS.md](agents/AGENTS.md), [docs/INSTALL.md](docs/INSTALL.md) and [RECOVERY.txt](RECOVERY.txt) for relevant upstream hardware, installer and recovery requirements. Preserve fail-closed verification, the stock fallback and upstream functionality.
- Local builds, dependency preparation, tests and local installer/payload preparation are normal development work. For owner-authorized UI testing, prefer `tools/diskos-deploy.sh ui/mq_ui` over Wi-Fi SSH from Linux/WSL2; it hot-reloads the built UI without flashing, and reboot restores the flashed build. Do not perform actual device writes, installation or flashing without owner authorization. Never kill `mq_player`.
- Preserve upstream history, attribution, applicable GPL/third-party notices and corresponding source. Do not commit proprietary stock firmware, root filesystems, credentials or other private device data.

Current priority: retain the verified diskOS baseline, then develop and validate new selectable Sorane themes using one page (or a small cohesive batch) at a time on the actual device.
