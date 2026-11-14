#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include "lvgl.h"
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
    lv_sdl_window_set_title(display, "Sorane — host preview (mock only)");
    lv_sdl_mouse_create();
    sorane_ui_init();

    if(smoke) {
        for(int i = 0; i < 5; ++i) {
            lv_timer_handler();
            SDL_Delay(10);
        }
        lv_deinit();
        return 0;
    }

    /* There is intentionally no firmware loader, stock IPC, or device writes. */
    while(true) {
        lv_timer_handler();
        SDL_Delay(10);
    }
}
