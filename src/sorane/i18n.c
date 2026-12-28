/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * English-first localization registry and human-readable English text
 * tables for libsorane / Sorane Next.
 *
 * Pure ISO C11, zero LVGL dependencies, zero dynamic allocation.
 */
#include <sorane/i18n.h>

static enum sor_lang g_active_lang = SOR_LANG_EN;

static const char *const k_en_strings[SOR_STR_COUNT] = {
	/* Core navigation & screen titles */
	[SOR_STR_HOME]                 = "Home",
	[SOR_STR_NOW_PLAYING]          = "Now Playing",
	[SOR_STR_LIBRARY]              = "Library",
	[SOR_STR_FOLDERS]              = "Folders",
	[SOR_STR_PLAYLISTS]            = "Playlists",
	[SOR_STR_QUEUE]                = "Queue",
	[SOR_STR_EQUALIZER]            = "Equalizer",
	[SOR_STR_NETWORK]              = "Network",
	[SOR_STR_SETTINGS]             = "Settings",
	[SOR_STR_MODES]                = "Modes",
	[SOR_STR_ABOUT]                = "About",
	[SOR_STR_HELP]                 = "Help",
	[SOR_STR_LOCK]                 = "Lock",

	/* Transport & common actions */
	[SOR_STR_PLAY]                 = "Play",
	[SOR_STR_PAUSE]                = "Pause",
	[SOR_STR_NEXT]                 = "Next",
	[SOR_STR_PREVIOUS]             = "Previous",
	[SOR_STR_SHUFFLE]              = "Shuffle",
	[SOR_STR_REPEAT]               = "Repeat",
	[SOR_STR_FAVORITE]             = "Favorite",
	[SOR_STR_EXPORT_M3U]           = "Export M3U",
	[SOR_STR_MANAGE_PRESETS]       = "Manage Presets",
	[SOR_STR_RENAME]               = "Rename",
	[SOR_STR_DELETE]               = "Delete",
	[SOR_STR_SAVE]                 = "Save",
	[SOR_STR_CANCEL]               = "Cancel",
	[SOR_STR_DONE]                 = "Done",
	[SOR_STR_RETRY]                = "Retry",

	/* Safety & integrity warnings */
	[SOR_STR_WARN_DTS_CD_DETECTED] = "DTS-CD hazard detected",
	[SOR_STR_WARN_DTS_CD_BLOCKED]  = "Playback blocked to protect your hearing and headphones.",
	[SOR_STR_WARN_UNSIGNED_BUILD]  = "Unsigned build",
	[SOR_STR_WARN_OTA_DISABLED]    = "Over-the-air updates are disabled for this build.",
	[SOR_STR_WARN_POWER_CUT]       = "Do not turn off power during update",
	[SOR_STR_WARN_KEEP_CHARGER]    = "Keep the charger connected until finished.",
	[SOR_STR_WARN_LOW_MEMORY]      = "Low memory",
	[SOR_STR_WARN_ARTWORK_SKIPPED] = "Artwork skipped to stay within memory limits.",
	[SOR_STR_WARN_SD_READ_ONLY]    = "SD card is read-only.",
};

/*
 * Pack table indexed by enum sor_lang.
 * Only SOR_LANG_EN is bundled in Sorane Next v1; reserved slots remain NULL
 * and fall back to k_en_strings in sor_i18n_str().
 */
static const char *const *const k_lang_packs[SOR_LANG_COUNT] = {
	[SOR_LANG_EN]    = k_en_strings,
	[SOR_LANG_ZH_CN] = NULL,
	[SOR_LANG_ZH_TW] = NULL,
	[SOR_LANG_JA]    = NULL,
	[SOR_LANG_KO]    = NULL,
	[SOR_LANG_ES]    = NULL,
	[SOR_LANG_PT]    = NULL,
	[SOR_LANG_IT]    = NULL,
	[SOR_LANG_DE]    = NULL,
	[SOR_LANG_FR]    = NULL,
	[SOR_LANG_RU]    = NULL,
	[SOR_LANG_PL]    = NULL,
};

static char ascii_lower(char c)
{
	if (c >= 'A' && c <= 'Z')
		return (char)(c + ('a' - 'A'));
	return c;
}

static char normalize_sep(char c)
{
	if (c == '_')
		return '-';
	return ascii_lower(c);
}

static bool lang_code_eq(const char *a, const char *b)
{
	size_t i = 0;

	if (!a || !b)
		return false;
	for (; a[i] != '\0' && b[i] != '\0'; i++) {
		if (normalize_sep(a[i]) != normalize_sep(b[i]))
			return false;
	}
	return a[i] == '\0' && b[i] == '\0';
}

bool sor_i18n_set_lang(enum sor_lang lang)
{
	if ((int)lang < 0 || lang >= SOR_LANG_COUNT) {
		g_active_lang = SOR_LANG_EN;
		return false;
	}
	g_active_lang = lang;
	return true;
}

enum sor_lang sor_i18n_get_lang(void)
{
	if ((int)g_active_lang < 0 || g_active_lang >= SOR_LANG_COUNT)
		return SOR_LANG_EN;
	return g_active_lang;
}

bool sor_i18n_lang_available(enum sor_lang lang)
{
	if ((int)lang < 0 || lang >= SOR_LANG_COUNT)
		return false;
	return k_lang_packs[lang] != NULL;
}

const char *sor_i18n_lang_code(enum sor_lang lang)
{
	switch (lang) {
	case SOR_LANG_EN:
		return "en";
	case SOR_LANG_ZH_CN:
		return "zh-CN";
	case SOR_LANG_ZH_TW:
		return "zh-TW";
	case SOR_LANG_JA:
		return "ja";
	case SOR_LANG_KO:
		return "ko";
	case SOR_LANG_ES:
		return "es";
	case SOR_LANG_PT:
		return "pt";
	case SOR_LANG_IT:
		return "it";
	case SOR_LANG_DE:
		return "de";
	case SOR_LANG_FR:
		return "fr";
	case SOR_LANG_RU:
		return "ru";
	case SOR_LANG_PL:
		return "pl";
	case SOR_LANG_COUNT:
		break;
	}
	return "en";
}

enum sor_lang sor_i18n_find_lang(const char *code)
{
	if (!code || code[0] == '\0')
		return SOR_LANG_EN;

	if (lang_code_eq(code, "en") || lang_code_eq(code, "en-US") ||
	    lang_code_eq(code, "en-GB"))
		return SOR_LANG_EN;
	if (lang_code_eq(code, "zh-CN") || lang_code_eq(code, "zh") ||
	    lang_code_eq(code, "zh-Hans"))
		return SOR_LANG_ZH_CN;
	if (lang_code_eq(code, "zh-TW") || lang_code_eq(code, "tw") ||
	    lang_code_eq(code, "zh-Hant"))
		return SOR_LANG_ZH_TW;
	if (lang_code_eq(code, "ja") || lang_code_eq(code, "ja-JP"))
		return SOR_LANG_JA;
	if (lang_code_eq(code, "ko") || lang_code_eq(code, "ko-KR"))
		return SOR_LANG_KO;
	if (lang_code_eq(code, "es") || lang_code_eq(code, "es-ES"))
		return SOR_LANG_ES;
	if (lang_code_eq(code, "pt") || lang_code_eq(code, "pt-PT") ||
	    lang_code_eq(code, "pt-BR"))
		return SOR_LANG_PT;
	if (lang_code_eq(code, "it") || lang_code_eq(code, "it-IT"))
		return SOR_LANG_IT;
	if (lang_code_eq(code, "de") || lang_code_eq(code, "de-DE"))
		return SOR_LANG_DE;
	if (lang_code_eq(code, "fr") || lang_code_eq(code, "fr-FR"))
		return SOR_LANG_FR;
	if (lang_code_eq(code, "ru") || lang_code_eq(code, "ru-RU"))
		return SOR_LANG_RU;
	if (lang_code_eq(code, "pl") || lang_code_eq(code, "pl-PL"))
		return SOR_LANG_PL;

	return SOR_LANG_EN;
}

const char *sor_i18n_str(enum sor_str_id id)
{
	enum sor_lang active;
	const char *const *pack;
	const char *text;

	if ((int)id < 0 || id >= SOR_STR_COUNT)
		return "";

	active = sor_i18n_get_lang();
	pack = k_lang_packs[active];
	if (pack) {
		text = pack[id];
		if (text && text[0] != '\0')
			return text;
	}

	text = k_en_strings[id];
	if (text && text[0] != '\0')
		return text;

	return "";
}

const char *sor_i18n_err(enum sor_err_code code)
{
	switch (code) {
	case SOR_ERR_NONE:
		return "No error.";
	case SOR_ERR_INVALID_ARG:
		return "Invalid argument.";
	case SOR_ERR_NO_MEMORY:
		return "Not enough memory available.";
	case SOR_ERR_NOT_CONNECTED:
		return "Service is not connected.";
	case SOR_ERR_UNSUPPORTED_MODE:
		return "Action is not available in the current mode.";
	case SOR_ERR_TIMEOUT:
		return "Operation timed out.";
	case SOR_ERR_CONNECTION_LOST:
		return "Connection was lost before confirmation.";
	case SOR_ERR_REJECTED:
		return "Request was rejected by the service.";
	case SOR_ERR_NOT_FOUND:
		return "Requested item was not found.";
	case SOR_ERR_EXISTS:
		return "An item with that name already exists.";
	case SOR_ERR_QUEUE_FULL:
		return "Queue is full.";
	case SOR_ERR_STALE_VERSION:
		return "Queue changed; please retry.";
	case SOR_ERR_IO:
		return "Input/output error.";
	case SOR_ERR_READ_ONLY:
		return "Storage is read-only.";
	case SOR_ERR_BUSY:
		return "System is busy; please try again.";
	case SOR_ERR_EMPTY:
		return "Nothing available to display or play.";
	case SOR_ERR_NOT_PERSISTED:
		return "Applied in memory, but could not be saved.";
	case SOR_ERR_PARTIAL_ITEMS:
		return "Only some items could be processed.";
	case SOR_ERR_AUTH:
		return "Authentication failed.";
	case SOR_ERR_INTERNAL:
		return "Internal error.";
	case SOR_ERR_COUNT:
		break;
	}
	return "Unknown error.";
}

const char *sor_i18n_status(enum sor_status status)
{
	switch (status) {
	case SOR_DONE:
		return "Completed";
	case SOR_PARTIAL:
		return "Partially completed";
	case SOR_REJECTED:
		return "Rejected";
	case SOR_FAILED:
		return "Failed";
	case SOR_UNAVAILABLE:
		return "Unavailable";
	case SOR_UNKNOWN:
		return "Outcome unknown";
	case SOR_CANCELLED:
		return "Cancelled";
	case SOR_SUPERSEDED:
		return "Replaced by newer request";
	}
	return "Unknown status";
}

const char *sor_i18n_cap(enum sor_cap cap)
{
	switch (cap) {
	case SOR_CAP_PLAYBACK:
		return "Playback";
	case SOR_CAP_QUEUE_EDIT:
		return "Queue editing";
	case SOR_CAP_PLAYLISTS:
		return "Playlists";
	case SOR_CAP_LIBRARY_DB:
		return "Library database";
	case SOR_CAP_LIBRARY_DB_FILE:
		return "Fast library database scan";
	case SOR_CAP_VOLUME:
		return "Volume control";
	case SOR_CAP_EQ:
		return "Equalizer";
	case SOR_CAP_BLUETOOTH:
		return "Bluetooth";
	case SOR_CAP_WIFI:
		return "Wi-Fi";
	case SOR_CAP_AIRPLAY:
		return "AirPlay";
	case SOR_CAP_RTP:
		return "RTP streaming";
	case SOR_CAP_USB_DAC:
		return "USB DAC";
	case SOR_CAP_OTA:
		return "Over-the-air updates";
	case SOR_CAP_SETTINGS_WRITE:
		return "Saving settings";
	case SOR_CAP_STATE_PERSIST:
		return "Saving playback state";
	case SOR_CAP_STICKERS:
		return "Track ratings and play counts";
	case SOR_CAP_COUNT:
		break;
	}
	return "Unknown capability";
}
