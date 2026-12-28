/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Bounded, allocation-free ring buffer implementation for struct sor_event.
 */
#include <sorane/events.h>

#include <string.h>

void sor_evq_init(struct sor_event_queue *q)
{
	if (!q)
		return;
	memset(q, 0, sizeof(*q));
}

void sor_evq_clear(struct sor_event_queue *q)
{
	sor_evq_init(q);
}

bool sor_evq_push(struct sor_event_queue *q, const struct sor_event *ev)
{
	if (!q || !ev)
		return false;
	if (q->count >= SOR_EVENT_QUEUE_CAP) {
		q->dropped_count++;
		q->resync_needed = true;
		return false;
	}
	q->buf[q->tail] = *ev;
	q->tail = (q->tail + 1) % SOR_EVENT_QUEUE_CAP;
	q->count++;
	q->pushed_count++;
	return true;
}

bool sor_evq_pop(struct sor_event_queue *q, struct sor_event *out)
{
	if (!q || !out || q->count == 0)
		return false;
	*out = q->buf[q->head];
	q->head = (q->head + 1) % SOR_EVENT_QUEUE_CAP;
	q->count--;
	return true;
}

bool sor_evq_peek(const struct sor_event_queue *q, struct sor_event *out)
{
	if (!q || !out || q->count == 0)
		return false;
	*out = q->buf[q->head];
	return true;
}

bool sor_evq_is_empty(const struct sor_event_queue *q)
{
	return !q || q->count == 0;
}

bool sor_evq_is_full(const struct sor_event_queue *q)
{
	return q != NULL && q->count >= SOR_EVENT_QUEUE_CAP;
}

size_t sor_evq_len(const struct sor_event_queue *q)
{
	return q ? q->count : 0;
}

void sor_evq_mark_resync(struct sor_event_queue *q)
{
	if (!q)
		return;
	q->resync_needed = true;
}

bool sor_evq_resync_needed(const struct sor_event_queue *q)
{
	return q != NULL && q->resync_needed;
}

bool sor_evq_take_resync(struct sor_event_queue *q)
{
	bool was;

	if (!q)
		return false;
	was = q->resync_needed;
	q->resync_needed = false;
	return was;
}

void sor_evq_stats(const struct sor_event_queue *q,
		   struct sor_event_stats *out)
{
	if (!out)
		return;
	memset(out, 0, sizeof(*out));
	if (!q)
		return;
	out->capacity = SOR_EVENT_QUEUE_CAP;
	out->pending = q->count;
	out->pushed_count = q->pushed_count;
	out->dropped_count = q->dropped_count;
	out->resync_needed = q->resync_needed;
}
