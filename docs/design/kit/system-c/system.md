# C — Neon Disk

## Design premise
A nocturnal listening instrument: the circular display behaves like a luminous audio disc suspended in a dark field. Concentric arcs, prismatic waveform segments and radial tick marks carry motion. Track and navigation labels stay calm, high contrast and anchored to center so energy never obscures controls. Unlike a conventional album-card screen, navigation is an orbit and artwork becomes a glowing disc.

## Semantic palette
| Token | Value | Role |
|---|---|---|
| field | #090B18 | Deep blue-black viewport |
| field-raised | #11152A | Surface behind controls |
| field-edge | #252B47 | Quiet separators |
| ink | #F4F5FF | Primary text |
| ink-secondary | #B6BAD2 | Secondary metadata |
| ink-muted | #7D84A6 | Inactive labels |
| signal-cyan | #62F6EA | Active state, seek, selected focus |
| signal-violet | #A68BFF | Ambient spectral accent |
| signal-magenta | #FC73D2 | Motion / waveform accent |
| art-coral | #E88476 | Soft Tides sun |
| art-ivory | #F3E8D7 | Tide disc |
| art-teal | #397F79 | Horizon bands |
| ok | #78E5B5 | Confirmed action |
| disabled | #525872 | Disabled control |
| focus-ring | #B9FFF7 | Keyboard / focus outline |

Reserve violet and magenta for artwork-adjacent light. Do not put glowing colors behind small text. Text contrast target: 4.5:1 for labels; icon-only actions receive visible focus/pressed cues and a nearby name.

## Typography
Use Arial, Segoe UI, Noto Sans CJK JP, sans-serif for predictable host fallback and CJK coverage. Scale: display 22/26 px bold; screen title 17/21; track title 16/19; row title 12.5/15 semibold; body 12/16; secondary 10.5/13; instrumentation labels 9.5/12 uppercase with 1.2 px tracking. Keep CJK at 12 px or larger for essential content. Use tabular numerals for time where supported; avoid thin weights on-device.

## Spacing and circle geometry
Base increment 4 px; common gaps 8, 12 and 16 px. Compose around center (180,180). The outer viewport is a true circle clipped at radius 180; the safe circle is radius 156. Keep every essential label, target, focus outline and progress endpoint inside it. Typical controls are 44–52 px; transport play is 54 px. Arc marks may extend into the decorative 156–180 annulus only when they carry no essential information.

## Shape and icon language
Use orbital rings, clipped capsules, and cut-corner panels (6 px chamfer) instead of rounded consumer cards. Radius 12 for touch wells, 7 for compact metadata chips, 2 for instrument markers. Stroke 1.5 px inactive / 2.5 px active. Icons use open monoline geometry, 2 px strokes and rounded caps; avoid text-symbol glyphs. Pair ambiguous actions with labels. Audio bars are discrete rounded rectangles rather than a continuous flashing spectrum.

## Components and states
- Carousel: one selected central destination with two dim orbital neighbours; swipe or left/right key changes one stop. Selected stop uses cyan ring, full-opacity label and visible name; neighbours remain readable.
- Transport: circular wells; play/pause gets the largest 54 px cyan outline. Previous/next are 44 px. Pressed state fills the well with cyan at 14% opacity and tightens glow; focus is immediate. Disabled state lowers contrast but preserves outline.
- Progress: 3 px track with a 10 px thumb, elapsed/total time on either side; show a 44 px touch zone around the thumb. Seek preview is violet, committed progress cyan.
- Library rows: type-led strips rather than stacked cards; 30 px row with 12.5 px title and secondary artist/album/time. Active row gains a 2 px cyan rail and tiny disc marker.
- Artwork: preserve one square Soft Tides illustration (coral sun, ivory tide disc, teal horizon bands). Surround it with a separate spectral halo; keep the artwork itself unaltered across screens. Artwork Focus enlarges it and suppresses nonessential labels.
- Navigation: circular home carousel; screen-local back arrow in a top-left safe quadrant. Selected location uses words plus a ring, not color alone.

## Motion language
- Carousel settle: 260 ms, cubic-out (0.16,1,0.3,1); short drag follows the finger, then snaps to the nearest stop.
- Ring progress on track change: 360 ms, cubic-in-out (0.65,0,0.35,1); user seek remains direct.
- Press response: 90 ms, cubic-out; focus outline appears immediately.
- Artwork Focus open/close: 220 ms, ease-out; art scales 0.92→1 while halo opacity moves 0→1. Back reverses the path.
- Waveform accent: at most 3 discrete bars at 1.2–1.8 s, paused when playback stops or reduced motion is requested.
- Reduced motion: remove halo pulsing and scale transitions, keep immediate selection changes and static rings.

## Accessibility, rendering and limits
Protect the circular edge: test text, hit areas and focus rings against radius 156. Essential targets 44×44 px minimum. Keep body labels at 12 px or larger, secondary labels at 10.5 px, and never put text over a moving waveform. Use shape, label and brightness together to indicate state. Limit simultaneous glows to one active ring and one soft halo; no full-screen blur, particles, raster textures or shader assumption. SVG gradients are preview-only; LVGL translation should prefer a few solid colors and static arcs unless target performance permits gradients. Font availability is unverified.