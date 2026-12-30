#pragma once
#include <disc/lyrics.h>

bool lyrics_online_init(void);
void lyrics_online_allow(unsigned serial);
void lyrics_online_clear_misses(void);
void lyrics_online_cleanup(void);
bool lyrics_online(const struct lyr_query *q, struct lyr_found *out, unsigned serial);
