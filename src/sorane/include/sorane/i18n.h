/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * English-first localization registry and status/error/capability text
 * mapping for libsorane / Sorane Next.
 *
 * Pure ISO C11, zero LVGL dependencies, zero dynamic allocation.
 * Active built-in pack is English (SOR_LANG_EN) only. Reserved language
 * slots exist so future translation packs can be linked or loaded without
 * renumbering enum values or breaking callers.
 *
 * Contract:
 *   - Every string lookup function returns a valid non-NULL C string.
 *   - UI string fallback chain: active language pack -> English -> "".
 *   - sor_i18n_set_lang() / sor_i18n_get_lang() are intended for UI-thread
 *     use (single writer at startup or settings change).
 *   - Never renumber existing enum sor_lang or enum sor_str_id values.
 */
#ifndef SORANE_I18N_H
#define SORANE_I18N_H

#include <sorane/types.h>

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Supported and reserved UI language slots.
 * Only SOR_LANG_EN has a bundled string table in Sorane Next v1.
 * All other slots fall back cleanly to English until their packs land.
 */
enum sor_lang {
	SOR_LANG_EN    = 0,  /* Active built-in: English ("en") */
	SOR_LANG_ZH_CN = 1,  /* Reserved: Simplified Chinese ("zh-CN") */
	SOR_LANG_ZH_TW = 2,  /* Reserved: Traditional Chinese ("zh-TW") */
	SOR_LANG_JA    = 3,  /* Reserved: Japanese ("ja") */
	SOR_LANG_KO    = 4,  /* Reserved: Korean ("ko") */
	SOR_LANG_ES    = 5,  /* Reserved: Spanish ("es") */
	SOR_LANG_PT    = 6,  /* Reserved: Portuguese ("pt") */
	SOR_LANG_IT    = 7,  /* Reserved: Italian ("it") */
	SOR_LANG_DE    = 8,  /* Reserved: German ("de") */
	SOR_LANG_FR    = 9,  /* Reserved: French ("fr") */
	SOR_LANG_RU    = 10, /* Reserved: Russian ("ru") */
	SOR_LANG_PL    = 11, /* Reserved: Polish ("pl") */
	SOR_LANG_COUNT = 12
};

/*
 * Stable UI string identifiers.
 * Append new entries before SOR_STR_COUNT; never renumber existing ones.
 */
enum sor_str_id {
	/* Core navigation & screen titles */
	SOR_STR_HOME = 0,
	SOR_STR_NOW_PLAYING,
	SOR_STR_LIBRARY,
	SOR_STR_FOLDERS,
	SOR_STR_PLAYLISTS,
	SOR_STR_QUEUE,
	SOR_STR_EQUALIZER,
	SOR_STR_NETWORK,
	SOR_STR_SETTINGS,
	SOR_STR_MODES,
	SOR_STR_ABOUT,
	SOR_STR_HELP,
	SOR_STR_LOCK,

	/* Transport & common actions */
	SOR_STR_PLAY,
	SOR_STR_PAUSE,
	SOR_STR_NEXT,
	SOR_STR_PREVIOUS,
	SOR_STR_SHUFFLE,
	SOR_STR_REPEAT,
	SOR_STR_FAVORITE,
	SOR_STR_EXPORT_M3U,
	SOR_STR_MANAGE_PRESETS,
	SOR_STR_RENAME,
	SOR_STR_DELETE,
	SOR_STR_SAVE,
	SOR_STR_CANCEL,
	SOR_STR_DONE,
	SOR_STR_RETRY,

	/* Safety & integrity warnings */
	SOR_STR_WARN_DTS_CD_DETECTED,
	SOR_STR_WARN_DTS_CD_BLOCKED,
	SOR_STR_WARN_UNSIGNED_BUILD,
	SOR_STR_WARN_OTA_DISABLED,
	SOR_STR_WARN_POWER_CUT,
	SOR_STR_WARN_KEEP_CHARGER,
	SOR_STR_WARN_LOW_MEMORY,
	SOR_STR_WARN_ARTWORK_SKIPPED,
	SOR_STR_WARN_SD_READ_ONLY,

	SOR_STR_COUNT
};

/*
 * Sets the active UI language.
 * Returns true if lang is a valid enum sor_lang value (< SOR_LANG_COUNT).
 * Out-of-range values fall back to SOR_LANG_EN and return false.
 * Reserved languages without bundled packs are accepted and fall back to
 * English on lookup.
 */
bool sor_i18n_set_lang(enum sor_lang lang);

/* Returns the currently selected language (always in [0, SOR_LANG_COUNT)). */
enum sor_lang sor_i18n_get_lang(void);

/* Returns true if a non-fallback string pack is bundled for lang. */
bool sor_i18n_lang_available(enum sor_lang lang);

/*
 * Returns the canonical BCP-47 tag for lang (e.g., "en", "zh-CN", "pl").
 * Out-of-range values return "en" (never NULL).
 */
const char *sor_i18n_lang_code(enum sor_lang lang);

/*
 * Looks up a language enum from a code string (case-insensitive).
 * Accepts canonical BCP-47 tags (e.g., "zh-CN"), underscore variants
 * ("zh_CN"), common region subtags ("en-US"), and legacy diskOS short names
 * ("zh", "tw"). NULL, empty, or unknown codes return SOR_LANG_EN.
 */
enum sor_lang sor_i18n_find_lang(const char *code);

/*
 * Looks up a UI string by id using fallback chain: active -> EN -> "".
 * Never returns NULL.
 */
const char *sor_i18n_str(enum sor_str_id id);

/*
 * Returns human-readable English text for every enum sor_err_code value.
 * SOR_ERR_COUNT or out-of-range values return "Unknown error." (never NULL).
 */
const char *sor_i18n_err(enum sor_err_code code);

/*
 * Returns human-readable English text for every enum sor_status value.
 * Out-of-range values return "Unknown status" (never NULL).
 */
const char *sor_i18n_status(enum sor_status status);

/*
 * Returns human-readable English text for every enum sor_cap value.
 * SOR_CAP_COUNT or out-of-range values return "Unknown capability" (never NULL).
 */
const char *sor_i18n_cap(enum sor_cap cap);

#ifdef __cplusplus
}
#endif

#endif /* SORANE_I18N_H */
