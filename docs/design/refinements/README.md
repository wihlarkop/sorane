# Sorane Design Refinements: D2, E2, DE Hybrid

This design-only continuation refines the owner-shortlisted Tokyo Editorial and Warm Analog directions. It contains three parallel review candidates and twelve editable SVG screen mockups. No candidate is selected.

## Review

- Open the local gallery at [`gallery/index.html`](gallery/index.html).
- Use the screen filters to compare Home, Now Playing, Library and Artwork Focus across all three directions.
- Each circular screen links to its editable SVG. Token, type, component and motion comparisons appear below the screens.
- Shared data: Still Between — Mira Sol — *Soft Tides* — 1:42 / 4:32; six identical Library tracks are listed in the gallery.

## Candidate files

- D2 system: [`kit/d2/system.md`](kit/d2/system.md); mockups: [`mockups/d2/`](mockups/d2/)
- E2 system: [`kit/e2/system.md`](kit/e2/system.md); mockups: [`mockups/e2/`](mockups/e2/)
- DE Hybrid system: [`kit/de-hybrid/system.md`](kit/de-hybrid/system.md); mockups: [`mockups/de-hybrid/`](mockups/de-hybrid/)
- Motion and gesture behavior is documented per system. The review gallery includes illustrative, non-interactive motion previews.
- Figma status and import notes: [`figma-handoff.md`](figma-handoff.md).

## Windows

From PowerShell on Windows (this worktree is isolated under the temporary design directory):

```powershell
Start-Process 'C:\Users\Edo\AppData\Local\Temp\sorane-design-exploration-20261117\integrator\docs\design\refinements\gallery\index.html'
```

The gallery uses only local HTML, CSS, JavaScript, and SVG and needs no backend. The font stylesheet has a system-font fallback; a network connection may be used by the browser to load the optional DM Sans and Playfair Display web fonts.

## Review state

Owner visual review: **PENDING**. These are design artifacts and editable vectors, not LVGL production UI. No application build, firmware/device check, or production integration is part of this package.
