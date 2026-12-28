/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Standalone unit tests for libsorane capability evaluator (caps.c).
 * Zero LVGL or MPD dependencies; pure ISO C11.
 */
#include <sorane/caps.h>

#include <assert.h>
#include <stdio.h>

static struct sor_cap_env full_player_env(void)
{
	struct sor_cap_env env;

	sor_cap_env_init(&env);
	env.player_connected = true;
	env.system_connected = true;
	env.read_only = false;
	env.mode = SOR_MODE_PLAYER;
	env.build_has_ota = true;
	env.build_has_dsd = true;
	env.build_has_beam = true;
	env.sd_mounted = true;
	env.kernel_mainline = false;
	env.output_kind = SOR_OUT_DAC;
	env.missing = SOR_MISS_NONE;
	return env;
}

static void test_all_caps_enabled_in_player(void)
{
	struct sor_cap_env env = full_player_env();
	enum sor_err_code why = SOR_ERR_INTERNAL;

	for (int c = 0; c < SOR_CAP_COUNT; c++) {
		why = SOR_ERR_INTERNAL;
		assert(sor_cap_check(&env, (enum sor_cap)c, &why));
		assert(why == SOR_ERR_NONE);
	}
	assert(sor_cap_dsd(&env, &why) && why == SOR_ERR_NONE);
	assert(sor_cap_beam(&env, &why) && why == SOR_ERR_NONE);

	/* NULL env and out-of-range cap. */
	assert(!sor_cap_check(NULL, SOR_CAP_PLAYBACK, &why));
	assert(why == SOR_ERR_INVALID_ARG);
	assert(!sor_cap_check(&env, SOR_CAP_COUNT, &why));
	assert(why == SOR_ERR_INVALID_ARG);
	assert(!sor_cap_check(&env, (enum sor_cap)-1, &why));
	assert(why == SOR_ERR_INVALID_ARG);
}

static void test_modes(void)
{
	struct sor_cap_env env = full_player_env();
	enum sor_err_code why = SOR_ERR_NONE;

	/* Storage mode blocks playback, library, volume, bt, wifi, ota, etc. */
	env.mode = SOR_MODE_STORAGE;
	assert(!sor_cap_check(&env, SOR_CAP_PLAYBACK, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_QUEUE_EDIT, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_PLAYLISTS, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_LIBRARY_DB, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_LIBRARY_DB_FILE, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_VOLUME, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_EQ, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_BLUETOOTH, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_WIFI, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_AIRPLAY, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_RTP, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_USB_DAC, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_OTA, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_STICKERS, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_dsd(&env, &why) && why == SOR_ERR_UNSUPPORTED_MODE);

	/* USB DAC mode allows volume/usbdac/bt/wifi, blocks playback/airplay/rtp. */
	env.mode = SOR_MODE_USBDAC;
	assert(sor_cap_check(&env, SOR_CAP_USB_DAC, &why));
	assert(sor_cap_check(&env, SOR_CAP_VOLUME, &why));
	assert(sor_cap_check(&env, SOR_CAP_WIFI, &why));
	assert(!sor_cap_check(&env, SOR_CAP_PLAYBACK, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_AIRPLAY, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_RTP, &why) && why == SOR_ERR_UNSUPPORTED_MODE);

	/* Bluetooth RX mode allows volume/bt/wifi, blocks playback/usbdac/airplay/rtp. */
	env.mode = SOR_MODE_BTRX;
	assert(sor_cap_check(&env, SOR_CAP_BLUETOOTH, &why));
	assert(sor_cap_check(&env, SOR_CAP_VOLUME, &why));
	assert(!sor_cap_check(&env, SOR_CAP_PLAYBACK, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_USB_DAC, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_AIRPLAY, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_RTP, &why) && why == SOR_ERR_UNSUPPORTED_MODE);

	/* AirPlay mode allows airplay/volume/wifi, blocks playback/rtp/usbdac. */
	env.mode = SOR_MODE_AIRPLAY;
	assert(sor_cap_check(&env, SOR_CAP_AIRPLAY, &why));
	assert(sor_cap_check(&env, SOR_CAP_VOLUME, &why));
	assert(!sor_cap_check(&env, SOR_CAP_PLAYBACK, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_RTP, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_USB_DAC, &why) && why == SOR_ERR_UNSUPPORTED_MODE);

	/* RTP mode allows rtp/volume/wifi, blocks playback/airplay/usbdac. */
	env.mode = SOR_MODE_RTP;
	assert(sor_cap_check(&env, SOR_CAP_RTP, &why));
	assert(sor_cap_check(&env, SOR_CAP_VOLUME, &why));
	assert(!sor_cap_check(&env, SOR_CAP_PLAYBACK, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_AIRPLAY, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_USB_DAC, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
}

static void test_disconnected_services(void)
{
	struct sor_cap_env env = full_player_env();
	enum sor_err_code why = SOR_ERR_NONE;

	/* Player disconnected. */
	env.player_connected = false;
	assert(!sor_cap_check(&env, SOR_CAP_PLAYBACK, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_check(&env, SOR_CAP_QUEUE_EDIT, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_check(&env, SOR_CAP_PLAYLISTS, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_check(&env, SOR_CAP_LIBRARY_DB, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_check(&env, SOR_CAP_STICKERS, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_dsd(&env, &why) && why == SOR_ERR_NOT_CONNECTED);
	/* Direct db file scan and system caps remain available. */
	assert(sor_cap_check(&env, SOR_CAP_LIBRARY_DB_FILE, &why));
	assert(sor_cap_check(&env, SOR_CAP_VOLUME, &why));

	/* System disconnected. */
	env.player_connected = true;
	env.system_connected = false;
	assert(!sor_cap_check(&env, SOR_CAP_VOLUME, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_check(&env, SOR_CAP_EQ, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_check(&env, SOR_CAP_BLUETOOTH, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_check(&env, SOR_CAP_WIFI, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_check(&env, SOR_CAP_AIRPLAY, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_check(&env, SOR_CAP_RTP, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_check(&env, SOR_CAP_USB_DAC, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_check(&env, SOR_CAP_OTA, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_check(&env, SOR_CAP_SETTINGS_WRITE, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_check(&env, SOR_CAP_STATE_PERSIST, &why) && why == SOR_ERR_NOT_CONNECTED);
	assert(!sor_cap_beam(&env, &why) && why == SOR_ERR_NOT_CONNECTED);
	/* Player caps remain available. */
	assert(sor_cap_check(&env, SOR_CAP_PLAYBACK, &why));
}

static void test_feature_flags_and_missing(void)
{
	struct sor_cap_env env = full_player_env();
	enum sor_err_code why = SOR_ERR_NONE;

	/* OTA disabled in build. */
	env.build_has_ota = false;
	assert(!sor_cap_check(&env, SOR_CAP_OTA, &why) && why == SOR_ERR_UNSUPPORTED_MODE);

	/* DSD deferred / disabled in build or non-DAC output. */
	env.build_has_dsd = false;
	assert(!sor_cap_dsd(&env, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	env.build_has_dsd = true;
	env.output_kind = SOR_OUT_BT;
	assert(!sor_cap_dsd(&env, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	env.output_kind = SOR_OUT_USB;
	assert(!sor_cap_dsd(&env, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_EQ, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	env.output_kind = SOR_OUT_DAC;

	/* Beam disabled. */
	env.build_has_beam = false;
	assert(!sor_cap_beam(&env, &why) && why == SOR_ERR_UNSUPPORTED_MODE);

	/* Read-only mode. */
	env = full_player_env();
	env.read_only = true;
	assert(!sor_cap_check(&env, SOR_CAP_QUEUE_EDIT, &why) && why == SOR_ERR_READ_ONLY);
	assert(!sor_cap_check(&env, SOR_CAP_OTA, &why) && why == SOR_ERR_READ_ONLY);
	assert(!sor_cap_check(&env, SOR_CAP_SETTINGS_WRITE, &why) && why == SOR_ERR_READ_ONLY);
	assert(!sor_cap_check(&env, SOR_CAP_STATE_PERSIST, &why) && why == SOR_ERR_READ_ONLY);

	/* SD unmounted. */
	env = full_player_env();
	env.sd_mounted = false;
	assert(!sor_cap_check(&env, SOR_CAP_PLAYLISTS, &why) && why == SOR_ERR_NOT_FOUND);
	assert(!sor_cap_check(&env, SOR_CAP_LIBRARY_DB, &why) && why == SOR_ERR_NOT_FOUND);
	assert(!sor_cap_check(&env, SOR_CAP_LIBRARY_DB_FILE, &why) && why == SOR_ERR_NOT_FOUND);

	/* Missing bitmask flags. */
	env = full_player_env();
	env.missing = SOR_MISS_STICKERS | SOR_MISS_DB_FILE | SOR_MISS_STATE_PERSIST |
		      SOR_MISS_WIFI | SOR_MISS_EQ | SOR_MISS_BLUETOOTH |
		      SOR_MISS_USB_DAC | SOR_MISS_SETTINGS | SOR_MISS_DSD |
		      SOR_MISS_BEAM;
	assert(!sor_cap_check(&env, SOR_CAP_STICKERS, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_LIBRARY_DB_FILE, &why) && why == SOR_ERR_NOT_FOUND);
	assert(!sor_cap_check(&env, SOR_CAP_STATE_PERSIST, &why) && why == SOR_ERR_NOT_PERSISTED);
	assert(!sor_cap_check(&env, SOR_CAP_WIFI, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_AIRPLAY, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_RTP, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_OTA, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_EQ, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_BLUETOOTH, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_USB_DAC, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_check(&env, SOR_CAP_SETTINGS_WRITE, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_dsd(&env, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
	assert(!sor_cap_beam(&env, &why) && why == SOR_ERR_UNSUPPORTED_MODE);
}

int main(void)
{
	test_all_caps_enabled_in_player();
	test_modes();
	test_disconnected_services();
	test_feature_flags_and_missing();
	puts("test_caps: ok");
	return 0;
}
