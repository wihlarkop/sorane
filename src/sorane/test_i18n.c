/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Standalone unit tests for Sorane Next English-first i18n registry.
 * Pure ISO C11, zero LVGL dependencies.
 */
#include <sorane/i18n.h>

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_lang_selection_and_lookup(void)
{
	assert(sor_i18n_get_lang() == SOR_LANG_EN);
	assert(sor_i18n_lang_available(SOR_LANG_EN));
	assert(!sor_i18n_lang_available(SOR_LANG_COUNT));
	assert(!sor_i18n_lang_available((enum sor_lang)-1));

	/* Every declared language slot has a non-empty code that round-trips. */
	for (int i = 0; i < (int)SOR_LANG_COUNT; i++) {
		enum sor_lang lang = (enum sor_lang)i;
		const char *code = sor_i18n_lang_code(lang);

		assert(code != NULL);
		assert(code[0] != '\0');
		assert(sor_i18n_find_lang(code) == lang);
	}

	/* Case-insensitive codes, underscore separators, and legacy aliases. */
	assert(sor_i18n_find_lang("EN") == SOR_LANG_EN);
	assert(sor_i18n_find_lang("en-US") == SOR_LANG_EN);
	assert(sor_i18n_find_lang("en_GB") == SOR_LANG_EN);
	assert(sor_i18n_find_lang("zh") == SOR_LANG_ZH_CN);
	assert(sor_i18n_find_lang("zh_cn") == SOR_LANG_ZH_CN);
	assert(sor_i18n_find_lang("zh-Hans") == SOR_LANG_ZH_CN);
	assert(sor_i18n_find_lang("tw") == SOR_LANG_ZH_TW);
	assert(sor_i18n_find_lang("zh_TW") == SOR_LANG_ZH_TW);
	assert(sor_i18n_find_lang("zh-hant") == SOR_LANG_ZH_TW);
	assert(sor_i18n_find_lang("ja-JP") == SOR_LANG_JA);
	assert(sor_i18n_find_lang("ko_KR") == SOR_LANG_KO);
	assert(sor_i18n_find_lang("pt-BR") == SOR_LANG_PT);
	assert(sor_i18n_find_lang("pl-PL") == SOR_LANG_PL);

	/* Unknown, NULL, and empty codes fall back cleanly to English. */
	assert(sor_i18n_find_lang(NULL) == SOR_LANG_EN);
	assert(sor_i18n_find_lang("") == SOR_LANG_EN);
	assert(sor_i18n_find_lang("xx-INVALID") == SOR_LANG_EN);
	assert(sor_i18n_find_lang("th") == SOR_LANG_EN);

	/* Out-of-range lang code and set_lang fail safe to English. */
	assert(strcmp(sor_i18n_lang_code(SOR_LANG_COUNT), "en") == 0);
	assert(strcmp(sor_i18n_lang_code((enum sor_lang)-3), "en") == 0);
	assert(!sor_i18n_set_lang(SOR_LANG_COUNT));
	assert(sor_i18n_get_lang() == SOR_LANG_EN);
	assert(!sor_i18n_set_lang((enum sor_lang)-1));
	assert(sor_i18n_get_lang() == SOR_LANG_EN);
}

static void test_strings_and_fallback(void)
{
	const char *en_cache[SOR_STR_COUNT];

	assert(sor_i18n_set_lang(SOR_LANG_EN));
	for (int i = 0; i < (int)SOR_STR_COUNT; i++) {
		const char *s = sor_i18n_str((enum sor_str_id)i);

		assert(s != NULL);
		assert(s[0] != '\0');
		en_cache[i] = s;
	}

	/* Spot-check key labels requested across navigation, actions, safety. */
	assert(strcmp(sor_i18n_str(SOR_STR_HOME), "Home") == 0);
	assert(strcmp(sor_i18n_str(SOR_STR_NOW_PLAYING), "Now Playing") == 0);
	assert(strcmp(sor_i18n_str(SOR_STR_EXPORT_M3U), "Export M3U") == 0);
	assert(strcmp(sor_i18n_str(SOR_STR_MANAGE_PRESETS), "Manage Presets") == 0);
	assert(strstr(sor_i18n_str(SOR_STR_WARN_DTS_CD_DETECTED), "DTS-CD") != NULL);
	assert(strstr(sor_i18n_str(SOR_STR_WARN_UNSIGNED_BUILD), "Unsigned") != NULL);
	assert(strstr(sor_i18n_str(SOR_STR_WARN_OTA_DISABLED), "disabled") != NULL);
	assert(strstr(sor_i18n_str(SOR_STR_WARN_KEEP_CHARGER), "charger") != NULL);
	assert(strstr(sor_i18n_str(SOR_STR_WARN_ARTWORK_SKIPPED), "Artwork") != NULL);
	assert(strstr(sor_i18n_str(SOR_STR_WARN_SD_READ_ONLY), "read-only") != NULL);

	/* Out-of-range string IDs return safe non-NULL empty string. */
	assert(sor_i18n_str((enum sor_str_id)-1) != NULL);
	assert(sor_i18n_str((enum sor_str_id)-1)[0] == '\0');
	assert(sor_i18n_str(SOR_STR_COUNT) != NULL);
	assert(sor_i18n_str(SOR_STR_COUNT)[0] == '\0');
	assert(sor_i18n_str((enum sor_str_id)9999) != NULL);
	assert(sor_i18n_str((enum sor_str_id)9999)[0] == '\0');

	/* Every reserved non-English language falls back cleanly to English. */
	for (int lang_i = (int)SOR_LANG_ZH_CN; lang_i < (int)SOR_LANG_COUNT; lang_i++) {
		enum sor_lang lang = (enum sor_lang)lang_i;

		assert(!sor_i18n_lang_available(lang));
		assert(sor_i18n_set_lang(lang));
		assert(sor_i18n_get_lang() == lang);
		for (int s_i = 0; s_i < (int)SOR_STR_COUNT; s_i++) {
			const char *s = sor_i18n_str((enum sor_str_id)s_i);

			assert(s != NULL);
			assert(s[0] != '\0');
			assert(strcmp(s, en_cache[s_i]) == 0);
		}
	}

	assert(sor_i18n_set_lang(SOR_LANG_EN));
}

static void test_err_status_cap_coverage(void)
{
	/* Every enum sor_err_code value has a unique, non-empty English message. */
	for (int i = 0; i < (int)SOR_ERR_COUNT; i++) {
		const char *msg = sor_i18n_err((enum sor_err_code)i);

		assert(msg != NULL);
		assert(msg[0] != '\0');
		for (int j = 0; j < i; j++)
			assert(strcmp(msg, sor_i18n_err((enum sor_err_code)j)) != 0);
	}
	assert(sor_i18n_err(SOR_ERR_COUNT) != NULL);
	assert(sor_i18n_err(SOR_ERR_COUNT)[0] != '\0');
	assert(sor_i18n_err((enum sor_err_code)-1) != NULL);
	assert(sor_i18n_err((enum sor_err_code)-1)[0] != '\0');

	/* Every enum sor_status value has a unique, non-empty English label. */
	for (int i = (int)SOR_DONE; i <= (int)SOR_SUPERSEDED; i++) {
		const char *msg = sor_i18n_status((enum sor_status)i);

		assert(msg != NULL);
		assert(msg[0] != '\0');
		for (int j = (int)SOR_DONE; j < i; j++)
			assert(strcmp(msg, sor_i18n_status((enum sor_status)j)) != 0);
	}
	assert(sor_i18n_status((enum sor_status)-1) != NULL);
	assert(sor_i18n_status((enum sor_status)-1)[0] != '\0');
	assert(sor_i18n_status((enum sor_status)99) != NULL);
	assert(sor_i18n_status((enum sor_status)99)[0] != '\0');

	/* Every enum sor_cap value has a unique, non-empty English label. */
	for (int i = 0; i < (int)SOR_CAP_COUNT; i++) {
		const char *msg = sor_i18n_cap((enum sor_cap)i);

		assert(msg != NULL);
		assert(msg[0] != '\0');
		for (int j = 0; j < i; j++)
			assert(strcmp(msg, sor_i18n_cap((enum sor_cap)j)) != 0);
	}
	assert(sor_i18n_cap(SOR_CAP_COUNT) != NULL);
	assert(sor_i18n_cap(SOR_CAP_COUNT)[0] != '\0');
	assert(sor_i18n_cap((enum sor_cap)-1) != NULL);
	assert(sor_i18n_cap((enum sor_cap)-1)[0] != '\0');
}

int main(void)
{
	test_lang_selection_and_lookup();
	test_strings_and_fallback();
	test_err_status_cap_coverage();
	printf("test_i18n: ok (langs=%d, strs=%d, errs=%d, statuses=%d, caps=%d)\n",
	       (int)SOR_LANG_COUNT, (int)SOR_STR_COUNT, (int)SOR_ERR_COUNT,
	       (int)SOR_SUPERSEDED + 1, (int)SOR_CAP_COUNT);
	return 0;
}
