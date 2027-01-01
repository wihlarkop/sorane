---
title: Audio, EQ & DAC
description: MPD playback engine, outputs, 3-point Simple EQ, 10/20-band EQ, Crossfeed & Night Mode DSP, and Safe Volume Handoff.
---

## Playback & Outputs

Built on the proven `discfw` `1.0.2+` (commit `ce6f658`) audio stack running under the FiiO stock Linux `4.4.94` kernel:

- **MPD playback:** Gapless playback, ReplayGain, 5 play orders, resume after power-on, Crossfade, and MixRamp.
- **Outputs:** `3.5 mm` single-ended, `4.4 mm` balanced, S/PDIF over `3.5 mm` (bit-perfect at 100%), external USB DACs, and Bluetooth headphones/receivers.
- **USB DAC audiophile screen:** Auto-detects `3.5 mm` and `4.4 mm` balanced outputs and displays live signal information.
- **DAC filter fix (`1efa0e9`):** Includes the upstream register mapping fix so all 6 CS43131 DAC filter options select their intended filter.
- **Bluetooth:** SBC (up to XQ+), AAC, aptX, aptX HD, LDAC, and **Absolute Volume ON by default**.
- **Safe Volume Handoff:** Automatically guards against sudden volume jumps when switching between wired outputs and Bluetooth devices.

## Equalizer & DSP

- **Simple 3-point EQ:** **Bass / Vocal / Treble** controls with **hold A/B** (`Flat`) compare.
- **Advanced EQ:** 10-band graphic EQ, 20-band parametric EQ, AutoEQ preset support, and per-output / per-headphone preset binding.
- **Crossfeed & Night Mode DSP:** Optional headphone crossfeed for more natural stereo imaging and Night Mode dynamic comfort curve inside Audio settings.
- **Scrobbler:** Offline listening log and scrobble export without blocking playback.
- **Golden Ears:** Built-in ear-training EQ quiz.

## Deferred items

- **DSD / DoP playback** and **Beam (Cast/AirPlay sender)** are deferred past the current baseline.
