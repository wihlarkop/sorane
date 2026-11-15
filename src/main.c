#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include "lvgl.h"
#include "player.h"
#include "player_mock.h"
#include "ui.h"

int main(int argc, char **argv)
{
    bool smoke = argc == 2 && strcmp(argv[1], "--smoke") == 0;
    if(argc > 1 && !smoke) {
        fprintf(stderr, "Usage: %s [--smoke]\n", argv[0]);
        return 2;
    }

    lv_init();
    lv_tick_set_cb(SDL_GetTicks);

    lv_display_t *display = lv_sdl_window_create(360, 360);
    if(display == NULL) {
        fprintf(stderr, "Failed to initialize SDL display\n");
        return 1;
    }
    lv_sdl_window_set_title(display, "Sorane - S2 host UI (demo fixture only)");
    lv_sdl_mouse_create();

    sorane_player_t player = { 0 };
    if(!sorane_mock_player_init(&player)) {
        fprintf(stderr, "Failed to initialize demo player\n");
        lv_deinit();
        return 1;
    }
    sorane_ui_init(&player);

    if(smoke) {
        for(int i = 0; i < 5; ++i) {
            lv_timer_handler();
            SDL_Delay(10);
        }
        lv_deinit();
        sorane_player_deinit(&player);
        return 0;
    }

    /* Closing the SDL window removes the LVGL display; do not leave a dead loop. */
    while(lv_display_get_default() != NULL) {
        lv_timer_handler();
        SDL_Delay(10);
    }

    /* SDL_QUIT already deinitializes LVGL inside LVGL's SDL driver. */
    if(SDL_WasInit(0) != 0) lv_deinit();
    sorane_player_deinit(&player);
    return 0;
}
