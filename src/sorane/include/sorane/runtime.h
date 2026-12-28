/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Unified deterministic, LVGL-free runtime facade for Sorane Next.
 *
 * Composes operation tracking, bounded event queue, capability gating,
 * bounded persistence store, theme tokens, memory/cover budget checks,
 * player/system snapshots, DTS-CD pre-flight scanning, and fail-closed
 * OTA manifest admission.
 *
 * Pure ISO C11: zero LVGL, zero POSIX socket/thread dependencies.
 */
#ifndef SORANE_RUNTIME_H
#define SORANE_RUNTIME_H

#include <sorane/caps.h>
#include <sorane/core.h>
#include <sorane/events.h>
#include <sorane/membudget.h>
#include <sorane/ops.h>
#include <sorane/ota_manifest.h>
#include <sorane/store.h>
#include <sorane/theme.h>
#include <sorane/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Forward declaration from src/sorane/dts_detect.h (include it to inspect). */
struct sor_dts_result;

/* Policy parameters for fail-closed OTA manifest admission. */
struct sor_ota_policy_ctx {
	uint64_t installed_seq;
	const char *installed_built;
	bool require_signed;
	bool require_clean;
	const char *const *allowed_keyids;
	size_t allowed_count;
};

/* Unified value-based runtime facade (caller holds any required lock). */
struct sor_runtime {
	struct sor_ops ops;
	struct sor_event_queue events;
	struct sor_cap_env caps;
	struct sor_store *store;
	struct sor_theme_tokens theme;
	struct sor_mem_snapshot mem;
	struct sor_mem_config mem_cfg;
	struct sor_player player;
	struct sor_system system;
	bool initialized;
};

/* --- Lifecycle --- */

/*
 * Initializes *rt with clean disconnected player/system snapshots, default
 * theme preset, fresh store, and empty event/op queues.
 * store_caps and mem_cfg may be NULL to use defaults.
 * Returns 0 on success, or negative -SOR_ERR_* on failure.
 */
int sor_rt_init(struct sor_runtime *rt,
		const struct sor_store_caps *store_caps,
		const struct sor_mem_config *mem_cfg);

/* Releases internal resources (store) and zeroes *rt. Safe on zeroed rt. */
void sor_rt_destroy(struct sor_runtime *rt);

/* --- Snapshots & service lifecycle --- */

/*
 * Applies a player snapshot if its generation matches current SOR_SVC_PLAYER
 * generation (or snap->generation == 0 to stamp current) and its revision is
 * not older than current. Syncs caps.player_connected and emits SOR_EV_PLAYER.
 * Returns false if rejected as invalid or stale.
 */
bool sor_rt_apply_player_snapshot(struct sor_runtime *rt,
				  const struct sor_player *snap);

/*
 * Applies a system snapshot if its generation matches current SOR_SVC_SYSTEM
 * generation (or snap->generation == 0 to stamp current) and its revision is
 * not older than current. Syncs caps.system_connected & output_kind, and
 * emits SOR_EV_SYSTEM. Returns false if rejected as invalid or stale.
 */
bool sor_rt_apply_system_snapshot(struct sor_runtime *rt,
				  const struct sor_system *snap);

/*
 * Marks svc disconnected, invalidates all in-flight operations for svc as
 * SOR_UNKNOWN / SOR_ERR_CONNECTION_LOST, emits SOR_EV_DISCONNECTED followed by
 * SOR_EV_RESULT for each invalidated op, and copies up to max_out results to
 * out (safe when out == NULL && max_out == 0).
 * Returns total number of invalidated operations.
 */
size_t sor_rt_on_service_disconnect(struct sor_runtime *rt,
				    enum sor_service svc,
				    struct sor_result *out, size_t max_out);

/*
 * Advances generation for svc, marks svc connected, bumps snapshot revision,
 * syncs capability flag, and emits SOR_EV_RECONNECTED.
 * Returns the new generation, or 0 on invalid arguments.
 */
uint32_t sor_rt_on_service_reconnect(struct sor_runtime *rt,
				     enum sor_service svc);

/* --- Operations & event bus --- */

/* Submits a non-coalesced operation. Returns 0 on error or full table. */
sor_op sor_rt_submit_op(struct sor_runtime *rt, enum sor_service svc,
			int64_t deadline_ms);

/*
 * Submits a coalesced operation. If an older pending op for the same
 * (svc, current generation, coalesce_key) is superseded, emits SOR_EV_RESULT
 * with SOR_SUPERSEDED and writes it to *superseded_out (setting *did_supersede
 * to true if non-NULL).
 */
sor_op sor_rt_submit_coalesced(struct sor_runtime *rt, enum sor_service svc,
			       uint32_t coalesce_key, int64_t deadline_ms,
			       struct sor_result *superseded_out,
			       bool *did_supersede);

/*
 * Completes a pending operation with terminal result *in.
 * When generation != 0, ignores stale completions whose recorded generation
 * does not match (returning false without emitting an event).
 * When accepted, copies finalized result to *out (if non-NULL) and emits
 * SOR_EV_RESULT.
 */
bool sor_rt_complete_op(struct sor_runtime *rt, sor_op op, uint32_t generation,
			const struct sor_result *in, struct sor_result *out);

/*
 * Sweeps expired pending operations (deadline_ms > 0 && now_ms >= deadline_ms).
 * Each expired op emits SOR_EV_RESULT with SOR_UNKNOWN / SOR_ERR_TIMEOUT.
 * Returns total number of expired operations.
 */
size_t sor_rt_tick(struct sor_runtime *rt, int64_t now_ms);

/* Pops the oldest pending event into *out. Returns false if empty/invalid. */
bool sor_rt_pop_event(struct sor_runtime *rt, struct sor_event *out);

/* --- Capabilities & theme --- */

/* Queries capability cap against current runtime capability environment. */
bool sor_rt_can(const struct sor_runtime *rt, enum sor_cap cap,
		enum sor_err_code *why);

/*
 * Switches active theme preset (preset_id may be NULL to keep current preset)
 * and optional named accent (accent_id may be NULL or "" for preset default).
 * Fails without modifying rt->theme if either identifier is unknown.
 * Emits SOR_EV_SETTINGS with key="theme" on success.
 */
bool sor_rt_set_theme(struct sor_runtime *rt, const char *preset_id,
		      const char *accent_id);

/* --- Store helpers --- */

/* Records a play in bounded history. Returns 0 or negative -SOR_ERR_*. */
int sor_rt_record_play(struct sor_runtime *rt, const char *uri,
		       int64_t played_at);

/* Toggles a favorite URI. Returns 0 or negative -SOR_ERR_*. */
int sor_rt_toggle_favorite(struct sor_runtime *rt, const char *uri,
			   int64_t now, bool *is_fav_out);

/* --- Memory / cover budget --- */

/* Evaluates cover decode admission against current rt->mem and rt->mem_cfg. */
enum sor_mem_verdict sor_rt_check_cover(const struct sor_runtime *rt,
					enum sor_cover_codec codec,
					uint32_t w, uint32_t h,
					uint32_t bytes_per_pixel,
					uint64_t encoded_file_bytes,
					uint32_t out_side_px,
					struct sor_mem_cover_check *detail);

/* --- Pre-flight admission helpers --- */

/*
 * Scans a PCM16-LE / RIFF WAVE buffer for disguised DTS-CD / IEC 61937 audio.
 * Returns SOR_REJECTED (with out_result->code = SOR_ERR_UNSUPPORTED_MODE) when
 * DTS-CD is detected; SOR_PARTIAL (SOR_ERR_PARTIAL_ITEMS) when a candidate
 * sync word is seen without confirmation (SOR_DTS_MAYBE) or the scan is
 * incomplete/truncated (SOR_DTS_INCONCLUSIVE); SOR_DONE (SOR_ERR_NONE) only
 * after a completed scan with no DTS detected; SOR_REJECTED
 * (SOR_ERR_INVALID_ARG) when buf == NULL && len > 0; SOR_UNKNOWN on an
 * unrecognized detector status.
 * out_result and out_dts may be NULL.
 */
enum sor_status sor_rt_scan_wav_dts(const struct sor_runtime *rt,
				    const uint8_t *buf, size_t len,
				    struct sor_result *out_result,
				    struct sor_dts_result *out_dts);

/*
 * Fail-closed OTA manifest parser and policy admission check.
 * Rejects immediately with SOR_UNAVAILABLE / SOR_ERR_UNSUPPORTED_MODE when
 * !rt->caps.build_has_ota or (rt->caps.missing & SOR_MISS_OTA) != 0.
 * When policy == NULL, enforces strict signed+clean policy with empty trust
 * store (fails closed).
 * Always zeroes *out_manifest on failure. out_manifest, out_ota_err, and
 * out_result may be NULL.
 */
enum sor_status sor_rt_check_ota_manifest(
	const struct sor_runtime *rt,
	const char *manifest_text, size_t manifest_len,
	const struct sor_ota_policy_ctx *policy,
	struct sor_ota_manifest *out_manifest,
	enum sor_ota_err *out_ota_err,
	struct sor_result *out_result);

#ifdef __cplusplus
}
#endif

#endif /* SORANE_RUNTIME_H */
