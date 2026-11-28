# Sorane release plan

**Proposed milestones — not published versions or committed delivery dates.** Sorane's versioning is independent from the inherited diskOS v1.2.3 baseline and the stock FiiO firmware version. The [roadmap](https://github.com/wihlarkop/sorane/issues/57) remains the source of truth for implementation and acceptance.

## How releases work

| Channel | Cadence and purpose |
| --- | --- |
| Development | Each cohesive screen or repair batch gets a PR, a source-matching MIPS build, and owner physical acceptance. Merge accepted work to `main`; do not create a public release for every screen. |
| `v0.1.0-alpha.1` | First proposed opt-in preview, after #61 closes the core music-listening experience and the preview safety/package gates below are satisfied. Untouched surfaces may retain their inherited appearance. |
| `v0.1.0-beta.1` | Broader usable experience after remaining core Settings/Apps work and focused reliability investigation/fixes. Validate migration, theme selection, recovery, and the integrated workflows. |
| `v0.1.0` | First stable release candidate after R07 integrated physical acceptance, validated install/restore, documented limitations, and release approval. Not every screen needs an original layout: preserved inherited surfaces are acceptable if reviewed and working. |

Ship further alphas or betas when a meaningful batch is ready. Use patch releases for tested bug fixes, not arbitrary page-count milestones. No tag or release is created by this plan.

## Minimum public preview gate

- [ ] Accepted on-device Now Playing, Home, Library/Search, collections, Song Info, and #61 immersive artwork/lyrics on the actual Disc; verify the inherited themes and important playback/navigation paths.
- [ ] Resolve or characterize battery drain [#63](https://github.com/wihlarkop/sorane/issues/63) and unexpected startup selection [#64](https://github.com/wihlarkop/sorane/issues/64); do not ship an unexplained unsafe shutdown, data loss, verification bypass, or persistent inability to boot. Document non-critical known limitations honestly.
- [ ] Prepare a repeatable native build from the exact candidate commit. Verify `ui/mq_ui` as the real MIPS target, embedded helper compatibility, artifact size/hash, and focused theme/behavior tests.
- [ ] Verify the installer/package actually contains the source-matching Sorane UI; the inherited `payload/mq_ui` is not automatically a Sorane release. Preserve all image verification, firmware compatibility checks and recovery paths. Publish only tested host packages and firmware/device variants.
- [ ] Obtain explicit owner authorization for any permanent device installation/flash; perform a controlled candidate install/boot and validated recovery/restore assessment on the supported device before publishing an installer. A hot-reload PASS alone is not installation acceptance.
- [ ] Keep Sorane and upstream update identity separate. Do not advertise an upstream diskOS OTA as a Sorane update or reuse its signing identity. If Sorane OTA is not ready, document the supported manual update/rollback route instead.
- [ ] Provide clear installation, rollback/recovery and known-limitations notes, GPL corresponding source and third-party notices, SHA-256 checksums, version/tag and exact source commit. Never include proprietary stock firmware, extracted rootfs, generated firmware images, or private device data.
- [ ] Owner approves candidate, public release and repository visibility independently of UI acceptance.

## Before each subsequent release

Update the [Sorane changelog](SORANE_CHANGELOG.md), record the exact candidate, summarize physical/automated coverage and limitations, verify package contents/checksums, and obtain approval. Keep the upstream [changelog](../CHANGELOG.md) intact. Do not issue a release just because a PR merged.

See [development workflow](DEV_WORKFLOW.md), [installation and recovery](INSTALL.md#restore-stock-and-recover), [RECOVERY.txt](../RECOVERY.txt), and [NOTICE.md](../NOTICE.md).
