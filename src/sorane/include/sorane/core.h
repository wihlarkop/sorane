/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Public LVGL-free session API for libsorane.
 *
 * Matches the design in research report C §4.4: no LVGL headers, no global
 * mutable state, copied snapshots with generation/revision counters,
 * explicit commands returning sor_op, and immutable reference-counted lists.
 */
#ifndef SORANE_CORE_H
#define SORANE_CORE_H

#include <sorane/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct sor_core sor_core;
typedef struct sor_list sor_list;

/* --- Lifecycle & event loop integration --- */

/* Opens a core instance. Returns NULL on invalid configuration or OOM. */
sor_core *sor_open(const struct sor_config *cfg);

/* Closes connections, stops workers, and releases all core resources. */
void sor_close(sor_core *core);

/* Returns a readable fd suitable for poll()/epoll() in the caller's loop. */
int sor_event_fd(const sor_core *core);

/* Pops the next pending event into *ev. Returns false if no event is queued. */
bool sor_next_event(sor_core *core, struct sor_event *ev);

/* --- Snapshots (small copies; never expose internal pointers) --- */

void sor_player_get(const sor_core *core, struct sor_player *out);
void sor_system_get(const sor_core *core, struct sor_system *out);

/* --- Commands (return immediately; outcome arrives via SOR_EV_RESULT) --- */

/* Explicit play/pause rather than blind toggle. */
sor_op sor_play_pause(sor_core *core, bool play);

/* Relative track skip; rapid calls may be coalesced (older gets SOR_SUPERSEDED). */
sor_op sor_skip(sor_core *core, int delta);

/* Seek current track to absolute position in milliseconds. */
sor_op sor_seek(sor_core *core, unsigned ms);

/* Set output volume percentage (0..100); rapid calls may be coalesced. */
sor_op sor_volume(sor_core *core, int pct);

/* Replace queue from source and start playback at start (-1 = default). */
sor_op sor_play(sor_core *core, const struct sor_source *src, int start, bool shuffle);

/* Insert source into the queue at next or end without clearing playback. */
sor_op sor_enqueue(sor_core *core, const struct sor_source *src, enum sor_where where);

/* Move queue item addressed by MPD song_id, guarded by expect_version. */
sor_op sor_queue_move(sor_core *core, unsigned song_id, int to, unsigned expect_version);

/* Connect to Bluetooth device by MAC; stays pending until observed or timeout. */
sor_op sor_bt_connect(sor_core *core, const char *mac);

/* Set a discsys configuration key/value pair. */
sor_op sor_setting(sor_core *core, const char *key, const char *val);

/* --- Immutable, reference-counted lists (loaded off the UI thread) --- */

sor_op sor_list_open(sor_core *core, const struct sor_query *q);
int sor_list_count(const sor_list *list);
const struct sor_row *sor_list_row(const sor_list *list, int i); /* NULL = page not loaded yet or OOB */
void sor_list_retain(sor_list *list);
void sor_list_release(sor_list *list);

/* --- Capabilities --- */

/*
 * Queries whether cap is usable in the current build, kernel, and mode.
 * If false and why != NULL, *why is set to an enum sor_err_code value.
 */
bool sor_can(const sor_core *core, enum sor_cap cap, int *why);

/* --- Result & status helpers (implemented in result.c) --- */

/* Returns a stable lowercase token for status, or "invalid" if out of range. */
const char *sor_status_name(enum sor_status status);

/*
 * Maps status to CLI exit code (report C §4.5):
 *   0 = SOR_DONE
 *   1 = SOR_FAILED, SOR_REJECTED, SOR_UNAVAILABLE, SOR_CANCELLED,
 *       SOR_SUPERSEDED, or invalid enum value
 *   2 = SOR_UNKNOWN
 *   3 = SOR_PARTIAL
 */
int sor_status_exit_code(enum sor_status status);

/* Returns true for any valid terminal enum sor_status value. */
bool sor_status_is_terminal(enum sor_status status);

/* Returns a stable lowercase token for an enum sor_err_code value. */
const char *sor_err_code_name(int code);

/* Initializes all fields of *out safely, NUL-terminating detail. */
void sor_result_init(struct sor_result *out, sor_op op, enum sor_status status,
		     int code, int requested, int done, bool persisted,
		     const char *detail);

/*
 * Constructs a success or partial result:
 *   done < requested -> SOR_PARTIAL with SOR_ERR_PARTIAL_ITEMS
 *   otherwise        -> SOR_DONE with SOR_ERR_NONE
 */
void sor_result_ok(struct sor_result *out, sor_op op, int requested, int done,
		   bool persisted);

/* Constructs a non-success result with zero counts and persisted = false. */
void sor_result_err(struct sor_result *out, sor_op op, enum sor_status status,
		    int code, const char *detail);

/*
 * Formats *r as single-line wire-style key=value pairs into buf.
 * Uses snprintf semantics: returns length excluding NUL (or required length if
 * truncated), always NUL-terminating when buf != NULL && len > 0.
 * Returns -1 if r == NULL or (buf == NULL && len > 0).
 */
int sor_result_format_kv(const struct sor_result *r, char *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* SORANE_CORE_H */
