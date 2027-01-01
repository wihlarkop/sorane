---
title: Features
description: Complete feature guide for Sorane firmware — themes, audio DSP, discovery tools, utilities, and Wi-Fi apps.
---

Sorane builds a rich, cohesive listening experience around the FiiO Snowsky Disc's `360x360` round display and `117.5 MiB` RAM envelope.

## Themes & Visuals

- **Open Sky** — Default UI with Bayer `8x8` dithered RGB565 sky gradients, frosted glass cards, straight single-column lists (Songs first, evenly spaced A–Z jump strip), 9-row Settings, 2-step first-run welcome, and animated Concept A2 boot/shutdown splashes.
- **Living Open Sky** — Adaptive sky gradients across the day, personal accent colors, and A–B / Mark loop controls tuned to avoid overlapping the status clock.
- **Vinyl Deck** — Spinning vinyl platter and tonearm Now Playing view with tactile circular album art.
- **Chrono Minimal** — High-contrast typographic clock and minimal playback controls for distraction-free listening.
- **Retro Cassette Deck** — Dual-reel cassette transport animation with a classic track metadata window.
- **USB DAC Screen** — Upgraded audiophile USB DAC view that automatically detects `3.5 mm` single-ended and `4.4 mm` balanced outputs.
- **GIF Saver** — Animated GIF idle screensaver reading lightweight GIFs from `CustomCover` on your microSD card (alongside the built-in **Constellation Clock** screensaver).
- **Audio Ring / VU** — Circular spectrum ring and stereo VU level visualizers tailored to the round display.

## Audio & DSP

- **Safe Volume Handoff** — Automatically protects your ears when switching between wired outputs and Bluetooth devices.
- **Simple 3-Point EQ & Advanced EQ** — Bass / Vocal / Treble controls with hold A/B compare, plus 10-band graphic EQ, 20-band parametric EQ, and AutoEQ preset support.
- **Crossfeed & Night Mode DSP** — Optional headphone crossfeed and dynamic night-listening comfort curve inside Audio settings.
- **CS43131 DAC Filter Fix** — Includes the upstream `discfw` register mapping fix (`1efa0e9`) so all 6 DAC filters apply accurately.

## Listening, Discovery & Utilities

- **Focus Timer** — Focus / Study Timer with Keep and Auto screen modes.
- **Sleep Sanctuary** — Ambient sleep tools (alongside the Sunset sleep timer on the lock screen).
- **Desk Clock** — Dedicated bedside / desk clock view for the round screen.
- **Album Roulette** — Spin-style dial for rediscovering albums across your library.
- **Album Booklet** — Built-in album booklet reader accessible directly from the Now Playing menu.
- **Sorane Wrapped** — On-device listening summary highlighting your top habits and plays.
- **Smart Playlists** — Automated playlist generator built right on the player.
- **Scrobbler** — Offline listening log and scrobble export without blocking playback.
- **Golden Ears** — Built-in ear-training EQ quiz.
- **On-Device Backup** — Back up settings and export `.m3u8` playlists directly to your microSD card (keeps up to 10 backups).
- **Diagnostics** — System Diagnostics screen for checking hardware, storage, and runtime health.

## Wi-Fi & Browser Features

- **On-Device Check for Updates** — Fail-closed Ed25519-verified OTA updates directly from `Settings -> About -> Version`.
- **Pocket Radio** — Internet radio player over Wi-Fi with favorites.
- **Web Remote** — Local Wi-Fi browser remote to control playback, browse the queue, and adjust volume from a phone or desktop.
- **Lyric Studio** — Built-in / browser-assisted lyrics editor for timing and refining `.lrc` synced lyrics.
- **DiscWeb Drop** — Wireless local file drop uploader over Wi-Fi so you can send tracks or covers without pulling the microSD card.
