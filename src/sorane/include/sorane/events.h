/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Bounded, allocation-free ring buffer for struct sor_event.
 *
 * Value-based and caller-synchronized (hold mutex around concurrent access).
 * Tracks overflow drops and sets a sticky resync flag so consumers know to
 * re-read snapshots after falling behind. Pure ISO C11; zero LVGL dependencies.
 */
#ifndef SORANE_EVENTS_H
#define SORANE_EVENTS_H

#include <sorane/types.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef SOR_EVENT_QUEUE_CAP
#define SOR_EVENT_QUEUE_CAP 64
#endif

struct sor_event_stats {
	size_t capacity;
	size_t pending;
	uint64_t pushed_count;
	uint64_t dropped_count;
	bool resync_needed;
};

struct sor_event_queue {
	struct sor_event buf[SOR_EVENT_QUEUE_CAP];
	size_t head;
	size_t tail;
	size_t count;
	uint64_t pushed_count;
	uint64_t dropped_count;
	bool resync_needed;
};

/* Initializes q to an empty queue with zeroed counters and resync_needed = false. */
void sor_evq_init(struct sor_event_queue *q);

/* Empties all pending events and resets counters and resync_needed. */
void sor_evq_clear(struct sor_event_queue *q);

/*
 * Appends *ev to the tail of q.
 * If q is full, *ev is dropped (existing queued events and any owning list
 * pointers remain intact), dropped_count is incremented, resync_needed is set
 * to true, and false is returned.
 */
bool sor_evq_push(struct sor_event_queue *q, const struct sor_event *ev);

/* Pops the oldest event into *out. Returns false if q is empty or args are NULL. */
bool sor_evq_pop(struct sor_event_queue *q, struct sor_event *out);

/* Copies the oldest event into *out without removing it. Returns false if empty. */
bool sor_evq_peek(const struct sor_event_queue *q, struct sor_event *out);

/* Returns true if q has no pending events (or q is NULL). */
bool sor_evq_is_empty(const struct sor_event_queue *q);

/* Returns true if q is at capacity. */
bool sor_evq_is_full(const struct sor_event_queue *q);

/* Returns number of pending events in q. */
size_t sor_evq_len(const struct sor_event_queue *q);

/* Marks resync_needed = true so the consumer re-reads snapshots. */
void sor_evq_mark_resync(struct sor_event_queue *q);

/* Returns current resync_needed flag without clearing it. */
bool sor_evq_resync_needed(const struct sor_event_queue *q);

/* Returns resync_needed and clears it to false. */
bool sor_evq_take_resync(struct sor_event_queue *q);

/* Copies queue statistics into *out. */
void sor_evq_stats(const struct sor_event_queue *q,
		   struct sor_event_stats *out);

#ifdef __cplusplus
}
#endif

#endif /* SORANE_EVENTS_H */
