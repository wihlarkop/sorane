#ifndef SORANE_PLAYER_MOCK_H
#define SORANE_PLAYER_MOCK_H

#include <stdbool.h>

#include "player.h"

/* Creates the deterministic host-only backend described by player.h. */
bool sorane_mock_player_init(sorane_player_t *player);

#endif
