# Sorane Design System v1

**Primary direction:** DE Hybrid / Editorial Dial, officially selected by the owner in the current session. D2 and E2 remain supporting references. This package is design-only and stops at five representative screens pending owner approval.

## Review

- [Open the interactive local gallery](gallery/index.html).
- [Read the system foundations](system.md) and [semantic tokens](tokens.json).
- Five 360×360 editable SVGs: [`mockups/home.svg`](mockups/home.svg), [`mockups/now-playing.svg`](mockups/now-playing.svg), [`mockups/library.svg`](mockups/library.svg), [`mockups/artwork-focus.svg`](mockups/artwork-focus.svg), [`mockups/lyrics.svg`](mockups/lyrics.svg).
- Reusable assets: [icons](assets/icons.svg) and [component specimens](assets/components.svg).
- [Figma handoff status](figma-handoff.md).

The gallery has a clickable screen preview with a Home → Now Playing → Artwork Focus → Lyrics route, plus direct screen selection, token swatches and editable asset links. It uses local HTML/CSS/JavaScript/SVG only and needs no server or backend.

## Shared fictional content

Now Playing: **Still Between** — Mira Sol — *Soft Tides*, 1:42 / 4:32.

Library: Still Between — Mira Sol — Soft Tides — 4:32; Glasshouse — Keo Tan — Windowlight — 3:48; Paper Satellites — Juniper Vale — Paper Satellites — 5:02; Blue Hour — Mira Sol — Soft Tides — 3:55; Northbound — Keo Tan — Windowlight — 4:16; Foam Lines — Juniper Vale — Paper Satellites — 4:08.

No lyric fixture is supplied for Still Between, so the Lyrics mockup shows an unavailable state instead of invented song lyrics.

## Open on Windows

From PowerShell, open the gallery in this isolated design worktree:

```powershell
Start-Process 'C:\Users\Edo\AppData\Local\Temp\sorane-design-exploration-20261117\integrator\docs\design\v1\gallery\index.html'
```

No production LVGL files or app runtime are needed.

## Supporting reference package

- [D2 — Tokyo Editorial](../refinements/kit/d2/system.md)
- [E2 — Warm Analog](../refinements/kit/e2/system.md)
- [DE Hybrid exploration](../refinements/kit/de-hybrid/system.md)
- [Previous A–F gallery](../gallery/index.html)

The original A–F, D2, E2 and DE artifacts remain in their existing directories.

## Review state

Owner visual review: **PENDING**. No application implementation, PR, merge, issue update or expansion to the full 12-screen inventory is included.
