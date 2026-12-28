/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Fixed-capacity, allocation-free operation tracker for libsorane.
 *
 * Tracks in-flight asynchronous commands with monotonic non-zero sor_op IDs,
 * per-service connection generations, coalescing, deadline sweeps, and
 * disconnect invalidation. Pure ISO C11; zero LVGL or MPD dependencies.
 */
#ifndef SORANE_OPS_H
#define SORANE_OPS_H

#include <sorane/types.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef SOR_OPS_MAX
#define SOR_OPS_MAX 64
#endif

/* Well-known coalescing keys (0 disables coalescing). */
enum sor_coalesce_key {
	SOR_COALESCE_NONE   = 0,
	SOR_COALESCE_SKIP   = 1,
	SOR_COALESCE_VOLUME = 2,
	SOR_COALESCE_SEEK   = 3
};

/* Service domain owning an in-flight operation and its generation counter. */
enum sor_service {
	SOR_SVC_PLAYER = 0,
	SOR_SVC_SYSTEM = 1,
	SOR_SVC_COUNT  = 2
};

struct sor_op_entry {
	bool in_use;
	sor_op op;
	enum sor_service service;
	uint32_t generation;
	uint32_t coalesce_key; /* 0 = not coalesced */
	int64_t deadline_ms;   /* <= 0 = no deadline */
};

/* Value-based tracker; caller holds any required mutex. */
struct sor_ops {
	sor_op next_id;
	uint32_t generation[SOR_SVC_COUNT];
	size_t count;
	struct sor_op_entry slots[SOR_OPS_MAX];
};

/* Resets tracker state. next_id starts at 1; all service generations start at 1. */
void sor_ops_init(struct sor_ops *ops);

/* Returns current generation for svc, or 0 on invalid arguments. */
uint32_t sor_ops_generation(const struct sor_ops *ops, enum sor_service svc);

/* Returns number of currently in-flight operations. */
size_t sor_ops_count(const struct sor_ops *ops);

/* Returns true if op is currently pending in ops. */
bool sor_ops_is_pending(const struct sor_ops *ops, sor_op op);

/*
 * Advances the connection generation for svc (skipping 0 on wraparound).
 * Returns the new generation, or 0 on invalid arguments.
 */
uint32_t sor_ops_on_reconnect(struct sor_ops *ops, enum sor_service svc);

/*
 * Marks all in-flight operations belonging to svc as SOR_UNKNOWN with
 * SOR_ERR_CONNECTION_LOST (never SOR_FAILED) and removes them from ops.
 * Writes up to max_out results to out (safe if out == NULL && max_out == 0).
 * Returns the total number of invalidated operations.
 */
size_t sor_ops_on_disconnect(struct sor_ops *ops, enum sor_service svc,
			     struct sor_result *out, size_t max_out);

/*
 * Allocates and tracks a new non-coalesced operation.
 * deadline_ms <= 0 disables timeout expiration for this op.
 * Returns 0 if ops is invalid, svc is invalid, or capacity (SOR_OPS_MAX) is full.
 */
sor_op sor_ops_submit(struct sor_ops *ops, enum sor_service svc,
		      int64_t deadline_ms);

/*
 * Allocates and tracks a coalesced operation for (svc, coalesce_key).
 * If coalesce_key != 0 and a pending op exists for the same service, current
 * generation, and coalesce_key, the older op is replaced in-place and its
 * SOR_SUPERSEDED result is written to *superseded_out (setting *did_supersede
 * to true if non-NULL). Reusing the slot succeeds even when count == SOR_OPS_MAX.
 * Returns 0 on invalid arguments or when full with no matching op to supersede.
 */
sor_op sor_ops_submit_coalesced(struct sor_ops *ops, enum sor_service svc,
				uint32_t coalesce_key, int64_t deadline_ms,
				struct sor_result *superseded_out,
				bool *did_supersede);

/*
 * Completes a pending op with a terminal result *in.
 * Copies the finalized result into *out (if non-NULL) and removes op.
 * Returns false if op is not pending, in is NULL, or in->status is not terminal.
 */
bool sor_ops_complete(struct sor_ops *ops, sor_op op,
		      const struct sor_result *in, struct sor_result *out);

/*
 * Same as sor_ops_complete(), except the completion is ignored (returning false
 * and leaving the slot untouched) if the pending op's recorded generation does
 * not match generation.
 */
bool sor_ops_complete_gen(struct sor_ops *ops, sor_op op, uint32_t generation,
			  const struct sor_result *in, struct sor_result *out);

/*
 * Cancels a pending op, writing a SOR_CANCELLED result into *out (if non-NULL)
 * and removing op. Returns false if op is not pending.
 */
bool sor_ops_cancel(struct sor_ops *ops, sor_op op, struct sor_result *out);

/*
 * Expires all pending ops with deadline_ms > 0 && now_ms >= deadline_ms.
 * Expired ops emit SOR_UNKNOWN with SOR_ERR_TIMEOUT (never SOR_FAILED) and are
 * removed from ops. Writes up to max_out results to out (safe if out == NULL &&
 * max_out == 0). Returns the total number of expired operations.
 */
size_t sor_ops_sweep(struct sor_ops *ops, int64_t now_ms,
		     struct sor_result *out, size_t max_out);

#ifdef __cplusplus
}
#endif

#endif /* SORANE_OPS_H */
