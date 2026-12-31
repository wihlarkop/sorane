#pragma once

#include <disc/kv.h>
#include <stdbool.h>
#include <stddef.h>

enum scrobble_outcome {
	SCROB_DONE = 0,
	SCROB_PARTIAL,
	SCROB_RETRY,
	SCROB_REJECTED,
	SCROB_FAILED,
	SCROB_UNAVAILABLE
};

void scrobble_init(void);
void scrobble_shutdown(void);
void scrobble_on_wifi(bool connected);
void scrobble_settings_changed(void);
int scrobble_command(const char *verb, struct kvbuf *out, char *err, size_t errlen);
