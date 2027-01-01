---
title: Showcase & Capture Guide
description: Viewing screenshots and assembling promo GIFs/WebM clips from UI harness frames.
---

Visit the [Showcase Gallery](/showcase/) to view current screenshots of the Open Sky UI and Companion Flasher.

## Capturing & assembling promo animations

Once the Docker UI test harness generates PNG frames, you can assemble them into optimized GIF and WebM clips using `sorane/site/scripts/make-showcase.sh` (requires `ffmpeg`):

```sh
sh sorane/site/scripts/make-showcase.sh <frames_dir> <output_prefix> [fps]
```

For example:

```sh
sh sorane/site/scripts/make-showcase.sh output/ui-frames sorane/site/public/img/opensky-tour 12
```

This generates:

- `<output_prefix>.gif` — Two-pass palette-optimized `360x360` looping GIF.
- `<output_prefix>.webm` — Lightweight VP9 WebM clip for modern browsers.
