#ifndef SORANE_UI_H
#define SORANE_UI_H

#include "player.h"

/* Host-only UI entry point, injected with a backend through the player seam. */
void sorane_ui_init(sorane_player_t *player);

#endif
