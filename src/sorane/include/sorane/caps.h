/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Pure capability evaluator for libsorane.
 *
 * Evaluates enum sor_cap (and deferred optional features) against a copied
 * struct sor_cap_env snapshot, returning a boolean and a stable numeric
 * enum sor_err_code (never English prose). Pure ISO C11; zero LVGL deps.
 */
#ifndef SORANE_CAPS_H
#define SORANE_CAPS_H

#include <sorane/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Active device operating mode. */
enum sor_mode {
	SOR_MODE_PLAYER  = 0,
	SOR_MODE_STORAGE = 1,
	SOR_MODE_USBDAC  = 2,
	SOR_MODE_BTRX    = 3,
	SOR_MODE_AIRPLAY = 4,
	SOR_MODE_RTP     = 5
};

/* Bitmask flags describing runtime-unavailable subsystems or assets. */
enum sor_cap_missing {
	SOR_MISS_NONE          = 0u,
	SOR_MISS_DB_FILE       = 1u << 0,
	SOR_MISS_EQ            = 1u << 1,
	SOR_MISS_BLUETOOTH     = 1u << 2,
	SOR_MISS_WIFI          = 1u << 3,
	SOR_MISS_AIRPLAY       = 1u << 4,
	SOR_MISS_RTP           = 1u << 5,
	SOR_MISS_USB_DAC       = 1u << 6,
	SOR_MISS_OTA           = 1u << 7,
	SOR_MISS_SETTINGS      = 1u << 8,
	SOR_MISS_STATE_PERSIST = 1u << 9,
	SOR_MISS_STICKERS      = 1u << 10,
	SOR_MISS_DSD           = 1u << 11,
	SOR_MISS_BEAM          = 1u << 12
};

struct sor_cap_env {
	bool player_connected;
	bool system_connected;
	bool read_only;
	enum sor_mode mode;
	bool build_has_ota;
	bool build_has_dsd;
	bool build_has_beam;
	bool sd_mounted;
	bool kernel_mainline;
	enum sor_out output_kind;
	uint32_t missing; /* bitmask of enum sor_cap_missing */
};

/* Initializes *env to a clean, disconnected player-mode baseline. */
void sor_cap_env_init(struct sor_cap_env *env);

/*
 * Evaluates cap against env.
 * When returning true, sets *why = SOR_ERR_NONE (if why != NULL).
 * When returning false, sets *why to a stable enum sor_err_code (if why != NULL).
 */
bool sor_cap_check(const struct sor_cap_env *env, enum sor_cap cap,
		   enum sor_err_code *why);

/* Evaluates deferred DSD playback support against env. */
bool sor_cap_dsd(const struct sor_cap_env *env, enum sor_err_code *why);

/* Evaluates optional Beam feature support against env. */
bool sor_cap_beam(const struct sor_cap_env *env, enum sor_err_code *why);

#ifdef __cplusplus
}
#endif

#endif /* SORANE_CAPS_H */
