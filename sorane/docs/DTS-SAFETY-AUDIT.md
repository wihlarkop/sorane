# DTS-CD Safety Audit & DAC Filter Verification

Baseline audited: `discfw` commit `ce6f658` (branch `next`, read-only audit of `mpd-run`, `asound.conf`, `disc_defconfig`, `src/discd/*`, `src/common/eq.c`).

> **CRITICAL SAFETY WARNING**: Never wear earphones or IEMs while testing DTS-CD files, unverified DTS-14/16 sync detection, or DoP paths. A compressed DTS bitstream played as raw PCM outputs near-0 dBFS broadband white-noise-like energy that can cause immediate hearing damage and driver failure.

## 1. Exact DTS-CD-in-WAV/FLAC/CUE Hazard

In `configs/disc_defconfig`:
- Line 77: `BR2_PACKAGE_FFMPEG_DECODERS` allow-list omits `dca`.
- Line 79: `BR2_PACKAGE_FFMPEG_DEMUXERS` allow-list omits `dts`.
- Lines 31–32: `BR2_PACKAGE_MPD_FLAC=y` and `BR2_PACKAGE_MPD_LIBSNDFILE=y` are enabled.

Because of this:
1. Standalone `.dts` files fail to decode (safe refusal — no decoder registered).
2. **DTS-CD streams wrapped inside 16-bit 44.1 kHz stereo WAV, FLAC, AIFF, or CUE/BIN images** are accepted by `libsndfile` / `FLAC` as ordinary linear PCM (`S16_LE`).
3. `board/disc/rootfs-overlay/usr/libexec/discfw/mpd-run` line 76 converts them via `format "*:32:2"` into `S32_LE` stereo PCM and sends the raw compressed bitstream straight through `disc_eq` → `disc_dac` (`hw:0,3`) → 2× CS43131 DAC.
4. Result: **full-scale harsh static/white noise** at the current hardware volume level.

### Bitstream Signatures Detected by `src/sorane/dts_detect.{h,c}`

| Format | Sync / Preamble | Header & Framing Rules | Typical Stride |
|---|---|---|---|
| DTS-16 BE | `7F FE 80 01` | ETSI TS 102 114: `FTYPE=1`, `SHORT=31`, `NBLKS=5..127`, `FSIZE=95..16383`, valid `SFREQ` code | `FSIZE+1` (aligned 1/2/4) or `(NBLKS+1)*128` |
| DTS-16 LE | `FE 7F 01 80` | Byte-swapped 16-bit words; same core header checks | same as above |
| DTS-14 BE | `1F FF E8 00 07 Fx` | 5× 14-bit sign-extended words; `FTYPE=1`, `SHORT=31`, valid `NBLKS`/`FSIZE`/`SFREQ` | `(NBLKS+1)*128` (2048/4096 B) or packed 14→16 |
| DTS-14 LE | `FF 1F 00 E8 Fx 07` | Little-endian 14-bit sign-extended words (e.g. `0x07F0`/`0x07F1`); same core header checks | same as above |
| IEC 61937 BE | `F8 72 4E 1F` + `Pc` + `Pd` | Reserved `Pc[6:5]==0`, type `0x0B` (I), `0x0C` (II), `0x0D` (III), `0 < Pd <= (stride-8)*8` | 2048 / 4096 / 8192 B |
| IEC 61937 LE | `72 F8 1F 4E` + `Pc` + `Pd` | Same checks with LE 16-bit words | 2048 / 4096 / 8192 B |

Note on `0x07F0` vs `0x07F1`: for normal DTS-CD frames (`FTYPE=1`, `SHORT=31`), bits `3..0` of word 2 carry `CPF` and `NBLKS[6:4]`, so `NBLKS=15` (512 samples) gives `0x07F0` (`0x07F8` if `CPF=1`) and `NBLKS=31` (1024 samples) gives `0x07F1` (`0x07F9` if `CPF=1`). Masking `(w2 & 0xFFF0) == 0x07F0` covers all of them cleanly.

### False-Positive Safeguards
- Pure C99/C11, zero heap allocation, zero external dependencies (`<stdbool.h>`, `<stddef.h>`, `<stdint.h>` only).
- Requires **`min_frames >= 3`** consecutive valid sync words (clamped to `>= 2` in `sor_dts_init_ex`) spaced at the **exact same** stride and format kind before returning `SOR_DTS_DETECTED`.
- Validates ETSI core header invariants (`FTYPE`, `SHORT`, `NBLKS`, `FSIZE`, `SFREQ` table) and 14-bit sign-extension bits (or IEC 61937 reserved bits and `Pd` payload bit bounds).
- Tracks up to 16 simultaneous hypotheses (`SOR_DTS_MAX_CANDS`) so a stray sync word never blocks detection of a real DTS stream immediately following it, and expires stale hypotheses automatically.
- Streaming-invariant rolling window (`SOR_DTS_WIN_LEN = 12`) plus `sor_dts_finish()` for exact EOF boundaries; safe against truncated WAV headers and arbitrary chunk splits.

## 2. Recommended Integration Points (Defense in Depth)

1. **UI / `libsorane` pre-flight check (primary refusal before playback)**:
   - On play/enqueue of `.wav`, `.flac`, `.aiff`, `.aifc`, or `.cue` targets, read the first 32–64 KiB of decoded PCM16 stereo (or RIFF `data` chunk via `sor_dts_scan_pcm16_le()`) and refuse playback with a clear user-facing message (`"DTS-CD stream not supported (blocked for safety)"`).
   - Note: 3 frames of 4096 B (DTS-14 1024-sample) = 12 KiB; 3 frames of IEC 61937 Type III = 24 KiB; scanning 32 KiB handles all standard formats in a single read.
2. **ALSA / `disc_eq` runtime safety gate (future, optional)**:
   - `src/discd/disc_eq.c` already sees every audio stream on `disc`, `disc_spdif`, `disc_bt`, and `disc_usb` inside `eq_transfer()`.
   - Because `mpd-run` currently forces `S32_LE` on `disc` (`format "*:32:2"`), a runtime ALSA check must either run before `S16->S32` widening (inside MPD) or down-shift the top 16 bits of `S32_LE` samples where the lower 16 bits are zero. Do **not** rely solely on `disc_eq` without testing; pre-flight refusal before opening the DAC is strictly safer.
3. **Standalone `.dts` files vs DTS-CD**:
   - Adding FFmpeg `dca` decoder + `dts` demuxer in `configs/disc_defconfig` is a **separate, low-risk option** for standalone `.dts` files (MPD decodes via FFmpeg and downmixes 5.1→2.0 PCM).
   - DTS-CD-in-WAV/FLAC/CUE remains **blocked/refused** unless a dedicated stream-probing decoder wrapper safely routes confirmed DTS-CD streams to `dca` instead of raw PCM output.

## 3. DAC Filter Fix Verification (`1efa0e9` at `ce6f658`)

Verified in `src/discd/dac_ioctl.c` (lines 65–82) at commit `ce6f658`:
- **Fixed**: Commit `1efa0e9` ("add wideband filter on mainline kernel") replaced the buggy raw enum-index passthrough (`return set_u8(..., filter, ...)`, shipped in `discfw 1.0.2`) with the explicit register lookup table:
  ```c
  static const uint8_t pcm_filt_opt[] = {
      [CS43131_FILTER_FAST_LL]     = 0x00,
      [CS43131_FILTER_SLOW_LL]     = 0x80,
      [CS43131_FILTER_SLOW_PC]     = 0xc0,
      [CS43131_FILTER_FAST_PC]     = 0x40,
      [CS43131_FILTER_NOS]         = 0x20,
      [CS43131_FILTER_WIDEBAND_FF] = 0x02,
  };
  ```
- `.init_filter` was also corrected from raw `2` to `CS43131_FILTER_WIDEBAND_FF` (matching the stock driver's init write of register byte `0x02`).
- **Remaining caveat**: on the stock 4.4 kernel, `0x02` is fast-low-latency + high-pass filter, **not** the CS43131 wideband flatness bit `0x04` (only mainline `dac_alsa.c` sets `PCM Wideband Flatness`).
- **DRE caveat**: `ioctl_dre()` (lines 75–78) writes `CS43131_SET_DRE` only to `fda` (`/dev/cs43131`, chip A). Verify whether both chips update using `scripts/device/dretest.sh` (headphones disconnected!).

## 4. Safe Verification Protocol (Zero Earphone Risk)

1. **Host unit tests first**: compile and run `src/sorane/test_dts_detect.c` covering DTS-16 BE/LE, DTS-14 BE/LE, IEC 61937 Type I/II/III BE/LE, stray single syncs, silence, sine waves, WAV wrapper, and truncated buffers.
2. **MPD null-output / file-sink verification**: configure a temporary MPD output with `type "null"` or `type "recorder"` / WAV file sink on host or device (with internal DAC unrouted or `discctl off`) and inspect peak/RMS levels and UI refusal logs before any hardware audio output.
3. **Hardware check (if ever required for audio path verification)**:
   - Physically **unplug all headphones/IEMs** from both 3.5 mm and 4.4 mm jacks.
   - Set volume to minimum (`discfw` / `discctl vol 0xff` or <= 5%) before enabling output.
   - Measure output on a dummy load + oscilloscope, or record `hw:0,3` / verify with `scripts/device/filtertest.sh` and `dretest.sh` (which play silence and inspect I2C registers directly).
