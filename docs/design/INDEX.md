# Sorane Design — DESIGN-KIT-01

The approved baseline is **DE Hybrid / Editorial Dial Design System v1**. The v1 package is the frozen visual source of truth; the gesture-first screen set extends navigation and interaction coverage without changing those files.

## Current package

- [Approved foundations, tokens, components and five starting screens](v1/README.md)
- [Source route inventory and screen/state mapping](route-inventory.md)
- [Shared fictional content and design-only fixture extensions](content-fixture.md)
- [Motion, gestures and interaction contract](interaction-motion.md) (added with the complete screen package)
- [LVGL feasibility notes](lvgl-feasibility.md) (design handoff only)
- [Asset provenance](asset-provenance.md)
- [SHA-256 asset manifest](asset-manifest.json) (editable SVG inventory)
- [Consolidated review gallery](review/index.html) (added with the complete screen package)
- [Approved flat-list component contract](kit/flat-list-contract.md)
- [Flat list UX comparison](review/flat-list.html) (five preserved before/after examples)
- `mockups/playback/`, `mockups/library/`, `mockups/collections/`, and `mockups/shared/` contain the expanded editable screen/state SVGs.
- `mockups/shared/gesture-first-components.svg` and `gesture-first-icons.svg` show the current minimal controls and glyphs; the legacy v1 sheets remain preserved.
- `mockups/list-comparison/` contains the five native-resolution comparison screens, reusable row specimen, and diskOS research provenance. The original five before-side sources are retained in `archive/flat-list-before/`.

## Preserved explorations

[Archive index](archive/README.md) points to the unchanged A–F exploration, D2/E2/DE refinement package, and approved v1 sources. The earlier package files remain at their original relative paths so their own galleries and internal links continue to work.

## Scope and review state

Design artifact only. The current merged `main` dispatcher is the route authority; HUX PR #44 remains a separate Draft and is not modified here. Mockups do not claim implementation or LVGL/device acceptance. DE Hybrid + Flat List is the approved design direction; this expanded design package remains for independent exact-HEAD review and one consolidated owner visual acceptance. No merge, issue closure, or production implementation is part of this package.
