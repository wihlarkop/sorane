# DSD & Gain Implementation Plan

Baseline audited: `discfw` commit `ce6f658` (branch `next`, read-only audit of `configs/disc_defconfig`, `mpd-run`, `asound.conf`, `src/discd/cs43131_ioctl.h`, `src/discd/dac_ioctl.c`, `src/discd/disc_hook.c`, `src/discd/disc_eq.c`, `src/common/eq.c`, `docs/DEVELOPMENT.md`, `docs/STOCK_KERNEL.md`).

> **Scope note**: This document is a plan only. No changes were made to `configs/disc_defconfig`, `patches/mpd/*`, or `mpd-run` in this wave.

## 1. Step A — DSD-to-PCM (Low Risk, Recommended First)

### Current State
- `configs/disc_defconfig` does **not** set `BR2_PACKAGE_MPD_DSD=y`, so MPD 0.24.8 compiles with `-Ddsd=false` (omitting `DsfDecoderPlugin`, `DsdiffDecoderPlugin`, `dsd2pcm`, and DoP support).
- `board/disc/rootfs-overlay/usr/libexec/discfw/mpd-run` lines 73–86 configure:
  - Internal DAC: `device "disc"`, `format "*:32:2"`, `allowed_formats "44100:32:2 32000:32:2 48000:32:2 88200:32:2 96000:32:2 176400:32:2 192000:32:2 352800:32:2 384000:32:2"`, `mixer_type "null"`.
  - S/PDIF: `device "disc_spdif"`, `format "*:24:2"`, rates up to `192000`, `mixer_type "software"`.
  - BT: `device "disc_bt"`, `format "48000:*:2"`, `mixer_type "software"`.
  - USB: `device "disc_usb"`, `mixer_type "software"`.

### Required Changes for Step A
1. Enable `BR2_PACKAGE_MPD_DSD=y` in `configs/disc_defconfig` (and rebuild `mpd` with `dirclean` so meson picks up `-Ddsd=true`).
2. Verify suffix lists in UI/library scanner include `.dsf` and `.dff` (note: SACD ISO is **not** supported by upstream MPD and requires PC extraction via `sacd_extract`).
3. Leave `format "*:32:2"` unchanged for Step A: MPD's `dsd2pcm` converts DSD to PCM automatically, and EQ/ReplayGain/crossfade/volume continue to work safely on all outputs (DAC, S/PDIF, BT, USB).

### Sample-Rate & CPU Risk (vs Existing EQ Benchmarks)
Existing XBurst2 (1.2 GHz) EQ measurements from `docs/DEVELOPMENT.md` line 475:
- **10 filters**: `2.1%` CPU @ 44.1 kHz, **`18%` CPU @ 384 kHz**
- **30 filters**: `4.9%` CPU @ 44.1 kHz, **`44%` CPU @ 384 kHz**

Projected DSD-to-PCM load:
- **DSD64 (2.8224 MHz)**: `dsd2pcm` produces **352.8 kHz** PCM — within `allowed_formats` (352800 Hz), no extra resampler needed. Combined with 30-band EQ (`~44%` CPU at 384 kHz), `dsd2pcm` + EQ headroom **must be benchmarked on real hardware** (watch for underruns and battery drain).
- **DSD128 (5.6448 MHz)**: `dsd2pcm` produces **705.6 kHz** PCM — exceeds the stock kernel's 384 kHz I2S limit, forcing an additional `libsoxr` downsample pass (`705.6 -> 352.8 kHz` or `176.4 kHz`) on top of `dsd2pcm` and EQ. High risk of stuttering on XBurst2; evaluate lowering `format` / `soxr` quality or capping PCM output to 176.4 kHz if DSD128 drops out.
- **DSD256+**: not practical on stock XBurst2 PCM path without significant CPU budget testing.

## 2. Step B — DoP (DSD over PCM) Safety & Architecture Requirements

**Status**: Not ready to enable until all four gates below are implemented and verified on hardware **without earphones** (oscilloscope / dummy load).

### Why DoP Is High-Risk
DoP embeds 16-bit DSD payloads inside 24-bit PCM samples with alternating `0x05` / `0xFA` marker bytes in the MSBs. **Any** alteration of those samples (EQ biquads, preamp scaling, TPDF dither, ReplayGain, crossfade, software volume, or resampling) destroys the marker bytes and causes the DAC to fall back to PCM — outputting **full-scale white noise**.

### Required Gates Before Enabling DoP
1. **DAC `SET_MODE` ioctl gap in `discd` / `disc_hook`**:
   - `src/discd/cs43131_ioctl.h` defines:
     - `CS43131A_SET_MODE` (`_IOW('M', 0x38, unsigned char)`)
     - `CS43131C_SET_MODE` (`_IOW('M', 0x3c, unsigned char)`)
     - `enum cs43131_mode { CS43131_MODE_PCM = 0, CS43131_MODE_DOP = 1, CS43131_MODE_FORCE_REINIT = 3 }`
   - `src/discd/dac.h` has **no `.mode` callback** in `struct dac_ops`.
   - `src/discd/dac_ioctl.c` **never calls** `CS43131A_SET_MODE` or `CS43131C_SET_MODE`.
   - `src/discd/disc_hook.c` `on_hw_params()` (lines 27–40) only queries `rate` from `/proc/asound/.../hw_params` and sends `"rate %u\nunmute\n"` to `discd` — it has no way to detect or signal PCM vs DoP mode.
   - Required work: add `mode` command to `discd` (muting before switching mode, setting chip A then chip C, handling `CS43131_MODE_FORCE_REINIT` if needed to avoid pops/locks), and test PCM <-> DoP transition pop behavior on the stock 4.4 kernel.
2. **Bit-exact ALSA path & EQ hard-bypass**:
   - In `src/common/eq.c`, `eq_dsp_bypass()` only performs a `memcpy` pass-through when `!d->nf && !d->pending && !d->xf_left && !d->pre.left && d->pre.cur == 1.0`.
   - In `src/discd/disc_eq.c`, `reload()` checks `/run/eq.<out>` 20×/s (`CHECKS_PER_S = 20`) inside `eq_transfer()`.
   - Required work: when DoP is active, **hard-bypass `disc_eq`** (either route MPD DoP directly to `disc_dac` or add an explicit lock/bypass flag so a live EQ edit cannot corrupt DoP markers mid-track).
3. **MPD configuration (`mpd-run`)**:
   - `format "*:32:2"` forces conversion and breaks DoP framing if applied unconditionally. Must use `dop "yes"` with `allowed_formats` supporting `dsd64:2=dop` (176.4 kHz carrier) and `dsd128:2=dop` (352.8 kHz carrier); DSD256 exceeds 384 kHz and cannot be carried over DoP on stock kernel.
   - Must force **ReplayGain off**, **crossfade off**, **MixRamp off**, and **`mixer_type "null"`** (hardware attenuation on CS43131 registers is safe for DoP; software attenuation breaks markers).
4. **Output gating**:
   - Gate DoP strictly to internal DAC (`hw:0,3`). **Never** send DoP to `disc_bt` (resampled 48 kHz A2DP), `disc_spdif` (receiver compatibility unknown, `mixer_type "software"`), or `disc_usb` (unprobed external DACs, `mixer_type "software"`).

Note: **Native DSD** is hardware/kernel-limited on the stock 4.4 kernel (only PCM I2S modes 0/1 exist; CS43131 silicon supports DSD natively, and mainline Linux 7.4 has experimental `cs43130` DSD hooks, untested).

## 3. High/Low Gain Investigation Plan (Stock V2.57 / V2.73)

### Current Gap
- `src/discd/cs43131_ioctl.h` exposes **no gain ioctl** (only `HEALTH_CHECK`, `SET_BITSIZE`, `MUTE_ALL`, `UNMUTE_ALL`, `LOW_POWER`, `POWER_DOWN`, `SET_VOL_A/B`, `SET_SRATE`, `SET_MODE`, `SET_FILTER`, `SET_DRE`).
- `discd.c` implements volume purely via 0.5 dB attenuation registers (`0x00` = 0 dB max, `0xFF` = mute) scaled by `audio.dac_range` (30–120 dB) and `audio.vol_max` (10–100%).

### Safe Investigation Steps (No Device Writes Required First)
1. **Static analysis of stock `mq_player` / DAC library (from owner's official V2.57/V2.73 rootfs cache)**:
   - Search `mq_player` symbols/strings for `"gain"`, `"high_gain"`, `"low_gain"`, `/dev/cs43131`, and I2C writes to `0x30` / `0x32`.
   - Determine whether stock "High / Low Gain" is:
     - (a) A **software volume table offset** (e.g., capping max register attenuation at `-6 dB` / `-12 dB` in low gain — purely implementable in `discd` via `vol_att_cdb()` with zero new kernel ioctl!),
     - (b) A **CS43131 register write** (e.g., analog output full-scale `HP_OUT` / `CLASS_H_CTL` / `DACA_VOL` / `DACB_VOL` setting) via an undocumented ioctl or raw I2C write, or
     - (c) A **GPIO-switched analog gain/attenuator stage** outside the DAC (check GPIO pin dumps vs `docs/HARDWARE.md`, where `PB24` is noted as open/unknown).
2. **Read-only register diff on stock firmware (when authorized)**:
   - Toggle Low/High Gain in stock UI with **headphones unplugged** and dump CS43131 I2C registers on bus 3 (`0x30`, `0x32`) plus GPIO states.
3. **Implementation & verification**:
   - If (a): implement as a configurable offset in `discd` / `settings_schema.c` (`audio.gain`).
   - If (b): add verified ioctl or register helper behind `dac_ops`, keeping fail-closed defaults and updating `scripts/device/filtertest.sh`-style readback verification.
   - If (c): confirm electrical safety and pop behavior before toggling any unknown GPIO (never guess GPIO outputs blindly).
