/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Pure capability evaluator implementation for libsorane.
 */
#include <sorane/caps.h>

#include <string.h>

static bool cap_deny(enum sor_err_code *why, enum sor_err_code code)
{
	if (why)
		*why = code;
	return false;
}

static bool cap_allow(enum sor_err_code *why)
{
	if (why)
		*why = SOR_ERR_NONE;
	return true;
}

static bool has_missing(const struct sor_cap_env *env, uint32_t bit)
{
	return (env->missing & bit) != 0u;
}

void sor_cap_env_init(struct sor_cap_env *env)
{
	if (!env)
		return;
	memset(env, 0, sizeof(*env));
	env->mode = SOR_MODE_PLAYER;
	env->output_kind = SOR_OUT_DAC;
}

bool sor_cap_check(const struct sor_cap_env *env, enum sor_cap cap,
		   enum sor_err_code *why)
{
	if (!env)
		return cap_deny(why, SOR_ERR_INVALID_ARG);

	switch (cap) {
	case SOR_CAP_PLAYBACK:
		if (env->mode != SOR_MODE_PLAYER)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (!env->player_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		return cap_allow(why);

	case SOR_CAP_QUEUE_EDIT:
		if (env->mode != SOR_MODE_PLAYER)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (env->read_only)
			return cap_deny(why, SOR_ERR_READ_ONLY);
		if (!env->player_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		return cap_allow(why);

	case SOR_CAP_PLAYLISTS:
		if (env->mode != SOR_MODE_PLAYER)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (!env->player_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		if (!env->sd_mounted)
			return cap_deny(why, SOR_ERR_NOT_FOUND);
		return cap_allow(why);

	case SOR_CAP_LIBRARY_DB:
		if (env->mode != SOR_MODE_PLAYER)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (!env->player_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		if (!env->sd_mounted)
			return cap_deny(why, SOR_ERR_NOT_FOUND);
		return cap_allow(why);

	case SOR_CAP_LIBRARY_DB_FILE:
		if (env->mode != SOR_MODE_PLAYER)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (!env->sd_mounted || has_missing(env, SOR_MISS_DB_FILE))
			return cap_deny(why, SOR_ERR_NOT_FOUND);
		return cap_allow(why);

	case SOR_CAP_VOLUME:
		if (env->mode == SOR_MODE_STORAGE)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (!env->system_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		return cap_allow(why);

	case SOR_CAP_EQ:
		if (env->mode != SOR_MODE_PLAYER)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (!env->system_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		if (env->output_kind == SOR_OUT_USB ||
		    has_missing(env, SOR_MISS_EQ))
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		return cap_allow(why);

	case SOR_CAP_BLUETOOTH:
		if (env->mode == SOR_MODE_STORAGE)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (!env->system_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		if (has_missing(env, SOR_MISS_BLUETOOTH))
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		return cap_allow(why);

	case SOR_CAP_WIFI:
		if (env->mode == SOR_MODE_STORAGE)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (!env->system_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		if (has_missing(env, SOR_MISS_WIFI))
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		return cap_allow(why);

	case SOR_CAP_AIRPLAY:
		if (env->mode != SOR_MODE_PLAYER &&
		    env->mode != SOR_MODE_AIRPLAY)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (!env->system_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		if (has_missing(env, SOR_MISS_WIFI | SOR_MISS_AIRPLAY))
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		return cap_allow(why);

	case SOR_CAP_RTP:
		if (env->mode != SOR_MODE_PLAYER &&
		    env->mode != SOR_MODE_RTP)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (!env->system_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		if (has_missing(env, SOR_MISS_WIFI | SOR_MISS_RTP))
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		return cap_allow(why);

	case SOR_CAP_USB_DAC:
		if (env->mode != SOR_MODE_PLAYER &&
		    env->mode != SOR_MODE_USBDAC)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (!env->system_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		if (has_missing(env, SOR_MISS_USB_DAC))
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		return cap_allow(why);

	case SOR_CAP_OTA:
		if (!env->build_has_ota)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (env->mode == SOR_MODE_STORAGE)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (env->read_only)
			return cap_deny(why, SOR_ERR_READ_ONLY);
		if (!env->system_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		if (has_missing(env, SOR_MISS_OTA | SOR_MISS_WIFI))
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		return cap_allow(why);

	case SOR_CAP_SETTINGS_WRITE:
		if (env->read_only)
			return cap_deny(why, SOR_ERR_READ_ONLY);
		if (!env->system_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		if (has_missing(env, SOR_MISS_SETTINGS))
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		return cap_allow(why);

	case SOR_CAP_STATE_PERSIST:
		if (env->read_only)
			return cap_deny(why, SOR_ERR_READ_ONLY);
		if (!env->system_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		if (has_missing(env, SOR_MISS_STATE_PERSIST))
			return cap_deny(why, SOR_ERR_NOT_PERSISTED);
		return cap_allow(why);

	case SOR_CAP_STICKERS:
		if (env->mode != SOR_MODE_PLAYER)
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		if (!env->player_connected)
			return cap_deny(why, SOR_ERR_NOT_CONNECTED);
		if (has_missing(env, SOR_MISS_STICKERS))
			return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
		return cap_allow(why);

	case SOR_CAP_COUNT:
		break;
	}
	return cap_deny(why, SOR_ERR_INVALID_ARG);
}

bool sor_cap_dsd(const struct sor_cap_env *env, enum sor_err_code *why)
{
	if (!env)
		return cap_deny(why, SOR_ERR_INVALID_ARG);
	if (!env->build_has_dsd || has_missing(env, SOR_MISS_DSD))
		return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
	if (env->mode != SOR_MODE_PLAYER)
		return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
	if (!env->player_connected)
		return cap_deny(why, SOR_ERR_NOT_CONNECTED);
	if (env->output_kind != SOR_OUT_DAC)
		return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
	return cap_allow(why);
}

bool sor_cap_beam(const struct sor_cap_env *env, enum sor_err_code *why)
{
	if (!env)
		return cap_deny(why, SOR_ERR_INVALID_ARG);
	if (!env->build_has_beam || has_missing(env, SOR_MISS_BEAM))
		return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
	if (!env->system_connected)
		return cap_deny(why, SOR_ERR_NOT_CONNECTED);
	if (has_missing(env, SOR_MISS_WIFI))
		return cap_deny(why, SOR_ERR_UNSUPPORTED_MODE);
	return cap_allow(why);
}
