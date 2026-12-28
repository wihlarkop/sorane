# Legacy Archive and Issue Reclassification

This document records how the diskOS-based Sorane codebase is archived during the transition to Sorane Next (`next` branch, `discfw` base), and how existing PRs and issues are reclassified.

> [!NOTE]
> Branch/tag creation and GitHub issue/PR updates are tracked here as the agreed migration plan (Wave 0 §9 & report E §3–6). Verify actual tag/branch presence on GitHub before deleting any old branches or worktrees.

## Branches and tags

| Ref | Target commit | Status / purpose |
|---|---|---|
| `main` | `fcd7bca` | Remains on legacy diskOS-based Sorane until Sorane Next passes baseline verification on the owner's Disc |
| `legacy/diskos` | `fcd7bca` | Permanent archive branch for legacy Sorane (diskOS v1.2.3 + Open Sky) |
| tag `legacy-v0-opensky` | `fcd7bca` | Annotated tag freezing the last legacy `main` state |
| tag `archive/pr74-eq` | `286a9f1` | Frozen draft PR #74 (`codex/issue-73-eq-management`), not merged |
| tag `archive/i65-sunrise` | `9390ab7` | Frozen design-only branch for #65 (`codex/issue-65-sunrise-storyboard`) |

No force-pushes and no destructive branch deletions. Wave 0 audit (`E-catalog-repo.md` §5.1) confirmed that the 5 local-only commits (`issue-67-gui` `a3429cc`, `issue-67-tui` `411c8ab`, `search-input-lifecycle` `7a378bf`, `songinfo-identity-scroll` `109ea00`, `opensky-user-text` `c6f5556`) are patch-id duplicates of commits already on the remote, so no committed work is lost.

## Root checkout binary warning (`ui/mq_ui`)

> [!WARNING]
> In the root checkout (`C:\Users\Edo\Project\sorane`), the ignored binary **`ui/mq_ui`** (SHA-256 `84bbd19d...032a`) is a **PR #74 build**, **not** a `main` build.

- Do **not** distribute, flash, or archive that `ui/mq_ui` as the legacy `main` release binary.
- If a legacy binary is ever needed, rebuild it cleanly from tag `legacy-v0-opensky`.
- Legacy `mq_ui` binaries (MIPS32r2, stock V2.57 sysroot) are ABI-incompatible with Sorane Next (`discfw` uses MIPS32r5 + FP64 + NaN2008 + uClibc-ng).

## Frozen PR and design archives

### PR #74 — Custom EQ preset management (`archive/pr74-eq`, `286a9f1`)

- **Disposition:** Freeze and close **without merge**. `discfw` already provides parametric/AutoEQ presets with rename, duplicate, and delete, so porting PR #74 is unnecessary.
- **Recorded GitHub reviews/comments:** 0.
- **Findings from static audit (`E-catalog-repo.md` §4):**
  1. **Clipped Manage button:** In `ui/eqcustom.c` (`eqcustom_create`), the `Manage` button is `70×34` at `(263, 47)`. Its top-right corner sits ~203 px from center on a 180 px radius circular display, so the right edge of the pill is likely clipped.
  2. **Missing i18n entries:** New strings (`"Manage Presets"`, `"Preset name"`, and others) are absent from `ui/i18n/strings.tsv` (0 matches), leaving them in English across all other languages.
  3. **Incomplete goal & no tests:** Clear/delete from #73 is not delivered; no automated tests or device acceptance were completed.
  4. Otherwise conservative (fresh row-state reread, 40-byte names, non-destructive). On V2.57 the `"Available"` reuse state cannot appear by design.
- If a final legacy release ever finishes PR #74, fix findings 1–2 and complete device acceptance first.

### Issue #65 — Sunrise/Sunset storyboard (`archive/i65-sunrise`, `9390ab7`)

- **Disposition:** **Freeze for legacy; preserve visual storyboard only** for future adaptation on Sorane Next.
- Design-only (`9390ab7`, 2 files, `+201` lines). Correctly treats `PW_OFF` as not proof of power-off.
- The legacy phase contract is tied to `ui/power.c` and must be rewritten against `discfw` shutdown before any implementation.

## Issue reclassification table

| Issue | Title / topic | Classification on Sorane Next | Notes |
|---|---|---|---|
| **#57** | Legacy roadmap | Needs redesign | Its rule "Do not migrate Sorane to discfw" is superseded by the approved pivot. Keep as legacy reference; track Next work under the new roadmap. |
| **#63** | Battery drain | Still relevant (baseline) | Becomes the measurement comparing legacy vs `discfw` on the owner's Disc (upstream claims require real measurement). |
| **#64** | Stock UI after power loss | Legacy-only | The diskOS boot-select hook does not exist in `discfw`. Keep open for legacy or close as not ported. |
| **#65** | Sunrise/Sunset animation | Deferred; needs redesign | Visual storyboard preserved (`archive/i65-sunrise`); phase contract must be rewritten for `discfw` shutdown. |
| **#70** | Product evolution | Still relevant (mixed) | Editable queue, Recently Added, and hold-to-seek largely exist in `discfw` (verify output info / battery dashboard). Listening Insights, Last.fm, and custom shortcuts still missing. |
| **#73** | Custom EQ management | Superseded | `discfw` already has rename/duplicate/delete EQ presets; stock USER slots disappear. |
| **#75** | Release integrity / signing | Still relevant (**raised priority**) | `discfw` OTA and flasher verify SHA-256 only with **no detached signature**. Also covers upstream repo repoint and blob hash hygiene. Mandatory gate before public release. |

Closed issues **#61** (immersive artwork) and **#67** (installer journey/UX) remain reusable as design references.
