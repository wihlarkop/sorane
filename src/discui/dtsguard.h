#pragma once
#include <stdbool.h>

void dtsguard_init(void);
void dtsguard_poll(void);
void dtsguard_flush(void);
void dtsguard_cancel(void);
/* Play queue position pos (-1: as "play" would) once it is known not to be DTS. */
bool dtsguard_play(int pos);
/* Like dtsguard_play, but only takes over (returns true) if pos still needs a scan or is DTS. */
bool dtsguard_takes(int pos);
/* Scan the current song and its neighbours, drop those that are DTS. */
void dtsguard_watch(int song_pos, int next_pos);
