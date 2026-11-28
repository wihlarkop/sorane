# Sorane development workflow

Use the upstream build instructions for the component you are changing:

- UI prerequisites, pinned toolchain inputs, and build commands: [`ui/README.md`](../ui/README.md).
- Installer and host requirements: [`docs/INSTALL.md`](INSTALL.md).
- Hardware, boot, and device safety facts: [`agents/AGENTS.md`](../agents/AGENTS.md).

For a source-only UI theme check, use a POSIX shell from the `ui/` directory:

```sh
make check-theme
```

Building `mq_ui` requires the documented MIPS32r2 FP64/NaN2008 toolchain, FFmpeg headers, and stock V2.57 sysroot. Do not substitute host output for a target build. Publish every source-matching local development build at the canonical `ui/mq_ui` path and report its exact Git HEAD, size, SHA-256, ELF architecture, and embedded helper verification. The checked-in `payload/mq_ui` remains the upstream release artifact until a documented target build replaces it; do not deploy it by accident.

Use the established [`tools/diskos-deploy.sh`](../tools/diskos-deploy.sh) with `ui/mq_ui` for owner-authorized temporary UI testing. See [the release plan](RELEASING.md) for the distinct packaging and device-acceptance gates.

This workflow covers local development only. It does not authorize SSH deployment, device writes, installer runs, firmware changes, or flashing. Those operations require separate owner approval.