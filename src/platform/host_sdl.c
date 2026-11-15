#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "lvgl.h"
#include "platform.h"

enum {
    SORANE_HOST_DISPLAY_WIDTH = 360,
    SORANE_HOST_DISPLAY_HEIGHT = 360,
    SORANE_HOST_PUMP_DELAY_MS = 10
};

static const char *const SORANE_HOST_WINDOW_TITLE =
    "Sorane - S2 host UI (demo fixture only)";

/*
 * LVGL's SDL driver deinitializes LVGL itself for SDL_QUIT. For a normal
 * teardown with a live display, lv_deinit() invokes the driver's display
 * release callback, which in turn quits SDL. If a close event already deleted
 * the display, that callback ran outside lv_deinit() and intentionally did not
 * call lv_sdl_quit(); release that SDL-owned event timer before deinitializing
 * LVGL here.
 */
static void release_lvgl(void)
{
    if(!lv_is_initialized()) return;

    if(lv_display_get_default() == NULL) {
        lv_sdl_quit();
    }

    lv_deinit();
}

bool sorane_platform_init(sorane_platform_t *platform)
{
    if(platform == NULL || platform->initialized || lv_is_initialized()) {
        return false;
    }

    lv_init();
    if(!lv_is_initialized()) return false;

    lv_tick_set_cb(SDL_GetTicks);

    lv_display_t *display =
        lv_sdl_window_create(SORANE_HOST_DISPLAY_WIDTH,
                             SORANE_HOST_DISPLAY_HEIGHT);
    if(display == NULL) {
        release_lvgl();
        return false;
    }

    lv_sdl_window_set_title(display, SORANE_HOST_WINDOW_TITLE);
    if(lv_sdl_mouse_create() == NULL || lv_sdl_keyboard_create() == NULL) {
        release_lvgl();
        return false;
    }

    platform->initialized = true;
    return true;
}

bool sorane_platform_pump(sorane_platform_t *platform)
{
    if(platform == NULL || !platform->initialized || !lv_is_initialized()) {
        if(platform != NULL) platform->initialized = false;
        return false;
    }

    if(lv_display_get_default() == NULL) return false;

    lv_timer_handler();

    /* SDL_QUIT calls lv_deinit() inside the LVGL SDL driver's event timer. */
    if(!lv_is_initialized()) {
        platform->initialized = false;
        return false;
    }

    if(lv_display_get_default() == NULL) return false;

    SDL_Delay(SORANE_HOST_PUMP_DELAY_MS);
    return true;
}

void sorane_platform_deinit(sorane_platform_t *platform)
{
    if(platform == NULL || !platform->initialized) return;

    release_lvgl();
    platform->initialized = false;
}
