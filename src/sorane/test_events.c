/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Standalone unit tests for libsorane bounded event ring buffer (events.c).
 * Zero LVGL or MPD dependencies; pure ISO C11.
 */
#include <sorane/events.h>

#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct sor_event make_ev(enum sor_event_type type, uint32_t rev)
{
	struct sor_event ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = type;
	ev.generation = 1;
	ev.revision = rev;
	return ev;
}

static void test_empty_pop_and_peek(void)
{
	struct sor_event_queue q;
	struct sor_event ev;
	struct sor_event_stats st;

	sor_evq_init(&q);
	assert(sor_evq_is_empty(&q));
	assert(!sor_evq_is_full(&q));
	assert(sor_evq_len(&q) == 0);
	assert(!sor_evq_resync_needed(&q));

	ev = make_ev(SOR_EV_BATTERY, 999);
	assert(!sor_evq_pop(&q, &ev));
	assert(!sor_evq_peek(&q, &ev));
	/* Failed pop/peek must leave *out untouched. */
	assert(ev.type == SOR_EV_BATTERY && ev.revision == 999);

	sor_evq_stats(&q, &st);
	assert(st.capacity == SOR_EVENT_QUEUE_CAP);
	assert(st.pending == 0);
	assert(st.pushed_count == 0);
	assert(st.dropped_count == 0);
	assert(!st.resync_needed);
}

static void test_fifo_and_peek(void)
{
	struct sor_event_queue q;
	struct sor_event ev, out;

	sor_evq_init(&q);
	for (uint32_t i = 1; i <= 5; i++) {
		ev = make_ev(SOR_EV_PLAYER, i);
		assert(sor_evq_push(&q, &ev));
	}
	assert(sor_evq_len(&q) == 5);

	assert(sor_evq_peek(&q, &out));
	assert(out.type == SOR_EV_PLAYER && out.revision == 1);
	assert(sor_evq_len(&q) == 5);

	for (uint32_t i = 1; i <= 5; i++) {
		assert(sor_evq_pop(&q, &out));
		assert(out.type == SOR_EV_PLAYER && out.revision == i);
	}
	assert(sor_evq_is_empty(&q));
}

static void test_wraparound(void)
{
	struct sor_event_queue q;
	struct sor_event ev, out;
	uint32_t next_push = 1;
	uint32_t next_pop = 1;

	sor_evq_init(&q);
	/* Keep queue partially filled across many full buffer revolutions. */
	for (size_t i = 0; i < 10; i++) {
		ev = make_ev(SOR_EV_QUEUE, next_push++);
		assert(sor_evq_push(&q, &ev));
	}
	for (size_t round = 0; round < SOR_EVENT_QUEUE_CAP * 5; round++) {
		ev = make_ev(SOR_EV_QUEUE, next_push++);
		assert(sor_evq_push(&q, &ev));
		assert(sor_evq_pop(&q, &out));
		assert(out.revision == next_pop++);
	}
	while (sor_evq_pop(&q, &out))
		assert(out.revision == next_pop++);
	assert(next_pop == next_push);
	assert(!sor_evq_resync_needed(&q));
}

static void test_overflow_drops_and_resync(void)
{
	struct sor_event_queue q;
	struct sor_event ev, out;
	struct sor_event_stats st;

	sor_evq_init(&q);
	for (uint32_t i = 0; i < SOR_EVENT_QUEUE_CAP; i++) {
		ev = make_ev(SOR_EV_VOLUME, i);
		assert(sor_evq_push(&q, &ev));
	}
	assert(sor_evq_is_full(&q));

	/* Next 3 pushes overflow, increment dropped_count, and raise resync. */
	for (uint32_t i = 0; i < 3; i++) {
		ev = make_ev(SOR_EV_SYSTEM, 1000 + i);
		assert(!sor_evq_push(&q, &ev));
	}
	sor_evq_stats(&q, &st);
	assert(st.pending == SOR_EVENT_QUEUE_CAP);
	assert(st.pushed_count == SOR_EVENT_QUEUE_CAP);
	assert(st.dropped_count == 3);
	assert(st.resync_needed);

	/* take_resync returns true once and clears the flag. */
	assert(sor_evq_take_resync(&q));
	assert(!sor_evq_resync_needed(&q));
	assert(!sor_evq_take_resync(&q));

	/* Already-queued items remain intact in strict FIFO order. */
	for (uint32_t i = 0; i < SOR_EVENT_QUEUE_CAP; i++) {
		assert(sor_evq_pop(&q, &out));
		assert(out.type == SOR_EV_VOLUME && out.revision == i);
	}
	assert(sor_evq_is_empty(&q));

	/* Clear resets counters and resync flag. */
	sor_evq_mark_resync(&q);
	assert(sor_evq_resync_needed(&q));
	sor_evq_clear(&q);
	sor_evq_stats(&q, &st);
	assert(st.pending == 0 && st.pushed_count == 0 && st.dropped_count == 0);
	assert(!st.resync_needed);
}

int main(void)
{
	test_empty_pop_and_peek();
	test_fifo_and_peek();
	test_wraparound();
	test_overflow_drops_and_resync();
	puts("test_events: ok");
	return 0;
}
