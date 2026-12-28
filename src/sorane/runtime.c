/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Unified deterministic, LVGL-free runtime facade for Sorane Next.
 */
#include <sorane/runtime.h>

#include <sorane/dts_detect.h>

#include <stdio.h>
#include <string.h>

static void emit_simple_event(struct sor_runtime *rt, enum sor_event_type type,
			      uint32_t generation, uint32_t revision,
			      const char *key)
{
	struct sor_event ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = type;
	ev.generation = generation;
	ev.revision = revision;
	if (key && key[0] != '\0')
		snprintf(ev.key, sizeof(ev.key), "%s", key);
	(void)sor_evq_push(&rt->events, &ev);
}

static void emit_result_event(struct sor_runtime *rt, uint32_t generation,
			      uint32_t revision, const struct sor_result *res)
{
	struct sor_event ev;

	if (!res)
		return;
	memset(&ev, 0, sizeof(ev));
	ev.type = SOR_EV_RESULT;
	ev.generation = generation;
	ev.revision = revision;
	ev.op = res->op;
	ev.result = *res;
	(void)sor_evq_push(&rt->events, &ev);
}

static bool find_op_meta(const struct sor_ops *ops, sor_op op,
			 enum sor_service *svc_out, uint32_t *gen_out)
{
	size_t i;

	if (!ops || op == 0u)
		return false;
	for (i = 0u; i < SOR_OPS_MAX; i++) {
		if (ops->slots[i].in_use && ops->slots[i].op == op) {
			if (svc_out)
				*svc_out = ops->slots[i].service;
			if (gen_out)
				*gen_out = ops->slots[i].generation;
			return true;
		}
	}
	return false;
}

static uint32_t service_revision(const struct sor_runtime *rt,
				 enum sor_service svc)
{
	if (svc == SOR_SVC_PLAYER)
		return rt->player.revision;
	if (svc == SOR_SVC_SYSTEM)
		return rt->system.revision;
	return 0u;
}

static const char *service_name(enum sor_service svc)
{
	if (svc == SOR_SVC_PLAYER)
		return "player";
	if (svc == SOR_SVC_SYSTEM)
		return "system";
	return "";
}

static int map_ota_err_to_code(enum sor_ota_err err)
{
	switch (err) {
	case SOR_OTA_OK:
		return SOR_ERR_NONE;
	case SOR_OTA_ERR_UNSIGNED:
	case SOR_OTA_ERR_UNKNOWN_KEYID:
	case SOR_OTA_ERR_BAD_KEYID:
	case SOR_OTA_ERR_BAD_SIG:
		return SOR_ERR_AUTH;
	case SOR_OTA_ERR_DOWNGRADE:
		return SOR_ERR_STALE_VERSION;
	case SOR_OTA_ERR_TOO_LARGE:
	case SOR_OTA_ERR_TRUNCATED:
	case SOR_OTA_ERR_DIRTY:
		return SOR_ERR_REJECTED;
	case SOR_OTA_ERR_ARG:
	case SOR_OTA_ERR_SYNTAX:
	case SOR_OTA_ERR_UNKNOWN_KEY:
	case SOR_OTA_ERR_DUPLICATE_KEY:
	case SOR_OTA_ERR_MISSING_FIELD:
	case SOR_OTA_ERR_BAD_NAME:
	case SOR_OTA_ERR_BAD_SHA256:
	case SOR_OTA_ERR_BAD_SIZE:
	case SOR_OTA_ERR_BAD_BUILT:
	case SOR_OTA_ERR_BAD_COMMIT:
	case SOR_OTA_ERR_BAD_VERSION:
	case SOR_OTA_ERR_BAD_SEQ:
		return SOR_ERR_INVALID_ARG;
	}
	return SOR_ERR_REJECTED;
}

int sor_rt_init(struct sor_runtime *rt,
		const struct sor_store_caps *store_caps,
		const struct sor_mem_config *mem_cfg)
{
	const struct sor_theme_tokens *preset;

	if (!rt)
		return -SOR_ERR_INVALID_ARG;

	memset(rt, 0, sizeof(*rt));

	rt->store = sor_store_new(store_caps);
	if (!rt->store)
		return -SOR_ERR_NO_MEMORY;

	sor_ops_init(&rt->ops);
	sor_evq_init(&rt->events);
	sor_cap_env_init(&rt->caps);
	sor_mem_snapshot_init(&rt->mem);

	if (mem_cfg)
		rt->mem_cfg = *mem_cfg;
	else
		sor_mem_config_default(&rt->mem_cfg);

	preset = sor_theme_preset_at(0u);
	if (preset)
		rt->theme = *preset;

	rt->player.generation = sor_ops_generation(&rt->ops, SOR_SVC_PLAYER);
	rt->system.generation = sor_ops_generation(&rt->ops, SOR_SVC_SYSTEM);
	rt->player.connected = false;
	rt->system.connected = false;
	rt->caps.player_connected = false;
	rt->caps.system_connected = false;
	rt->initialized = true;
	return 0;
}

void sor_rt_destroy(struct sor_runtime *rt)
{
	if (!rt)
		return;
	if (rt->store) {
		sor_store_free(rt->store);
		rt->store = NULL;
	}
	memset(rt, 0, sizeof(*rt));
}

bool sor_rt_apply_player_snapshot(struct sor_runtime *rt,
				  const struct sor_player *snap)
{
	uint32_t cur_gen;
	uint32_t next_rev;

	if (!rt || !rt->initialized || !snap)
		return false;

	cur_gen = sor_ops_generation(&rt->ops, SOR_SVC_PLAYER);
	if (snap->generation != 0u && snap->generation != cur_gen)
		return false;

	if (snap->revision != 0u && snap->revision < rt->player.revision)
		return false;

	next_rev = (snap->revision > rt->player.revision)
		? snap->revision
		: (rt->player.revision + 1u);

	rt->player = *snap;
	rt->player.generation = cur_gen;
	rt->player.revision = next_rev;
	rt->caps.player_connected = rt->player.connected;

	emit_simple_event(rt, SOR_EV_PLAYER, rt->player.generation,
			  rt->player.revision, "player");
	return true;
}

bool sor_rt_apply_system_snapshot(struct sor_runtime *rt,
				  const struct sor_system *snap)
{
	uint32_t cur_gen;
	uint32_t next_rev;

	if (!rt || !rt->initialized || !snap)
		return false;

	cur_gen = sor_ops_generation(&rt->ops, SOR_SVC_SYSTEM);
	if (snap->generation != 0u && snap->generation != cur_gen)
		return false;

	if (snap->revision != 0u && snap->revision < rt->system.revision)
		return false;

	next_rev = (snap->revision > rt->system.revision)
		? snap->revision
		: (rt->system.revision + 1u);

	rt->system = *snap;
	rt->system.generation = cur_gen;
	rt->system.revision = next_rev;
	rt->caps.system_connected = rt->system.connected;
	rt->caps.output_kind = rt->system.out;

	emit_simple_event(rt, SOR_EV_SYSTEM, rt->system.generation,
			  rt->system.revision, "system");
	return true;
}

size_t sor_rt_on_service_disconnect(struct sor_runtime *rt,
				    enum sor_service svc,
				    struct sor_result *out, size_t max_out)
{
	struct sor_result invalidated[SOR_OPS_MAX];
	uint32_t gen;
	uint32_t rev;
	size_t n;
	size_t i;

	if (!rt || !rt->initialized || svc >= SOR_SVC_COUNT)
		return 0u;

	if (!out && max_out > 0u)
		return 0u;

	gen = sor_ops_generation(&rt->ops, svc);
	if (svc == SOR_SVC_PLAYER) {
		rt->player.connected = false;
		rt->player.generation = gen;
		rt->player.revision++;
		rt->caps.player_connected = false;
		rev = rt->player.revision;
	} else {
		rt->system.connected = false;
		rt->system.generation = gen;
		rt->system.revision++;
		rt->caps.system_connected = false;
		rev = rt->system.revision;
	}

	n = sor_ops_on_disconnect(&rt->ops, svc, invalidated, SOR_OPS_MAX);
	emit_simple_event(rt, SOR_EV_DISCONNECTED, gen, rev, service_name(svc));

	for (i = 0u; i < n; i++) {
		emit_result_event(rt, gen, rev, &invalidated[i]);
		if (out && i < max_out)
			out[i] = invalidated[i];
	}

	return n;
}

uint32_t sor_rt_on_service_reconnect(struct sor_runtime *rt,
				     enum sor_service svc)
{
	uint32_t gen;
	uint32_t rev;

	if (!rt || !rt->initialized || svc >= SOR_SVC_COUNT)
		return 0u;

	gen = sor_ops_on_reconnect(&rt->ops, svc);
	if (gen == 0u)
		return 0u;

	if (svc == SOR_SVC_PLAYER) {
		rt->player.generation = gen;
		rt->player.connected = true;
		rt->player.revision++;
		rt->caps.player_connected = true;
		rev = rt->player.revision;
	} else {
		rt->system.generation = gen;
		rt->system.connected = true;
		rt->system.revision++;
		rt->caps.system_connected = true;
		rev = rt->system.revision;
	}

	emit_simple_event(rt, SOR_EV_RECONNECTED, gen, rev, service_name(svc));
	return gen;
}

sor_op sor_rt_submit_op(struct sor_runtime *rt, enum sor_service svc,
			int64_t deadline_ms)
{
	if (!rt || !rt->initialized)
		return 0u;
	return sor_ops_submit(&rt->ops, svc, deadline_ms);
}

sor_op sor_rt_submit_coalesced(struct sor_runtime *rt, enum sor_service svc,
			       uint32_t coalesce_key, int64_t deadline_ms,
			       struct sor_result *superseded_out,
			       bool *did_supersede)
{
	struct sor_result sup;
	bool replaced = false;
	sor_op op;

	if (did_supersede)
		*did_supersede = false;
	if (!rt || !rt->initialized)
		return 0u;

	memset(&sup, 0, sizeof(sup));
	op = sor_ops_submit_coalesced(&rt->ops, svc, coalesce_key, deadline_ms,
				      &sup, &replaced);
	if (replaced) {
		uint32_t gen = sor_ops_generation(&rt->ops, svc);
		uint32_t rev = service_revision(rt, svc);
		emit_result_event(rt, gen, rev, &sup);
		if (superseded_out)
			*superseded_out = sup;
		if (did_supersede)
			*did_supersede = true;
	}
	return op;
}

bool sor_rt_complete_op(struct sor_runtime *rt, sor_op op, uint32_t generation,
			const struct sor_result *in, struct sor_result *out)
{
	enum sor_service svc = SOR_SVC_PLAYER;
	uint32_t op_gen = 0u;
	struct sor_result finalized;
	bool ok;

	if (!rt || !rt->initialized || !in)
		return false;

	(void)find_op_meta(&rt->ops, op, &svc, &op_gen);
	memset(&finalized, 0, sizeof(finalized));

	if (generation != 0u)
		ok = sor_ops_complete_gen(&rt->ops, op, generation, in,
					  &finalized);
	else
		ok = sor_ops_complete(&rt->ops, op, in, &finalized);

	if (!ok)
		return false;

	if (out)
		*out = finalized;
	emit_result_event(rt, op_gen, service_revision(rt, svc), &finalized);
	return true;
}

size_t sor_rt_tick(struct sor_runtime *rt, int64_t now_ms)
{
	struct sor_result expired[SOR_OPS_MAX];
	enum sor_service svc_map[SOR_OPS_MAX];
	uint32_t gen_map[SOR_OPS_MAX];
	sor_op id_map[SOR_OPS_MAX];
	size_t map_count = 0u;
	size_t n;
	size_t i;

	if (!rt || !rt->initialized)
		return 0u;

	for (i = 0u; i < SOR_OPS_MAX; i++) {
		if (rt->ops.slots[i].in_use) {
			id_map[map_count] = rt->ops.slots[i].op;
			svc_map[map_count] = rt->ops.slots[i].service;
			gen_map[map_count] = rt->ops.slots[i].generation;
			map_count++;
		}
	}

	n = sor_ops_sweep(&rt->ops, now_ms, expired, SOR_OPS_MAX);
	for (i = 0u; i < n; i++) {
		uint32_t gen = 0u;
		uint32_t rev = 0u;
		size_t j;
		for (j = 0u; j < map_count; j++) {
			if (id_map[j] == expired[i].op) {
				gen = gen_map[j];
				rev = service_revision(rt, svc_map[j]);
				break;
			}
		}
		emit_result_event(rt, gen, rev, &expired[i]);
	}

	return n;
}

bool sor_rt_pop_event(struct sor_runtime *rt, struct sor_event *out)
{
	if (!rt || !rt->initialized || !out)
		return false;
	return sor_evq_pop(&rt->events, out);
}

bool sor_rt_can(const struct sor_runtime *rt, enum sor_cap cap,
		enum sor_err_code *why)
{
	if (!rt || !rt->initialized) {
		if (why)
			*why = SOR_ERR_INVALID_ARG;
		return false;
	}
	return sor_cap_check(&rt->caps, cap, why);
}

bool sor_rt_set_theme(struct sor_runtime *rt, const char *preset_id,
		      const char *accent_id)
{
	struct sor_theme_tokens next;

	if (!rt || !rt->initialized)
		return false;

	if (preset_id) {
		const struct sor_theme_tokens *preset =
			sor_theme_preset_find(preset_id);
		if (!preset)
			return false;
		next = *preset;
	} else {
		next = rt->theme;
	}

	if (accent_id && accent_id[0] != '\0') {
		const struct sor_theme_accent *acc =
			sor_theme_accent_find(accent_id);
		if (!acc)
			return false;
		if (!sor_theme_apply_accent(&next, acc->rgb24))
			return false;
	}

	rt->theme = next;
	emit_simple_event(rt, SOR_EV_SETTINGS, rt->system.generation,
			  rt->system.revision, "theme");
	return true;
}

int sor_rt_record_play(struct sor_runtime *rt, const char *uri,
		       int64_t played_at)
{
	if (!rt || !rt->initialized || !rt->store)
		return -SOR_ERR_INVALID_ARG;
	return sor_store_hist_record(rt->store, uri, played_at);
}

int sor_rt_toggle_favorite(struct sor_runtime *rt, const char *uri,
			   int64_t now, bool *is_fav_out)
{
	if (!rt || !rt->initialized || !rt->store)
		return -SOR_ERR_INVALID_ARG;
	return sor_store_fav_toggle(rt->store, uri, now, is_fav_out);
}

enum sor_mem_verdict sor_rt_check_cover(const struct sor_runtime *rt,
					enum sor_cover_codec codec,
					uint32_t w, uint32_t h,
					uint32_t bytes_per_pixel,
					uint64_t encoded_file_bytes,
					uint32_t out_side_px,
					struct sor_mem_cover_check *detail)
{
	if (!rt || !rt->initialized) {
		if (detail) {
			memset(detail, 0, sizeof(*detail));
			detail->verdict = SOR_MEM_SKIP_LOW_MEM;
		}
		return SOR_MEM_SKIP_LOW_MEM;
	}
	return sor_mem_check_cover_ex(&rt->mem, &rt->mem_cfg, codec, w, h,
				      bytes_per_pixel, encoded_file_bytes,
				      out_side_px, detail);
}

enum sor_status sor_rt_scan_wav_dts(const struct sor_runtime *rt,
				    const uint8_t *buf, size_t len,
				    struct sor_result *out_result,
				    struct sor_dts_result *out_dts)
{
	struct sor_dts_result dts;
	enum sor_dts_status st;

	(void)rt;
	memset(&dts, 0, sizeof(dts));

	if (!buf && len > 0u) {
		if (out_dts)
			*out_dts = dts;
		sor_result_err(out_result, 0u, SOR_REJECTED,
			       SOR_ERR_INVALID_ARG, "null wav buffer");
		return SOR_REJECTED;
	}

	st = sor_dts_scan_pcm16_le(buf, len, &dts);
	if (out_dts)
		*out_dts = dts;

	switch (st) {
	case SOR_DTS_DETECTED: {
		char detail[96];
		snprintf(detail, sizeof(detail), "dts-cd blocked: %s",
			 sor_dts_kind_name(dts.kind));
		sor_result_err(out_result, 0u, SOR_REJECTED,
			       SOR_ERR_UNSUPPORTED_MODE, detail);
		return SOR_REJECTED;
	}
	case SOR_DTS_MAYBE: {
		char detail[96];
		snprintf(detail, sizeof(detail), "dts-cd unconfirmed: %s",
			 sor_dts_kind_name(dts.kind));
		sor_result_init(out_result, 0u, SOR_PARTIAL,
				SOR_ERR_PARTIAL_ITEMS, 1, 0, false, detail);
		return SOR_PARTIAL;
	}
	case SOR_DTS_INCONCLUSIVE:
		sor_result_init(out_result, 0u, SOR_PARTIAL,
				SOR_ERR_PARTIAL_ITEMS, 1, 0, false,
				"dts-cd scan inconclusive");
		return SOR_PARTIAL;
	case SOR_DTS_NONE:
		sor_result_ok(out_result, 0u, 1, 1, false);
		return SOR_DONE;
	}

	sor_result_err(out_result, 0u, SOR_UNKNOWN, SOR_ERR_INTERNAL,
		       "dts-cd scan unknown status");
	return SOR_UNKNOWN;
}

enum sor_status sor_rt_check_ota_manifest(
	const struct sor_runtime *rt,
	const char *manifest_text, size_t manifest_len,
	const struct sor_ota_policy_ctx *policy,
	struct sor_ota_manifest *out_manifest,
	enum sor_ota_err *out_ota_err,
	struct sor_result *out_result)
{
	struct sor_ota_manifest m;
	enum sor_ota_err err;
	bool require_signed = true;
	bool require_clean = true;
	uint64_t installed_seq = 0u;
	const char *installed_built = "";
	const char *const *allowed_keyids = NULL;
	size_t allowed_count = 0u;

	if (out_manifest)
		memset(out_manifest, 0, sizeof(*out_manifest));
	if (out_ota_err)
		*out_ota_err = SOR_OTA_OK;

	if (!rt || !rt->initialized || !manifest_text) {
		if (out_ota_err)
			*out_ota_err = SOR_OTA_ERR_ARG;
		sor_result_err(out_result, 0u, SOR_REJECTED,
			       SOR_ERR_INVALID_ARG, "ota invalid argument");
		return SOR_REJECTED;
	}

	if (!rt->caps.build_has_ota ||
	    (rt->caps.missing & SOR_MISS_OTA) != 0u) {
		if (out_ota_err)
			*out_ota_err = SOR_OTA_ERR_ARG;
		sor_result_err(out_result, 0u, SOR_UNAVAILABLE,
			       SOR_ERR_UNSUPPORTED_MODE,
			       "ota disabled in build");
		return SOR_UNAVAILABLE;
	}

	if (policy) {
		installed_seq = policy->installed_seq;
		installed_built = policy->installed_built
			? policy->installed_built
			: "";
		require_signed = policy->require_signed;
		require_clean = policy->require_clean;
		allowed_keyids = policy->allowed_keyids;
		allowed_count = policy->allowed_count;
	}

	err = sor_ota_manifest_parse(manifest_text, manifest_len, &m);
	if (err != SOR_OTA_OK) {
		char detail[96];
		if (out_ota_err)
			*out_ota_err = err;
		snprintf(detail, sizeof(detail), "ota parse: %s",
			 sor_ota_err_name(err));
		sor_result_err(out_result, 0u, SOR_REJECTED,
			       map_ota_err_to_code(err), detail);
		return SOR_REJECTED;
	}

	err = sor_ota_manifest_check_policy(&m, installed_seq, installed_built,
					    require_signed, require_clean,
					    allowed_keyids, allowed_count);
	if (err != SOR_OTA_OK) {
		char detail[96];
		if (out_ota_err)
			*out_ota_err = err;
		snprintf(detail, sizeof(detail), "ota policy: %s",
			 sor_ota_err_name(err));
		sor_result_err(out_result, 0u, SOR_REJECTED,
			       map_ota_err_to_code(err), detail);
		return SOR_REJECTED;
	}

	if (out_manifest)
		*out_manifest = m;
	sor_result_ok(out_result, 0u, 1, 1, false);
	return SOR_DONE;
}
