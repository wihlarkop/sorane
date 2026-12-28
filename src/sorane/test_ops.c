/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Standalone unit tests for libsorane operation tracker (ops.c).
 * Zero LVGL or MPD dependencies; pure ISO C11.
 */
#include <sorane/core.h>
#include <sorane/ops.h>

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static void test_allocate_nonzero_and_monotonic(void)
{
	struct sor_ops ops;
	sor_op a, b, c;

	sor_ops_init(&ops);
	assert(sor_ops_count(&ops) == 0);
	assert(sor_ops_generation(&ops, SOR_SVC_PLAYER) == 1);
	assert(sor_ops_generation(&ops, SOR_SVC_SYSTEM) == 1);
	assert(sor_ops_generation(&ops, SOR_SVC_COUNT) == 0);

	a = sor_ops_submit(&ops, SOR_SVC_PLAYER, 0);
	b = sor_ops_submit(&ops, SOR_SVC_SYSTEM, 1000);
	assert(a != 0 && b != 0 && b > a);
	assert(sor_ops_count(&ops) == 2);
	assert(sor_ops_is_pending(&ops, a));
	assert(sor_ops_is_pending(&ops, b));
	assert(!sor_ops_is_pending(&ops, 0));

	/* Wraparound past UINT32_MAX must never yield 0. */
	ops.next_id = UINT32_MAX;
	c = sor_ops_submit(&ops, SOR_SVC_PLAYER, 0);
	assert(c == UINT32_MAX);
	assert(ops.next_id == 1);
	assert(sor_ops_count(&ops) == 3);

	/* Invalid arguments return 0. */
	assert(sor_ops_submit(NULL, SOR_SVC_PLAYER, 0) == 0);
	assert(sor_ops_submit(&ops, SOR_SVC_COUNT, 0) == 0);
}

static void test_complete_done(void)
{
	struct sor_ops ops;
	struct sor_result in, out;
	sor_op op;

	sor_ops_init(&ops);
	op = sor_ops_submit(&ops, SOR_SVC_PLAYER, 5000);
	assert(op != 0);

	sor_result_ok(&in, 0, 3, 3, true);
	assert(sor_ops_complete(&ops, op, &in, &out));
	assert(out.op == op);
	assert(out.status == SOR_DONE);
	assert(out.code == SOR_ERR_NONE);
	assert(out.requested == 3 && out.done == 3 && out.persisted);
	assert(!sor_ops_is_pending(&ops, op));
	assert(sor_ops_count(&ops) == 0);

	/* Double-complete must fail. */
	assert(!sor_ops_complete(&ops, op, &in, &out));

	/* Non-terminal status must be rejected and leave op pending. */
	op = sor_ops_submit(&ops, SOR_SVC_PLAYER, 0);
	sor_result_init(&in, op, (enum sor_status)99, SOR_ERR_NONE, 0, 0, false, NULL);
	assert(!sor_ops_complete(&ops, op, &in, &out));
	assert(sor_ops_is_pending(&ops, op));
}

static void test_coalescing_superseded(void)
{
	struct sor_ops ops;
	struct sor_result sup, res;
	bool did = false;
	sor_op v1, v2, s1;

	sor_ops_init(&ops);

	v1 = sor_ops_submit_coalesced(&ops, SOR_SVC_SYSTEM, SOR_COALESCE_VOLUME,
				      1000, &sup, &did);
	assert(v1 != 0 && !did);
	assert(sor_ops_count(&ops) == 1);

	/* Different key must not supersede volume. */
	s1 = sor_ops_submit_coalesced(&ops, SOR_SVC_SYSTEM, SOR_COALESCE_SKIP,
				      1000, &sup, &did);
	assert(s1 != 0 && !did);
	assert(sor_ops_count(&ops) == 2);

	/* Second volume command supersedes v1 and reuses its slot. */
	v2 = sor_ops_submit_coalesced(&ops, SOR_SVC_SYSTEM, SOR_COALESCE_VOLUME,
				      2000, &sup, &did);
	assert(v2 != 0 && v2 != v1 && did);
	assert(sup.op == v1);
	assert(sup.status == SOR_SUPERSEDED);
	assert(sor_ops_count(&ops) == 2);
	assert(!sor_ops_is_pending(&ops, v1));
	assert(sor_ops_is_pending(&ops, v2));
	assert(sor_ops_is_pending(&ops, s1));

	/* v2 completes normally. */
	sor_result_ok(&res, v2, 1, 1, true);
	assert(sor_ops_complete(&ops, v2, &res, &sup));
	assert(sup.status == SOR_DONE && sup.op == v2);
}

static void test_disconnect_unknown(void)
{
	struct sor_ops ops;
	struct sor_result results[4];
	sor_op p1, p2, sys1;
	size_t n;

	sor_ops_init(&ops);
	p1 = sor_ops_submit(&ops, SOR_SVC_PLAYER, 5000);
	p2 = sor_ops_submit(&ops, SOR_SVC_PLAYER, 6000);
	sys1 = sor_ops_submit(&ops, SOR_SVC_SYSTEM, 5000);
	assert(p1 != 0 && p2 != 0 && sys1 != 0);

	/* Only player ops are marked UNKNOWN; system op remains pending. */
	n = sor_ops_on_disconnect(&ops, SOR_SVC_PLAYER, results, 4);
	assert(n == 2);
	for (size_t i = 0; i < n; i++) {
		assert(results[i].status == SOR_UNKNOWN);
		assert(results[i].status != SOR_FAILED);
		assert(results[i].code == SOR_ERR_CONNECTION_LOST);
		assert(results[i].op == p1 || results[i].op == p2);
	}
	assert(!sor_ops_is_pending(&ops, p1));
	assert(!sor_ops_is_pending(&ops, p2));
	assert(sor_ops_is_pending(&ops, sys1));
	assert(sor_ops_count(&ops) == 1);

	/* Truncated output buffer still clears all pending ops for the service. */
	p1 = sor_ops_submit(&ops, SOR_SVC_SYSTEM, 0);
	assert(p1 != 0);
	n = sor_ops_on_disconnect(&ops, SOR_SVC_SYSTEM, results, 1);
	assert(n == 2);
	assert(results[0].status == SOR_UNKNOWN);
	assert(sor_ops_count(&ops) == 0);
}

static void test_timeout_sweep_unknown(void)
{
	struct sor_ops ops;
	struct sor_result expired[4];
	sor_op due1, due2, later, forever;
	size_t n;

	sor_ops_init(&ops);
	due1 = sor_ops_submit(&ops, SOR_SVC_PLAYER, 100);
	due2 = sor_ops_submit(&ops, SOR_SVC_SYSTEM, 200);
	later = sor_ops_submit(&ops, SOR_SVC_PLAYER, 201);
	forever = sor_ops_submit(&ops, SOR_SVC_PLAYER, 0);

	n = sor_ops_sweep(&ops, 200, expired, 4);
	assert(n == 2);
	for (size_t i = 0; i < n; i++) {
		assert(expired[i].status == SOR_UNKNOWN);
		assert(expired[i].status != SOR_FAILED);
		assert(expired[i].code == SOR_ERR_TIMEOUT);
		assert(expired[i].op == due1 || expired[i].op == due2);
	}
	assert(!sor_ops_is_pending(&ops, due1));
	assert(!sor_ops_is_pending(&ops, due2));
	assert(sor_ops_is_pending(&ops, later));
	assert(sor_ops_is_pending(&ops, forever));
	assert(sor_ops_count(&ops) == 2);
}

static void test_generation_mismatch_ignored(void)
{
	struct sor_ops ops;
	struct sor_result in, out;
	sor_op op1, op2;
	uint32_t g1, g2;

	sor_ops_init(&ops);
	g1 = sor_ops_generation(&ops, SOR_SVC_PLAYER);
	op1 = sor_ops_submit(&ops, SOR_SVC_PLAYER, 0);

	g2 = sor_ops_on_reconnect(&ops, SOR_SVC_PLAYER);
	assert(g2 == g1 + 1);
	op2 = sor_ops_submit(&ops, SOR_SVC_PLAYER, 0);

	/* Completing op2 with old generation g1 must be ignored. */
	sor_result_ok(&in, op2, 1, 1, true);
	assert(!sor_ops_complete_gen(&ops, op2, g1, &in, &out));
	assert(sor_ops_is_pending(&ops, op2));

	/* Completing op1 with new generation g2 must be ignored. */
	sor_result_ok(&in, op1, 1, 1, true);
	assert(!sor_ops_complete_gen(&ops, op1, g2, &in, &out));
	assert(sor_ops_is_pending(&ops, op1));

	/* Matching generation succeeds. */
	assert(sor_ops_complete_gen(&ops, op1, g1, &in, &out));
	assert(out.status == SOR_DONE && out.op == op1);
	sor_result_ok(&in, op2, 1, 1, true);
	assert(sor_ops_complete_gen(&ops, op2, g2, &in, &out));
	assert(out.status == SOR_DONE && out.op == op2);
	assert(sor_ops_count(&ops) == 0);

	/* Generation wraparound skips 0. */
	ops.generation[SOR_SVC_PLAYER] = UINT32_MAX;
	assert(sor_ops_on_reconnect(&ops, SOR_SVC_PLAYER) == 1);
}

static void test_capacity_full_and_coalesce_reuse(void)
{
	struct sor_ops ops;
	struct sor_result sup;
	bool did = false;
	sor_op first_coalesced;
	sor_op replacement;

	sor_ops_init(&ops);
	first_coalesced = sor_ops_submit_coalesced(&ops, SOR_SVC_PLAYER,
						   SOR_COALESCE_SKIP, 0,
						   &sup, &did);
	assert(first_coalesced != 0 && !did);

	for (size_t i = 1; i < SOR_OPS_MAX; i++)
		assert(sor_ops_submit(&ops, SOR_SVC_PLAYER, 0) != 0);

	assert(sor_ops_count(&ops) == SOR_OPS_MAX);
	assert(sor_ops_submit(&ops, SOR_SVC_PLAYER, 0) == 0);
	assert(sor_ops_submit_coalesced(&ops, SOR_SVC_PLAYER,
					SOR_COALESCE_VOLUME, 0,
					&sup, &did) == 0);

	/* Superseding an existing coalesced key succeeds even when full. */
	replacement = sor_ops_submit_coalesced(&ops, SOR_SVC_PLAYER,
					       SOR_COALESCE_SKIP, 0,
					       &sup, &did);
	assert(replacement != 0 && did);
	assert(sup.op == first_coalesced && sup.status == SOR_SUPERSEDED);
	assert(sor_ops_count(&ops) == SOR_OPS_MAX);
}

static void test_cancel(void)
{
	struct sor_ops ops;
	struct sor_result out;
	sor_op op;

	sor_ops_init(&ops);
	op = sor_ops_submit(&ops, SOR_SVC_PLAYER, 5000);
	assert(sor_ops_cancel(&ops, op, &out));
	assert(out.op == op);
	assert(out.status == SOR_CANCELLED);
	assert(out.code == SOR_ERR_NONE);
	assert(!sor_ops_is_pending(&ops, op));
	assert(sor_ops_count(&ops) == 0);
	assert(!sor_ops_cancel(&ops, op, &out));
}

int main(void)
{
	test_allocate_nonzero_and_monotonic();
	test_complete_done();
	test_coalescing_superseded();
	test_disconnect_unknown();
	test_timeout_sweep_unknown();
	test_generation_mismatch_ignored();
	test_capacity_full_and_coalesce_reuse();
	test_cancel();
	puts("test_ops: ok");
	return 0;
}
