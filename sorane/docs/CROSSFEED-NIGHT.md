# Crossfeed & Night Mode (`disc_fx`)

Optional, low-CPU, double-precision DSP stages added inside `libasound_module_pcm_disc_eq.so` (`src/discd/disc_fx.h` + minimal hooks in `src/discd/disc_eq.c`). Both default to **Off (`0`)** with bit-exact bypass and zero audio coloration.

- **Branch:** `wihlarkop/v116-crossfeed-night`
- **Status:** Implemented (coding only — host tests, Buildroot build, and real-device listening/CPU checks are pending; see Section 6).
- **DAC safety:** Strictly inside `disc_eq`; `/dev/cs43131`, `/dev/cs43131c`, and `src/discd/disc_hook.c` are untouched.

## 1. Settings & Live Reload Flow

| Key | Type | Values | Default | Page |
|---|---|---|---|---|
| `audio.crossfeed` | `enum` | `0=Off`, `1=Subtle`, `2=Standard`, `3=Strong` | `0` | `audio` |
| `audio.night_mode` | `enum` | `0=Off`, `1=Gentle`, `2=Strong` | `0` | `audio` |

Propagation mirrors the existing `eq.*` runtime-file mechanism without changing `src/common/eq.c` or the AutoEQ preset format:

1. `src/common/settings_schema.c` registers both keys on page `"audio"`. `src/discui/scr_settings.c` renders them automatically in **Settings -> Audio**, using `tr()` (mirrored in `src/discui/lang/id.tsv`).
2. `src/discsys/eq.c` adds `eq_fx_apply()`, called at startup from `eq_init()` and on setting changes from `src/discsys/cfg.c`. It writes `crossfeed=<0..3>\nnight_mode=<0..2>\n` atomically to `disc_run_path("fx")` (`/run/discfw/fx`, tmpfs) via `eq_write_atomic()` (`disc_write_atomic()`: write `.new`, `fsync`, atomic `rename`, directory `fsync`), skipping rewrites when unchanged.
3. `src/discd/disc_eq.c` checks `/run/discfw/fx` via `stat()` + `open(..., O_RDONLY | O_CLOEXEC)`/`read()`/`close()` into a 64-byte stack buffer (zero `malloc`, zero `stdio`, zero locks, zero logging) on `hw_params`, `init`, and the existing `CHECKS_PER_S = 20` Hz poll in `eq_transfer()`. Changes are parsed strictly by `disc_fx_parse_kv()` and clamped to valid preset ranges.

When `audio.crossfeed == 0` and `audio.night_mode == 0` (and any fade-out ramp has finished), `disc_fx_bypass()` returns `true` and `eq_transfer()` delegates directly to `eq_dsp_run()`. When both EQ and FX are active, `eq_transfer()` pipes `256`-frame chunks through a `2 KiB` stack scratch buffer so `dst_areas` is never read back (safe on uncached/WC slave buffers).

## 2. Signal Order

```
PCM input -> EQ (eq_dsp_run) -> Crossfeed -> Night Mode -> [-1, +1] clamp -> PCM output
```

Running FX after EQ ensures headphone/IEM EQ is applied before stereo crossfeed shaping, and Night Mode's envelope follower and peak ceiling limiter sit last before quantization so EQ boosts or crossfeed summing cannot bypass the ceiling.

**Future DoP note:** Per `sorane/docs/DSD-AND-GAIN-PLAN.md`, DoP is not enabled in this baseline. When DoP is added later, `disc_eq` **must** hard-bypass both `eq_dsp_run()` and `disc_fx_run()` whenever DoP is active.

## 3. Crossfeed (Bauer/BS2B-Inspired Natural Headphone Stage)

Crossfeed uses a complementary 1st-order M/S low-frequency cross-feed filter (2 state variables total, one per channel):

- Let `F = 10^(-feed_db / 20)` and `alpha = F / (1 + F)` (clamped to `[0, 0.45]`).
- One-pole low-pass coefficient (computed with `expm1` to avoid cancellation at 352.8/384 kHz):
  - `b0 = -expm1(-2 * pi * fc / fs)`
  - `lp_L += b0 * (L - lp_L)`
  - `lp_R += b0 * (R - lp_R)`
- Output with headroom trim `g = 10^(headroom_db / 20)`:
  - `L_out = (L + alpha * (lp_R - lp_L)) * g`
  - `R_out = (R - alpha * (lp_R - lp_L)) * g`

### Why this topology
- **Exact Mid flatness:** For center-panned content (`L == R`), `lp_R - lp_L == 0` — zero tonal tilt, zero bass bloat, zero phase shift across 0 Hz to Nyquist.
- **Smooth Side shelf:** Equivalent to gently attenuating sub-`fc` stereo width (`1 - 2 * alpha` at DC) while preserving treble spatial cues.
- **Low-CPU & unconditionally stable:** Single pole `p = 1 - b0` lies strictly in `(0, 1)` for every sample rate.
- **Mono no-op:** When `channels == 1`, `disc_fx_cf_bypass()` is always `true` (neither cross-feed nor headroom trim is applied).

### Presets

| Preset | Label | `fc` | `feed_db` | `alpha` | Low-freq side reduction | Headroom trim | Reference character |
|---|---|---|---|---|---|---|---|
| `0` | Off | — | — | `0` | `0 dB` | `0 dB` | Bit-exact bypass |
| `1` | Subtle | `650 Hz` | `9.5 dB` | `0.2509` | `-6.0 dB` | `-0.5 dB` | Gentle IEM / Meier-like |
| `2` | Standard | `700 Hz` | `6.0 dB` | `0.3339` | `-9.6 dB` | `-1.0 dB` | Balanced / Chu Moy-like |
| `3` | Strong | `700 Hz` | `4.5 dB` | `0.3732` | `-11.9 dB` | `-1.5 dB` | Warm / BS2B default-like |

Worst-case steady-state gain for both in-phase and anti-phase sinusoids is `<= 1.0`; extreme instantaneous opposite-phase square jumps are caught by headroom trim plus the final `[-1.0, +1.0]` clamp.

## 4. Night Mode (Stereo-Linked Soft-Knee Compressor + Peak Ceiling)

Night Mode brings quiet passages up slightly and smoothly attenuates sudden loud peaks without altering stereo imaging:

1. **Stereo-linked power detector:** `peak = max(|L|, |R|)` (or `|L|` on mono); squared energy `sq = peak * peak` drives an asymmetric 1-pole envelope `env` (`tau_att` rising, `tau_rel` falling).
2. **Control-rate gain computer (~4 kHz):** To keep CPU usage low on XBurst2 even at 352.8/384 kHz, `log10()` and `pow()` run once every `ctrl_len = clamp(round(fs / 4000), 1, 64)` frames (`11` at 44.1 kHz, `12` at 48 kHz, `48` at 192 kHz, `64` at 352.8/384 kHz):
   - `level_db = 10 * log10(max(env, 1e-12))`
   - Quadratic `C^1`-smooth soft knee around `thresh_db` with width `knee_db` and slope `1/ratio - 1`:
     - `x = level_db - thresh_db`
     - Below `-knee_db/2`: `gr_db = 0`
     - Inside `(-knee_db/2, +knee_db/2)`: `gr_db = slope * (x + knee_db/2)^2 / (2 * knee_db)`
     - Above `+knee_db/2`: `gr_db = slope * x`
   - Linear makeup target `tgt = clamp(10^((gr_db + makeup_db) / 20), 0.0625, 4.0)` smoothed through an 8 ms control-rate 1-pole filter and linearly interpolated per sample across `ctrl_len`.
3. **Per-sample peak ceiling limiter (`-1.0 dBFS`):** Checks `peak * g_comp * g_lim > ceil` every sample (no `log10`/`pow`). Cuts `g_lim = ceil / (peak * g_comp)` instantaneously on overshoot and recovers smoothly with an `80 ms` 1-pole release.
4. **Wet/dry blend:** `g_eff = 1.0 + nm_mix * (g_comp * g_lim - 1.0)` applied identically to `L` and `R`.

### Presets

| Preset | Label | Threshold | Ratio | Knee | Makeup | Attack | Release | Ceiling |
|---|---|---|---|---|---|---|---|---|
| `0` | Off | — | — | — | — | — | — | — |
| `1` | Gentle | `-18 dBFS` | `2.5:1` | `10 dB` | `+3.0 dB` | `15 ms` | `250 ms` | `-1.0 dBFS` |
| `2` | Strong | `-24 dBFS` | `4.0:1` | `12 dB` | `+5.0 dB` | `10 ms` | `300 ms` | `-1.0 dBFS` |

## 5. Sample Rates, Anti-Pop Ramping & Numerical Safety

- **Sample-rate bounds:** `fs` is clamped to `[8000, 768000]` Hz (covers all Disc PCM rates `32 kHz` – `384 kHz`, including DSD64-converted `352.8 kHz` PCM). Crossfeed `fc` is clamped to `[20, 0.45 * fs]` Hz. All 1-pole coefficients use `-expm1(...)` clamped to `[0, 1]`.
- **Anti-pop transitions:**
  - Live preset toggles ramp `cf_cur`, `cf_gain_cur`, and `nm_mix_cur` linearly over `10 ms` (`ramp_len` clamped to `[16, 8192]` samples). When ramping to `Off`, state clears cleanly only after the ramp reaches `0`/`1`.
  - Stream rate/channel change (`hw_params`) preserves requested preset IDs, recomputes coefficients, and calls `disc_fx_reset()`.
  - Stream start/prepare (`init`) resets filter/envelope/limiter state cleanly.
- **Numerical safety:**
  - Non-finite values (`NaN`/`Inf`) are sanitized to `0.0` on input, state, and output.
  - Denormals below `1e-20` in `cf_lp[]` and `nm_env` are flushed to `0.0` once per block.
  - Quantization clamps symmetrically to exact format bounds (`S16_LE`: `[-32768, 32767]` with TPDF dither matching `eq.c`; `S24_LE` & `S24_3LE`: `[-8388608, 8388607]` with unsigned byte packing; `S32_LE`: `[-2147483648, 2147483647]`).

## 6. Merge Friendliness with `v1.9`

All new DSP logic lives in a standalone header (`src/discd/disc_fx.h`). Changes to `src/discd/disc_eq.c` are limited to:
- `#include "disc_fx.h"`, `<errno.h>`, `<fcntl.h>`, `<unistd.h>`
- FX fields + `reload_fx()` helper
- Branching in `eq_transfer()` + `disc_fx_init()`/`disc_fx_reset()` calls in `eq_hw_params()`/`eq_init()`/`disc_eq` constructor

Merging `v1.9`'s `disc_eq.c` changes requires keeping the two FX calls and `eq_transfer()` dispatch block intact; no changes were made to `src/common/eq.c` or `src/common/include/disc/eq.h`.

## 7. Pending Verification (Not Run in This Coding-Only Branch)

1. **Host tests (Linux/Docker or GitHub Actions `.github/workflows/test.yml`):**
   - `scripts/host-test --container` (verifies `settings_schema.c`, `test_settings`, `test_missing`, and `disc_eq` build with `-Wall -Wextra`)
   - Add/run a dedicated host DSP test against `src/discd/disc_fx.h` covering:
     - Bit-exact bypass when `cf == 0 && nm == 0` (all formats: `S16_LE`, `S24_LE`, `S24_3LE`, `S32_LE`)
     - Mono no-op for Crossfeed presets `1..3`
     - Impulse / sine response: center-panned (`L == R`) flatness vs hard-panned / anti-phase low-frequency side reduction across `32 kHz` – `384 kHz`
     - Night Mode soft-knee transfer curve, stereo linking (`L/R` ratio preserved), `-1.0 dBFS` ceiling against sudden `0 dBFS` bursts, no pumping on slow music envelope
     - `INT16_MIN` / `INT32_MIN` / `NaN` / `Inf` / denormal safety
     - Live toggle ramp smoothness (no single-sample step click on `0 <-> 3` and `0 <-> 2`)
     - `disc_fx_parse_kv()` edge cases (missing keys, `\r\n`, out-of-range values, garbage)
2. **Buildroot CI build (`.github/workflows/build.yml`, manual `workflow_dispatch`):**
   - Verify `libasound_module_pcm_disc_eq.so`, `discsys`, `libdisc.a`, and `discui` compile cleanly for MIPS32r5 + FP64 + NaN2008 + uClibc-ng and pass `check-abi.sh`.
3. **Real-device checks (only after owner approval):**
   - Confirm `/run/discfw/fx` updates live when changing Settings -> Audio -> Crossfeed / Night mode.
   - Listening checks for pops/clicks on toggle, track skip, rate change (`44.1 kHz` -> `96 kHz` -> `192 kHz` -> `352.8/384 kHz`), and mono tracks.
   - CPU load (`top` / `mpd` thread %) with Crossfeed + Night Mode active alone and combined with 30-band EQ at `44.1 kHz`, `192 kHz`, and `384 kHz`.
