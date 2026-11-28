# Sorane changelog

Sorane's changes are tracked here separately from the preserved [diskOS release history](../CHANGELOG.md). This is a development log; entries in **Unreleased** do not constitute a public release.

## Unreleased

### Added

- Original Open Sky theme with Daylight and Night appearances, retained alongside the eight existing themes ([#58](https://github.com/wihlarkop/sorane/pull/58)).
- Open Sky Floating Player refinement with artwork focus and lightweight progress interpolation ([#59](https://github.com/wihlarkop/sorane/pull/59)).
- Home dashboard with fixed clock/status, seven-way shortcut carousel, and floating mini-player ([#60](https://github.com/wihlarkop/sorane/pull/60)).
- Open Sky screen refresh for screensaver, Library and Search, browsing and listening collections, and music Song Info ([#62](https://github.com/wihlarkop/sorane/pull/62)).

### Fixed and refined

- Touch-target spacing and Beam control alignment.
- Home carousel navigation, compact player safe area, and redundant Settings tile in Open Sky Apps.
- Library A–Z separation, direct Home shortcut back-navigation, Cover Flow metadata, and saver artwork.
- Search keyboard focus and Backspace, query lifecycle, mixed-script Song Info rendering, and metadata scroll reset on track change.

The owner accepted the reviewed screens and repair batches on a physical Disc (V2.57). See [roadmap #57](https://github.com/wihlarkop/sorane/issues/57) for remaining per-view and integrated regression coverage.

### Planned, not yet delivered

- Immersive Artwork & Lyrics ([#61](https://github.com/wihlarkop/sorane/issues/61)).
- Remaining Open Sky surfaces and customizable startup/shutdown animation ([#65](https://github.com/wihlarkop/sorane/issues/65)).
- Battery and startup-selection investigations ([#63](https://github.com/wihlarkop/sorane/issues/63), [#64](https://github.com/wihlarkop/sorane/issues/64)).

## Foundation

Sorane builds on diskOS v1.2.3 at [upstream commit 4f04976248dcd73c78d77a3d5b3c73307e6a3c51](https://github.com/b0hemia/diskOS/tree/4f04976248dcd73c78d77a3d5b3c73307e6a3c51). Its original features, author and third-party credits, and historical [changelog](../CHANGELOG.md) are preserved.
