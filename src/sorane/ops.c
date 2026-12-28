/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Fixed-capacity, allocation-free operation tracker implementation.
 */
#include <sorane/core.h>
#include <sorane/ops.h>

#include <string.h>

static bool service_valid(enum sor_service svc)
{
	return (int)svc >= 0 && svc < SOR_SVC_COUNT;
}

static int find_slot_by_op(const struct sor_ops *ops, sor_op op)
{
	if (op == 0)
		return -1;
	for (int i = 0; i < SOR_OPS_MAX; i++) {
		if (ops->slots[i].in_use && ops->slots[i].op == op)
			return i;
	}
	return -1;
}

static int find_free_slot(const struct sor_ops *ops)
{
	for (int i = 0; i < SOR_OPS_MAX; i++) {
		if (!ops->slots[i].in_use)
			return i;
	}
	return -1;
}

static int find_coalesce_slot(const struct sor_ops *ops, enum sor_service svc,
			      uint32_t generation, uint32_t coalesce_key)
{
	if (coalesce_key == 0)
		return -1;
	for (int i = 0; i < SOR_OPS_MAX; i++) {
		const struct sor_op_entry *e = &ops->slots[i];
		if (e->in_use && e->service == svc &&
		    e->generation == generation &&
		    e->coalesce_key == coalesce_key)
			return i;
	}
	return -1;
}

static sor_op alloc_op_id(struct sor_ops *ops)
{
	sor_op id;

	for (;;) {
		id = ops->next_id++;
		if (ops->next_id == 0)
			ops->next_id = 1;
		if (id != 0 && find_slot_by_op(ops, id) < 0)
			return id;
	}
}

void sor_ops_init(struct sor_ops *ops)
{
	if (!ops)
		return;
	memset(ops, 0, sizeof(*ops));
	ops->next_id = 1;
	for (int i = 0; i < SOR_SVC_COUNT; i++)
		ops->generation[i] = 1;
}

uint32_t sor_ops_generation(const struct sor_ops *ops, enum sor_service svc)
{
	if (!ops || !service_valid(svc))
		return 0;
	return ops->generation[svc];
}

size_t sor_ops_count(const struct sor_ops *ops)
{
	if (!ops)
		return 0;
	return ops->count;
}

bool sor_ops_is_pending(const struct sor_ops *ops, sor_op op)
{
	if (!ops)
		return false;
	return find_slot_by_op(ops, op) >= 0;
}

uint32_t sor_ops_on_reconnect(struct sor_ops *ops, enum sor_service svc)
{
	if (!ops || !service_valid(svc))
		return 0;
	ops->generation[svc]++;
	if (ops->generation[svc] == 0)
		ops->generation[svc] = 1;
	return ops->generation[svc];
}

size_t sor_ops_on_disconnect(struct sor_ops *ops, enum sor_service svc,
			     struct sor_result *out, size_t max_out)
{
	size_t total = 0;

	if (!ops || !service_valid(svc))
		return 0;
	for (int i = 0; i < SOR_OPS_MAX; i++) {
		struct sor_op_entry *e = &ops->slots[i];
		if (!e->in_use || e->service != svc)
			continue;
		if (out && total < max_out) {
			sor_result_err(&out[total], e->op, SOR_UNKNOWN,
				       SOR_ERR_CONNECTION_LOST,
				       "connection lost");
		}
		memset(e, 0, sizeof(*e));
		ops->count--;
		total++;
	}
	return total;
}

sor_op sor_ops_submit(struct sor_ops *ops, enum sor_service svc,
		      int64_t deadline_ms)
{
	return sor_ops_submit_coalesced(ops, svc, SOR_COALESCE_NONE,
					deadline_ms, NULL, NULL);
}

sor_op sor_ops_submit_coalesced(struct sor_ops *ops, enum sor_service svc,
				uint32_t coalesce_key, int64_t deadline_ms,
				struct sor_result *superseded_out,
				bool *did_supersede)
{
	uint32_t gen;
	int slot;
	sor_op id;

	if (did_supersede)
		*did_supersede = false;
	if (!ops || !service_valid(svc))
		return 0;

	gen = ops->generation[svc];
	slot = find_coalesce_slot(ops, svc, gen, coalesce_key);
	if (slot >= 0) {
		sor_op old_op = ops->slots[slot].op;
		id = alloc_op_id(ops);
		if (superseded_out) {
			sor_result_err(superseded_out, old_op, SOR_SUPERSEDED,
				       SOR_ERR_NONE, "coalesced");
		}
		if (did_supersede)
			*did_supersede = true;
		ops->slots[slot].op = id;
		ops->slots[slot].deadline_ms = deadline_ms;
		return id;
	}

	if (ops->count >= SOR_OPS_MAX)
		return 0;
	slot = find_free_slot(ops);
	if (slot < 0)
		return 0;

	id = alloc_op_id(ops);
	ops->slots[slot].in_use = true;
	ops->slots[slot].op = id;
	ops->slots[slot].service = svc;
	ops->slots[slot].generation = gen;
	ops->slots[slot].coalesce_key = coalesce_key;
	ops->slots[slot].deadline_ms = deadline_ms;
	ops->count++;
	return id;
}

static bool complete_slot(struct sor_ops *ops, int slot,
			  const struct sor_result *in, struct sor_result *out)
{
	struct sor_op_entry *e = &ops->slots[slot];

	if (!in || !sor_status_is_terminal(in->status))
		return false;
	if (out) {
		*out = *in;
		out->op = e->op;
		out->detail[sizeof(out->detail) - 1] = '\0';
	}
	memset(e, 0, sizeof(*e));
	ops->count--;
	return true;
}

bool sor_ops_complete(struct sor_ops *ops, sor_op op,
		      const struct sor_result *in, struct sor_result *out)
{
	int slot;

	if (!ops)
		return false;
	slot = find_slot_by_op(ops, op);
	if (slot < 0)
		return false;
	return complete_slot(ops, slot, in, out);
}

bool sor_ops_complete_gen(struct sor_ops *ops, sor_op op, uint32_t generation,
			  const struct sor_result *in, struct sor_result *out)
{
	int slot;

	if (!ops)
		return false;
	slot = find_slot_by_op(ops, op);
	if (slot < 0)
		return false;
	if (ops->slots[slot].generation != generation)
		return false;
	return complete_slot(ops, slot, in, out);
}

bool sor_ops_cancel(struct sor_ops *ops, sor_op op, struct sor_result *out)
{
	int slot;
	struct sor_op_entry *e;

	if (!ops)
		return false;
	slot = find_slot_by_op(ops, op);
	if (slot < 0)
		return false;
	e = &ops->slots[slot];
	if (out)
		sor_result_err(out, e->op, SOR_CANCELLED, SOR_ERR_NONE,
			       "cancelled");
	memset(e, 0, sizeof(*e));
	ops->count--;
	return true;
}

size_t sor_ops_sweep(struct sor_ops *ops, int64_t now_ms,
		     struct sor_result *out, size_t max_out)
{
	size_t total = 0;

	if (!ops)
		return 0;
	for (int i = 0; i < SOR_OPS_MAX; i++) {
		struct sor_op_entry *e = &ops->slots[i];
		if (!e->in_use)
			continue;
		if (e->deadline_ms <= 0 || now_ms < e->deadline_ms)
			continue;
		if (out && total < max_out) {
			sor_result_err(&out[total], e->op, SOR_UNKNOWN,
				       SOR_ERR_TIMEOUT, "timeout");
		}
		memset(e, 0, sizeof(*e));
		ops->count--;
		total++;
	}
	return total;
}
