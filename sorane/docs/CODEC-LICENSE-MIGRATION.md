# Codec & Audio License Migration

Status: Option A applied (`libfreeaptx` 0.1.1, `patches/buildroot/0003`, native `--with-libfreeaptx`). Host compile check only, no Buildroot build or device test yet. The notes below predate this. Not legal advice.
Branch: `next` (based on discfw commit `ce6f658`).
References:
- `sorane-research/reports/B-audio.md` (§1, §7)
- `sorane-research/reports/WAVE0-KEPUTUSAN.md` (§7, §8)
- `sorane-research/reports/A-system-safety.md` (§4 Blobs)
- `sorane-research/disco/build/bluealsa-aptx/build-in-container.sh` (Disco! reference build for `libfreeaptx 0.1.1` + BlueALSA 4.0.0)
- `patches/buildroot/0002-package-bluez-alsa-add-ldac.patch`
- `flasher-app/crates/core/payload/README.md`

> [!IMPORTANT]
> This document is an engineering compliance checklist, **not legal advice**. Resolve the `bluez-alsa` linking question (and review `spl.bin` / patent caveats) before any public binary redistribution of Sorane Next images or flashers.

## 1. The Redistribution Issue

In the inherited `configs/disc_defconfig`:
- `BR2_PACKAGE_BLUEZ_ALSA=y` (BlueALSA 4.3.1, MIT)
- `BR2_PACKAGE_LIBOPENAPTX=y` (`libopenaptx` 0.2.1, GPL-3.0+)
- `BR2_PACKAGE_FDK_AAC=y` (`fdk-aac` 2.0.3, Fraunhofer FDK AAC license — commonly held GPL-incompatible; patent caveats apply)
- `BR2_PACKAGE_LIBLDAC=y` (`ldacBT` 2.0.2.6, Apache-2.0 — Sony trademark/certification terms separate)

A single `bluealsa` binary links **both** `libopenaptx` (GPL-3.0+) and `libfdk-aac` (Fraunhofer FDK AAC). Because GPL-3.0+ terms are widely regarded as incompatible with the Fraunhofer FDK AAC license, redistributing that combined binary image creates a copyleft/license conflict.

Note: `libldac` (Apache-2.0) is compatible with GPL-3.0+ (not GPL-2.0-only), and `bluez-alsa` itself is MIT. Replacing `libopenaptx` with `libfreeaptx` (LGPL-2.1, dynamically linked and replaceable) removes GPL-3.0+ from `bluealsa` while keeping aptX and aptX HD.

## 2. Audio, Codec, and Firmware License Inventory

Evidence levels:
- **Verified (local)**: confirmed directly in `.worktrees/next` files or `disco/` reference scripts.
- **Report/upstream (unverified locally)**: Buildroot 2026.02.3 is not extracted in this Windows workspace; re-verify against the generated `/usr/share/discfw/packages.tsv` (produced by `external.mk`'s `DISC_PACKAGES_LIST` hook) and upstream license files on the first Linux/CI build.

| Package / Artifact | Defconfig / Location | Version | License | Evidence | Redistribution Note |
|---|---|---|---|---|---|
| `discd`, `discsys`, `discrtp`, `discui`, `libdisc`, `discfw-ota`, `writer.bin` | `package/*`, `flasher-app/crates/core/payload/` | HEAD (`ce6f658`) | GPL-3.0-or-later | Verified (local `LICENSE`, `*.mk`, `payload/README.md`) | Sorane/discfw own components; publish corresponding source and attribution. |
| `bluez-alsa` | `configs/disc_defconfig:94` | 4.3.1 | MIT | Report B §1, §7 (unverified in BR tarball) | Conflict arises only from its linked codecs (`libopenaptx` + `fdk-aac`). |
| `libopenaptx` | `configs/disc_defconfig:95` | 0.2.1 | GPL-3.0-or-later | Report B §1, §7 (upstream check) | **Blocker when linked with `fdk-aac` in `bluealsa`.** Target for replacement. |
| `libfreeaptx` *(new)* | `package/libfreeaptx/` (not yet enabled) | 0.1.1 | LGPL-2.1 *(verify `2.1` vs `2.1+` in header)* | Verified in Disco! `build-in-container.sh:9,103` | Dynamically linked replacement for `libopenaptx`; ship corresponding source tarball + `COPYING` to satisfy LGPL-2.1. |
| `fdk-aac` | `configs/disc_defconfig:96` | 2.0.3 | Fraunhofer FDK AAC (custom, GPL-incompatible) | Report B §1, §7; upstream check | **Needs legal review.** Patent-encumbered AAC; check redistribution/patent obligations if kept. |
| `libldac` | `configs/disc_defconfig:97`, `package/libldac/` | 2.0.2.6 | Apache-2.0 | Verified (local `package/libldac/libldac.mk:10`, `.hash`) | Compatible with MIT and LGPL-2.1/GPL-3.0+. Sony LDAC trademark/certification terms are separate. |
| `bluez5_utils` | `configs/disc_defconfig:68-70,88` | 5.79 | GPL-2.0+, LGPL-2.1+ | Report B §1 (unverified in BR tarball) | Separate daemon (`bluetoothd`), talks to `bluealsa` over D-Bus/sockets. Confirm exact licenses in `packages.tsv`. |
| `mpd` | `configs/disc_defconfig:30-38,72-73` | 0.24.8 | GPL-2.0+ (check effective flags) | Report B §1 (unverified in BR tarball) | Links `flac`, `libsndfile`, `mpg123`, `opus`, `vorbis`, `libsoxr`, `ffmpeg`, `libmpdclient`. Confirm `ffmpeg` is LGPL build (no `--enable-gpl` / `fdk-aac` linkage). |
| `ffmpeg` | `configs/disc_defconfig:74-84` | 6.1.5 | LGPL-2.1+ (decoder allow-list only; no encoders/muxers/GPL) | Report B §1; `disc_defconfig:76-84` | Verify `BR2_PACKAGE_FFMPEG_GPL` and `BR2_PACKAGE_FFMPEG_NONFREE` remain off in Buildroot `.config`. |
| `shairport-sync` | `configs/disc_defconfig:100-102` | 4.3.7 | MIT (per-file; check AirPlay 2 deps) | Report B §1; upstream check | Separate process (AirPlay 2 mode only). Also pulls in `nqptp` (GPL-2.0, unverified locally) and `openssl` (via `BR2_PACKAGE_LIBCURL_OPENSSL` / AirPlay 2). |
| `avahi` | `configs/disc_defconfig:103-105` | BR 2026.02.3 | LGPL-2.1+ (unverified locally) | Config verified; license needs `packages.tsv` check | Used for mDNS in AirPlay/RTP modes. |
| `alsa-utils` / `alsa-lib` | `configs/disc_defconfig:26-29` | BR 2026.02.3 | GPL-2.0+ (`alsa-utils`), LGPL-2.1+ (`alsa-lib`) | Config verified; license needs `packages.tsv` check | Standard ALSA userspace. |
| `libsoxr`, `flac`, `libsndfile`, `mpg123`, `opus`, `vorbis`, `libmpdclient` | Selected by `MPD_*` in `disc_defconfig` | BR 2026.02.3 | Mostly LGPL-2.1+ / BSD-3-Clause (verify exact set) | Config verified; license needs `packages.tsv` check | Confirm via `/usr/share/discfw/packages.tsv` after build. |
| `brcm_patchram_plus` | `configs/disc_defconfig:67` | BR 2026.02.3 | Apache-2.0 (unverified locally) | Config verified; license needs `packages.tsv` check | Radio firmware `.hcd` is **not** in the image (read from device `mtd4` `/fiio` at boot). |
| Broadcom radio firmware & FiiO `.ko` modules | `board/disc/post-build.sh:44-53`, `S35radio:29` | Device `mtd4` | Proprietary (FiiO / Broadcom) | Verified (local `post-build.sh` blob gate) | **Not redistributed.** Build fails if `.ko` or radio firmware files appear in image. |
| `spl.bin` (flasher only) | `flasher-app/crates/core/payload/README.md` | diskOS `30d36f99` | GPL-2.0 (U-Boot) + ~332-byte FiiO factory DDR parameter block | Verified (local `payload/README.md`) | **Open compliance item** (inherited from diskOS). Only applies if Sorane redistributes a flasher bundle containing `spl.bin`. |

## 3. Migration Options

### Option A — Replace `libopenaptx` (GPL-3.0+) with `libfreeaptx` (LGPL-2.1) *(Preferred)*

- **Result:** Keeps SBC, AAC, aptX, aptX HD, LDAC, and Opus TX, and SBC/AAC/aptX/aptX HD RX. Removes GPL-3.0+ from `bluealsa`.
- **LGPL-2.1 compliance:** Ship `libfreeaptx.so.0` as a dynamically linked shared library (which `package/libfreeaptx/libfreeaptx.mk` does), include its `COPYING` text, and publish the exact corresponding source tarball.
- **Unresolved before enabling in `configs/disc_defconfig`:**
  1. **Tarball & `COPYING` SHA-256 hashes:** `package/libfreeaptx/libfreeaptx.hash` intentionally has TODO placeholders. Download `libfreeaptx-0.1.1.tar.gz` on Linux/WSL2/CI and fill in verified SHA-256 hashes.
  2. **Exact `bluez-alsa` 4.3.1 configure flag (unverified locally):** Buildroot 2026.02.3 and the `bluez-alsa-4.3.1` tarball are not present in this Windows workspace. Check `buildroot/package/bluez-alsa/bluez-alsa.mk` and `bluez-alsa-4.3.1/configure.ac` on the first Linux/CI build:
     - **Sub-path A1 (if `bluez-alsa` 4.3.1 natively supports `libfreeaptx`):** verify the exact flag name (e.g. `--with-libfreeaptx`, or automatic `pkg-config` detection of `libfreeaptx` with `--enable-aptx --enable-aptx-hd`) and add `patches/buildroot/0003-package-bluez-alsa-freeaptx.patch`.
     - **Sub-path A2 (API-compat fallback, proven by Disco! for BlueALSA 4.0.0):** `build-in-container.sh:53-54,66` verified that `libfreeaptx 0.1.1` is API-compatible with `libopenaptx` 0.2.1 by providing `openaptx.h` containing `#include <freeaptx.h>` and a `libopenaptx.pc` pointing to `-lfreeaptx`, and configuring BlueALSA with `--with-libopenaptx --enable-aptx --enable-aptx-hd`. Note: if using A2 in Buildroot, add those two staging-only shim lines to `LIBFREEAPTX_INSTALL_STAGING_CMDS` (safe because `Config.in` already enforces `depends on !BR2_PACKAGE_LIBOPENAPTX`) and pass `BLUEZ_ALSA_DEPENDENCIES += libfreeaptx` in the `0003` patch.
  3. **Remaining `fdk-aac` review:** Even with Option A, `fdk-aac` remains in `bluealsa` (MIT + LGPL-2.1 + Fraunhofer FDK AAC + Apache-2.0). This removes the GPL-3.0+ vs FDK-AAC copyleft conflict, **but** AAC patent considerations and Fraunhofer license compliance still warrant review before public/commercial redistribution.
  4. **Verify `libfreeaptx` license header:** Confirm whether `freeaptx.h` specifies `LGPL-2.1` or `LGPL-2.1-or-later` (`LGPL-2.1+`) and update `LIBFREEAPTX_LICENSE` in `libfreeaptx.mk` if needed.
  5. **Note on `bluez-alsa` RX:** Confirm `libfreeaptx` 0.1.1 includes decoder symbols needed for `a2dp-sink` (`btrx` mode) — Disco! only tested it as an encoder/A2DP source (see `build-in-container.sh:9`). Verify `HAVE_APTX_DECODE` / `HAVE_APTX_HD_DECODE` in `config.h` during build!

> [!WARNING]
> **Do not create `patches/buildroot/0003-package-bluez-alsa-freeaptx.patch` until Buildroot 2026.02.3's exact `package/bluez-alsa/bluez-alsa.mk` and `bluez-alsa-4.3.1/configure.ac` are inspected.** `Makefile` applies every `patches/buildroot/*.patch` unconditionally during `$(BR)/.disc-patched`, so a guessed patch context or flag would break the build.

Proposed template for `patches/buildroot/0003-package-bluez-alsa-freeaptx.patch` (adjust line numbers/context and exact configure flag after inspecting Buildroot 2026.02.3's `package/bluez-alsa/bluez-alsa.mk` — compare against `patches/buildroot/0002-package-bluez-alsa-add-ldac.patch`):

```diff
--- a/package/bluez-alsa/bluez-alsa.mk
+++ b/package/bluez-alsa/bluez-alsa.mk
@@ -XX,X +XX,X @@
+ifeq ($(BR2_PACKAGE_LIBFREEAPTX),y)
+BLUEZ_ALSA_DEPENDENCIES += libfreeaptx
+# VERIFY exact flag in bluez-alsa 4.3.1 configure.ac before committing:
+#   either --with-libfreeaptx (if supported natively) or --with-libopenaptx (with A2 shim)
+BLUEZ_ALSA_CONF_OPTS += <VERIFIED_LIBFREEAPTX_FLAG> --enable-aptx --enable-aptx-hd
+else ifeq ($(BR2_PACKAGE_LIBOPENAPTX),y)
-ifeq ($(BR2_PACKAGE_LIBOPENAPTX),y)
 BLUEZ_ALSA_DEPENDENCIES += libopenaptx
 BLUEZ_ALSA_CONF_OPTS += --with-libopenaptx --enable-aptx --enable-aptx-hd
```

### Option B — Disable `libopenaptx` until verified *(Fallback)*

- **Result:** Immediately removes the GPL-3.0+ vs FDK-AAC conflict with zero new packages or Buildroot patches.
- **Trade-off:** Loses **aptX** and **aptX HD** on both TX and RX. Keeps SBC, AAC, LDAC, and Opus TX, and SBC/AAC RX.
- **How:** Remove `BR2_PACKAGE_LIBOPENAPTX=y` from `configs/disc_defconfig` (and set `# BR2_PACKAGE_LIBOPENAPTX is not set` if desired).
- **Runtime impact:** See Section 5 below — `S35radio` passes `-c aptx -c aptx-hd` unconditionally!

### Option C — Disable `fdk-aac` *(Alternative fallback)*

- **Result:** Keeps GPL-3.0+ `libopenaptx` (aptX/aptX HD), LDAC, SBC, Opus.
- **Trade-off:** Loses **AAC** on both TX and RX (notably hurts iPhone/AirPods/Beats users, who commonly rely on AAC).
- **How:** Remove `BR2_PACKAGE_FDK_AAC=y` from `configs/disc_defconfig`.

## 4. Exact Integration Snippets for Coordinator

These files were intentionally left unmodified (owned by sibling agents).

### `Config.in`

Add immediately after `source "$BR2_EXTERNAL_DISC_PATH/package/libldac/Config.in"`:

```kconfig
source "$BR2_EXTERNAL_DISC_PATH/package/libfreeaptx/Config.in"
```

### `configs/disc_defconfig` — Option A (preferred, after hash & flag verification)

```diff
 BR2_PACKAGE_BLUEZ_ALSA=y
-BR2_PACKAGE_LIBOPENAPTX=y
+# BR2_PACKAGE_LIBOPENAPTX is not set
+BR2_PACKAGE_LIBFREEAPTX=y
 BR2_PACKAGE_FDK_AAC=y
 BR2_PACKAGE_LIBLDAC=y
```

### `configs/disc_defconfig` — Option B (temporary fallback before Option A build succeeds)

```diff
 BR2_PACKAGE_BLUEZ_ALSA=y
-BR2_PACKAGE_LIBOPENAPTX=y
+# BR2_PACKAGE_LIBOPENAPTX is not set
 BR2_PACKAGE_FDK_AAC=y
 BR2_PACKAGE_LIBLDAC=y
```

### `configs/disc_defconfig` — Option C (if keeping aptX via `libopenaptx` and dropping AAC)

```diff
 BR2_PACKAGE_BLUEZ_ALSA=y
 BR2_PACKAGE_LIBOPENAPTX=y
-BR2_PACKAGE_FDK_AAC=y
+# BR2_PACKAGE_FDK_AAC is not set
 BR2_PACKAGE_LIBLDAC=y
```

## 5. Runtime Implications (`S35radio`, `src/discsys/bt.c`, `bluez-alsa`)

### `board/disc/rootfs-overlay/etc/init.d/S35radio` (lines 100-104)

```sh
codecs="-c aptx -c aptx-hd -c ldac -c opus --sbc-quality=${sbc:-high} $ldac"
if btrx; then
	args="-p a2dp-sink -c aptx -c aptx-hd --a2dp-volume --io-rt-priority=40"
else
	args="-p a2dp-source $hfp $codecs --a2dp-volume --initial-volume=40 --keep-alive=5 --io-rt-priority=40"
fi
```

- **Option A:** No change needed **if** both `aptX` and `aptX HD` encoder and decoder symbols are built and enabled (verify `config.h` and `bluealsa -h` on target/build). If `libfreeaptx` 0.1.1 lacks decoder support or `btrx` rejects `-c aptx`, remove `-c aptx -c aptx-hd` from the `btrx` branch.
- **Option B (aptX disabled):** `bluealsa` may **fail to start** when passed `-c aptx -c aptx-hd` if those codecs are not compiled in! Check `bluealsa` CLI behavior on the built binary, and remove `-c aptx -c aptx-hd` from both `codecs` and the `btrx` branch in `S35radio` when `libopenaptx`/`libfreeaptx` are both off.
- **Option C (AAC disabled):** `S35radio` does not pass `-c aac` explicitly (AAC is normally auto-enabled when built), so `S35radio` should keep working, though verify `bluealsa` startup on target.

### `src/discsys/bt.c` (lines 67-68, 755+)

```c
static const char *const best_codecs[] = { "aptX-HD", "aptX", "AAC", "SBC" };
static const char *const all_codecs[] = { "LDAC", "aptX-HD", "aptX", "AAC", "Opus", "SBC" };
```

- **Option A:** Transparent. `bluealsa` reports `aptX` / `aptX-HD` identically regardless of whether the backing library is `libopenaptx` or `libfreeaptx`.
- **Option B:** Auto-selection (`codec_wanted()`) safely checks `offered(name)` against `GetCodecs` output, so it automatically falls through to `AAC` then `SBC`. However, `bt codec` CLI usage string (`usage: bt codec MAC auto|SBC|AAC|aptX|aptX-HD|LDAC|Opus`) and any UI codec picker should hide/reject unavailable codecs (or return an explicit error when `SelectCodec` fails).
- **Option C:** Auto-selection falls through `aptX-HD` -> `aptX` -> `SBC`. Same note on `bt codec` CLI/UI lists if AAC is omitted.

### Post-build ABI and License Verification Commands (run on Linux/WSL2/CI)

1. Verify `package/libfreeaptx/libfreeaptx.hash` SHA-256 values and check `COPYING` / `freeaptx.h`.
2. Inspect `buildroot/package/bluez-alsa/bluez-alsa.mk` and `output/build/bluez-alsa-4.3.1/configure.ac` for the exact `libfreeaptx` flag.
3. Confirm `readelf -d output/target/usr/bin/bluealsa` lists `libfreeaptx.so.0` (and **not** `libopenaptx.so`).
4. Confirm `board/disc/check-abi.sh` passes (FP64, NaN2008).
5. Confirm `output/target/usr/share/discfw/packages.tsv` contains `libfreeaptx 0.1.1` (and **not** `libopenaptx`), and verify every license listed in Section 2 against `packages.tsv`.
6. Check `output/build/bluez-alsa-4.3.1/config.h` for `ENABLE_APTX`, `ENABLE_APTX_HD`, `HAVE_APTX_DECODE`, `HAVE_APTX_HD_DECODE`.
