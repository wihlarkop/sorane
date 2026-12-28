# Sorane Next Localization (i18n) Roadmap

Status: **English-first plumbing implemented** (no non-English translations bundled yet).
Companion modules (pure ISO C11, zero LVGL dependencies, zero dynamic allocation):
- [`src/sorane/include/sorane/i18n.h`](../../src/sorane/include/sorane/i18n.h)
- [`src/sorane/i18n.c`](../../src/sorane/i18n.c)
- [`src/sorane/test_i18n.c`](../../src/sorane/test_i18n.c)

---

## 1. English-First Contract

Per owner decision and [`OPENSKY-LVGL96-SPEC.md`](OPENSKY-LVGL96-SPEC.md) §1:

1. **Single active built-in pack (`SOR_LANG_EN`).** All primary UI strings, navigation labels, actions, safety/integrity warnings, errors, statuses, and capability labels ship in English first.
2. **Never return `NULL`.** Every lookup function guarantees a valid C string:
   - `sor_i18n_str(id)` fallback chain: **active pack → English pack → `""`**.
   - `sor_i18n_err(code)` covers every `enum sor_err_code` value (fallback: `"Unknown error."`).
   - `sor_i18n_status(status)` covers every `enum sor_status` value (fallback: `"Unknown status"`).
   - `sor_i18n_cap(cap)` covers every `enum sor_cap` value (fallback: `"Unknown capability"`).
   - `sor_i18n_lang_code(lang)` returns canonical BCP-47 tags (fallback: `"en"`).
   - `sor_i18n_find_lang(code)` matches case-insensitively with `_`/`-` normalization and common aliases (unknown/`NULL`/empty → `SOR_LANG_EN`).
3. **Numeric codes, not English prose.** Core code (`libsorane`) emits `enum sor_status`, `enum sor_err_code`, and `enum sor_cap` values; UI layers call `sor_i18n_*()` strictly at presentation time.
4. **Reserved enum stability.** Never renumber existing `enum sor_lang` or `enum sor_str_id` entries; append new string IDs before `SOR_STR_COUNT`.

---

## 2. Reserved Language Slots

| Enum | Canonical BCP-47 | Legacy `strings.tsv` column | Status in v1 |
|---|---|---|---|
| `SOR_LANG_EN` | `en` | `en` | **Active built-in** |
| `SOR_LANG_ZH_CN` | `zh-CN` | `zh` | Reserved (falls back to `en`) |
| `SOR_LANG_ZH_TW` | `zh-TW` | `tw` | Reserved (falls back to `en`) |
| `SOR_LANG_JA` | `ja` | `ja` | Reserved (falls back to `en`) |
| `SOR_LANG_KO` | `ko` | `ko` | Reserved (falls back to `en`) |
| `SOR_LANG_ES` | `es` | `es` | Reserved (falls back to `en`) |
| `SOR_LANG_PT` | `pt` | `pt` | Reserved (falls back to `en`) |
| `SOR_LANG_IT` | `it` | `it` | Reserved (falls back to `en`) |
| `SOR_LANG_DE` | `de` | `de` | Reserved (falls back to `en`) |
| `SOR_LANG_FR` | `fr` | `fr` | Reserved (falls back to `en`) |
| `SOR_LANG_RU` | `ru` | `ru` | Reserved (falls back to `en`) |
| `SOR_LANG_PL` | `pl` | *(new; not in legacy)* | Reserved (falls back to `en`) |

---

## 3. Future `.tsv` & Pack Format

Legacy diskOS stores translations in `ui/i18n/strings.tsv` (archive branch `legacy/diskos`, 555 lines, UTF-8, tab-separated). For Sorane Next, keep a single authoritative source table when non-English packs are approved:

### 3.1 Source format (`strings.tsv`)

- UTF-8, Unix LF line endings, tab-separated columns.
- Comment lines begin with `#`.
- Header row:
  ```text
  id	en	zh-CN	zh-TW	ja	ko	es	pt	it	de	fr	ru	pl
  ```
- Keying by stable **`SOR_STR_*` identifier** (column 1) is preferred over keying by English prose so minor wording fixes in English do not silently orphan every translation.
- Empty cells mean "not yet translated" and compile to `NULL`, triggering the existing runtime fallback to English.
- Escape rules: literal `\n` for line breaks, no raw tabs inside values, no printf format specifier reordering without positional specifiers (`%1$s`).

### 3.2 Compiled vs external pack options

| Option | Pros | Cons / Budget Notes |
|---|---|---|
| **Static C tables** (build-time codegen from `.tsv` into `const char *const k_<lang>_strings[SOR_STR_COUNT]`) | Zero runtime parsing, zero `malloc`, works even if SD/data partition is unmounted (critical for safety warnings), verified at compile time | Adds read-only `.rodata` to the UI binary inside the squashfs image (~5–15 KiB per language for core strings; larger once all screens are converted) |
| **Compact binary pack** (`.sorp`: magic, version, `lang_id`, offset table, UTF-8 pool, `mmap()` read-only) | Languages can be installed or updated independently without growing the core binary | Needs integrity/bounds validation and an embedded English fallback for boot/error screens anyway |

**Recommended path:** compile built-in packs directly into static C tables (`const char *const` arrays indexed by `enum sor_str_id`) wired into `k_lang_packs[]` in `i18n.c`. Only consider external `.sorp` packs if the total `.rodata` across all 11 languages becomes material relative to the squashfs budget.

---

## 4. Font & Memory Budget (117.5 MiB RAM / 96 MiB SquashFS)

Hardware baseline on the SNOWSKY DISC (see [`HARDENING-PLAN.md`](HARDENING-PLAN.md) §4–5 and [`OPENSKY-LVGL96-SPEC.md`](OPENSKY-LVGL96-SPEC.md) §1, §4):

- **117.5 MiB Linux RAM**, **no swap/zram**, up to **~16 MiB kernel `HighAtomic`**, and a **~96 MiB squashfs rootfs budget**.
- `discui` uses **TinyTTF** runtime fonts backed by `mmap`'d TTF files (`DejaVu Sans` + `Droid Sans Fallback` CJK + `Montserrat` icons).
- **CJK (`zh-CN`, `zh-TW`, `ja`, `ko`):**
  - Do **not** bundle a second CJK font copy just for UI chrome; share the existing `Droid Sans Fallback` font used for user track metadata.
  - Note: TinyTTF rasterizes glyphs lazily into an LRU cache on demand; UI chrome adds far fewer unique CJK codepoints than arbitrary song libraries, but switching font sizes or mixing heavy CJK/Latin strings increases cache churn. Keep UI typography restricted to the defined `font_xs` / `font_sm` / `font_md` / `font_lg` / `font_title` / `font_clock` tiers.
  - On squashfs, full pan-CJK TTFs consume several MiB compressed (often 4–12+ MiB depending on coverage); verify the exact image size delta before adding any new font file.
  - Remember `legacy/diskos:ui/fonts/cjk-supplement.txt`: check for missing Simplified/Traditional/Japanese/Korean UI glyphs whenever enabling a CJK pack.
- **Thai / Indic / Arabic / RTL:**
  - Complex script shaping (ligatures, vowel reordering, combining marks via HarfBuzz) and bidirectional layout (FriBidi) are **out of scope** for v1 until Buildroot toolchain size and RAM overhead are measured.
  - Enabling Thai or similar scripts without proper shaping produces unreadable broken glyphs; do **not** add those language slots until shaping support is verified on-device.
- **European Latin & Cyrillic (`es`, `pt`, `it`, `de`, `fr`, `pl`, `ru`):**
  - Covered by `DejaVu Sans` without additional font files, including Polish diacritics (`ą ć ę ł ń ó ś ź ż`) and Cyrillic glyphs.

---

## 5. Adding Languages from `legacy/diskos`

`legacy/diskos:ui/i18n/strings.tsv` (555 lines) already contains **original diskOS translations** (no stock FiiO string tables were copied; only picker language names match stock) for:

`en`, `zh`, `tw`, `ja`, `ko`, `es`, `pt`, `it`, `de`, `fr`, `ru`

When migrating a language into Sorane Next:

1. **Preserve attribution & license:** keep GPL-3.0-or-later headers and note the origin (`legacy/diskos:ui/i18n/strings.tsv`). Never copy proprietary stock FiiO firmware strings.
2. **Audit completeness before enabling:** remember the PR #74 finding recorded in [`LEGACY-ARCHIVE.md`](LEGACY-ARCHIVE.md) — new UI strings (`"Manage Presets"`, `"Preset name"`, etc.) were missing from `strings.tsv` and silently stayed English in all other languages. Map every `enum sor_str_id` (plus error/status/capability text once those tables are localized).
3. **Author Polish (`pl`) fresh:** `pl` is not present in `legacy/diskos:ui/i18n/strings.tsv`.
4. **Wire into `k_lang_packs[]` in `src/sorane/i18n.c`:** populate `k_<lang>_strings[SOR_STR_COUNT]` and assign `k_lang_packs[SOR_LANG_<X>] = k_<lang>_strings`.
5. **Update `test_i18n.c`:** assert `sor_i18n_lang_available(lang) == true` and verify non-NULL, non-empty strings (and intentional fallback policy for any blank entries).
6. **Check round-screen geometry (`360×360`, `r=180`):** German, Russian, French, and Polish labels are frequently 20–40% longer than English. Re-run `sor_rect_in_round_screen()` checks and inspect wrapping/scroll-circular behavior on-device so buttons and headers do not clip near the circular bezel.
