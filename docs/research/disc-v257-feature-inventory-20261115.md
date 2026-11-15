# SNOWSKY DISC feature inventory → Sorane (DRAFT)

**Research date:** 2026-11-15 (Asia/Jakarta). **Status: OWNER REVIEW ONLY. No feature is approved for implementation by appearing here.** Canonical decision issue: [ROADMAP-001 #2](https://github.com/wihlarkop/sorane/issues/2). Research issue: [DISC-CAP-001 #13](https://github.com/wihlarkop/sorane/issues/13). **Historical note (research snapshot):** S2 Draft PR #12 was still under review when this inventory was authored. S2 was subsequently reviewed, owner-accepted on Windows and merged. Keep this as a historical feature inventory, not an instruction to reopen S2. Existing deferred UI polish and artwork/lyrics/home concepts: [#11](https://github.com/wihlarkop/sorane/issues/11).

## Evidence and release identity

Most recent **official DISC** version independently found from first-party sources: **V2.57** (FiiO global update **2026-09-11**, FiiO Japan support update **2026-09-16**). No newer official DISC update was found in this research as of 2026-11-15; do not promise that V2.57 is forever latest. The device must report its actual firmware version; *stock capability* is **not** equivalent to Sorane feature support.

Primary first-party sources:
- [FiiO global firmware history V1.x–V2.57](https://forum.fiio.com/note/showNoteContent.do?id=202601311712087234434&tid=17)
- [FiiO Japan product details (updated post-V2.57)](https://fiio.jp/products/snowsky-disc)
- [FiiO Japan V2.57 release](https://support.fiio.jp/hc/ja/articles/62305554434329)
- [FiiO Japan V2.40 release](https://support.fiio.jp/hc/ja/articles/61587645192345)
- [FiiO Japan V2.09 release](https://support.fiio.jp/hc/ja/articles/58870739901593)
- [FiiO Japan settings](https://support.fiio.jp/hc/ja/articles/58147518765465)
- [FiiO Japan gestures](https://support.fiio.jp/hc/ja/articles/58147563443225)
- [FiiO Japan lyrics/artwork](https://support.fiio.jp/hc/ja/articles/58147554521497)
- [FiiO Japan AirPlay usage (historical/possibly stale)](https://support.fiio.jp/hc/ja/articles/58147385081497)

## Stock firmware capability inventory, not Sorane runtime proof

| Family | First-party evidence of existing DISC feature | Notes / limits |
| --- | --- | --- |
| **Library and list UX** | Categories, filesystem browse, current-playing row highlight (V2.21), long-name scrolling, quick alphabet index, multiple list-operation modes (V2.57) | V2.57 list preferences distinguish **long-hold-to-index / swipe-left batch** from **long-hold batch / swipe-left-to-index**; older gesture instructions only describe edge swipe. Our S1 hold+slide is an **original Sorane interaction**, not an exact reproduction of all official modes |
| **Play modes** | Continuous, shuffle, repeat one, repeat all, play one; resume from last position or track start; max volume | Settings guide; verify actual state/change IPC per firmware |
| **Music discovery** | Favorites, custom playlists and M3U import/export (V2.40); Artist vs Album Artist priority (V2.09); CD/disc track numbering display (V2.40/V2.57) | Persisting favorites/playlists and scanning real files must not be faked or performed against real SD without owner-approved device gate |
| **Metadata** | ID3, Japanese and other non-Latin tags; V2.57 expands Thai/Czech/other lyrics and ID3 and Bluetooth ID3 TX; external/embedded album art | Official image limits: embedded BMP/PNG 1024², external BMP/PNG 512², JPG up to 3800², max artwork file size 1.35 MB per 2026-05 support guide |
| **Lyrics** | Embedded lyrics and external **local LRC** supported, online lyric lookup **not** supported | Our future artwork focus + vertical lyrics gesture from #11 is Sorane's own candidate UI, not evidence of a stock gesture |
| **Playback quality** | Gapless (V2.09), ReplayGain OFF/Album/Track, user custom EQ slots USER1–10, preset EQ, six digital filters, DRE, channel balance, gain, max-volume | Real playback path/DSP remains stock-owned; Sorane should expose capabilities only if supported by verified adapter |
| **Connectivity** | Bluetooth TX/RX (LDAC/SBC), AirPlay **receiver**, FiiO Control remote over same Wi-Fi (app v4.5.0+), Wi-Fi details (V2.57) | 2.4GHz Wi-Fi only. No AirPlay **sender** implied. Stock services/auth/protocol exposure and Sorane coexistence **UNVERIFIED** |
| **I/O modes** | Local playback, USB DAC **input**, USB AUDIO **output**, storage mode, 3.5mm coax SPDIF out, headphone SE 3.5mm / balanced 4.4mm | Distinct routing/modes. USB AUDIO out is **not** identical to USB DAC input |
| **Display/device** | Display rotation 0/90/180/270, rotating cover/full-screen cover/vinyl, lock screen themes and user images/GIF, physical volume button remapping, font S/M/L (V2.57), brightness and screen-off/always-on | Display/lock/button controls may live outside `mq_player`; cannot assume available to a replacement UI |
| **Power** | Battery/charge status, 80% charge limit, sleep/idle power-off timers, playback/wake behavior, remembered volume by work mode (V2.40) | Any writable setting/charging logic needs evidence and device acceptance |
| **Updates** | Official online/local firmware upgrade, V2.57 release notes and vendor recovery guidance | Vendor update, Sorane-only signed UI update, and recovery are different workflows; see existing S8-06–09 |

**Documentation conflict:** older FiiO JP AirPlay usage FAQ (2026-05) says AirPlay album art is unsupported, but FiiO V2.21 release notes mention optimizing AirPlay album art and the newer FiiO JP product page advertises it. Record support as **version-dependent / requires live compatibility checks**, not conclusively missing or unconditionally present. Do not infer Chromecast, Spotify, arbitrary internet streaming, or real Sorane network capability from AirPlay receiver presence.

## Sorane candidate decision backlog (nothing authorized)

| Priority suggestion | Candidate (owner decision pending) | Existing roadmap/issue | Implementation gate / acceptance |
| --- | --- | --- | --- |
| **P1 host-design** | **List gesture mode preference**: choose hold+slide indexing vs edge-swipe indexing, with a non-gesture alternative and clear batch-operation disambiguation | S1-05/06, S2-05, UX #11 | Preserve currently working hold+slide; only prototype after S2 owner acceptance |
| **P1 host-design** | **Font Small/Medium/Large** + layout safe-area reflow / large CJK text | S1-07, S6-01/07, #11 | Native LVGL font availability and measured 360px geometry; no surprise font dependencies |
| **P1 product** | **Favorites and playlist library**; M3U import/export; Album Artist vs Artist preference; CD/disc/track number; playing-row marker | S2-06/07, S5-02, S6-07 | Host-only UI/model possible later; real persistence and SD writes require S3+ acceptance |
| **P1 product/design** | **Embedded/external art** with cache and missing-art handling; artwork-focused view; embedded/local LRC lyrics, optional vertical reveal gesture | S6-02/03, #11 | Embedded vs external rights, metadata/renderer memory caps; official DISC has **no online lyrics** |
| **P2 player** | **Playback settings**: 5 modes, shuffle/repeat, resume last position, ReplayGain, gapless, max-volume, volume-per-mode | S5-01/02/04 | **Real** control must require actual stock IPC capability; synthetic state must clearly say DEMO |
| **P2 audio settings** | EQ presets, 10 user EQ slots/PEQ, gain, balance, filters, DRE, SPDIF/output selector | S5-01/03/07 | Stock DSP routing and ability to read/apply settings still UNVERIFIED |
| **P2 device UX** | Quick settings, Wi-Fi details, screen rotation/brightness, clock, lock images/GIF, sleep/idle timers, charging limit, button assignments | S5-05/06, S6-06 | Owner-approved device adapter and power/system service contract, not a host menu pretending to change device |
| **P2 library operations** | Indexed SD library, folder browse and playback, long filename reveal, file metadata, multi-format identifiers | S2-07, S3-05, S5-07 | File system access and protection; **delete/rename/move** require separate explicit confirmation and recovery handling |
| **P3 connectivity** | Preserve FiiO Link/FiiO Control, status/remote state sync, Bluetooth TX/RX, AirPlay receive art when profile supports, USB DAC/AUDIO modes | S4-06, S7-01/02/08/09 | Firmware-specific capabilities, licenses, device acceptance and stock service longevity |
| **P3 operations** | Firmware version/capability registry; distinguish FiiO firmware vs Sorane UI signed updates; recovery; optional future official SDK adapter | S3-07, S4-04, S8-06–09 | No automatic flash, no assumptions about vendor or other custom UI signing keys |

### Deferred Sorane-original concepts (not official parity claims)
- Owner-proposed **home carousel**, **tap for full artwork**, **vertical swipe for local available lyrics**: keep in [UX-POLISH-001 #11](https://github.com/wihlarkop/sorane/issues/11), owner selection required.
- Future crossfade, Spotify, Cast, internet radio, third-party apps and AirPlay **sending** are **not verified as native DISC stock functions**; they remain feasibility-only backlog in S5–S7, not automatic "parity" tasks.

## Process / dependency and future approval

1. **Completed prerequisite (2026-11-16 status correction):** S2 PR #12 was reviewed, Windows-accepted and merged; S3 host-foundation PRs #20/#21/#22 were also merged, with combined owner Windows QA PASS on `1b9aca4c904a8640cc161eb532b112554109fa98`. This note grants no target MIPS/stock IPC/QEMU compatibility.
2. Owner selects features from this inventory. Keep **existing roadmap IDs** and existing #11 where they fit; do **not** create 20 duplicate issues.
3. **Owner selected the next host-only Quiet Signal feature batch on 2026-11-16:** home carousel + artwork focus, local/demo LRC lyrics, and mock library Favorites/playlists/Album Artist. Execute under separate bounded issue contracts, a shared navigation/state design gate and one combined Windows host acceptance; no automatic S3 device scope changes.
4. Verified stock IPC, licensing, recovery, QEMU and physical acceptance must unlock real device-facing features individually, with a versioned capability matrix. Never state stock feature = Sorane implementation.
5. AGENTS.md stays authoritative for owner-selected parent model, Luna Low–High default, isolated writer worktrees and **one manual Windows preview per completed milestone**, not per feature.

**Research has not downloaded firmware or exercised any hardware or private user files.** This document remains a dated stock-firmware research snapshot; further feature approval and current execution status live in ROADMAP-001 #2. The links above support factual stock capabilities; future feasibility and Sorane implementation statuses are explicitly proposals.
