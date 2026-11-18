#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "lvgl.h"
#include "platform.h"
#include "search_input.h"

/* LVGL 9.2.2's SDL window loop calls this same synchronous keyboard
 * dispatcher for each SDL_KEYDOWN/SDL_TEXTINPUT event. It is declared in
 * that pinned driver's private header, so keep the dependency local here. */
void lv_sdl_keyboard_handler(SDL_Event *event);

enum {
    SORANE_HOST_DISPLAY_WIDTH = 360,
    SORANE_HOST_DISPLAY_HEIGHT = 360,
    SORANE_HOST_PUMP_DELAY_MS = 10
};

static const char *const SORANE_HOST_WINDOW_TITLE =
    "Sorane - S2 host UI (demo fixture only)";

static const sorane_host_search_input_t *search_input;

void sorane_host_bind_search_input(const sorane_host_search_input_t *input)
{
    search_input = input;
}

typedef struct {
    SDL_Event events[32];
    size_t count;
    uint32_t window_id;
    bool deferred;
} search_events_t;

/* Collect under SDL's event queue lock. Dispatch outside it so LVGL and the
 * clipboard can safely call SDL during normal main-thread processing. */
static int SDLCALL collect_search_event(void *data, SDL_Event *event)
{
    search_events_t *batch = data;
    uint32_t id;
    switch(event->type) {
    case SDL_TEXTINPUT: id = event->text.windowID; break;
    case SDL_TEXTEDITING: id = event->edit.windowID; break;
    case SDL_MOUSEWHEEL: id = event->wheel.windowID; break;
    case SDL_KEYDOWN: id = event->key.windowID; break;
    default: return 1;
    }
    if(id != batch->window_id) return 1;
    if(batch->count < sizeof(batch->events) / sizeof(batch->events[0])) {
        batch->events[batch->count++] = *event;
        return 0;
    }

    /* Keep overflow queued for the next host pump. LVGL also reads SDL's
     * queue, so the caller must defer lv_timer_handler() while this is true. */
    batch->deferred = true;
    return 1;
}

static bool pump_search_input(void)
{
    if(search_input == NULL || !search_input->visible()) return false;
    SDL_Renderer *renderer = lv_sdl_window_get_renderer(lv_display_get_default());
    SDL_Window *window = renderer != NULL ? SDL_RenderGetWindow(renderer) : NULL;
    if(window == NULL) return false;

    search_events_t batch = {.window_id = SDL_GetWindowID(window)};
    SDL_PumpEvents();
    SDL_FilterEvents(collect_search_event, &batch);
    for(size_t i = 0; i < batch.count; ++i) {
        SDL_Event *event = &batch.events[i];
        if(event->type == SDL_MOUSEWHEEL) {
            int steps = event->wheel.y;
            if(steps < -3) steps = -3;
            if(steps > 3) steps = 3;
            if(event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) steps = -steps;
            search_input->wheel(event->wheel.mouseX, event->wheel.mouseY, steps);
        }
        else if(event->type == SDL_TEXTEDITING) {
            if(search_input->visible())
                search_input->composition(event->edit.text[0] != '\0');
        }
        else if(event->type == SDL_TEXTINPUT) {
            event->text.text[SDL_TEXTINPUTEVENT_TEXT_SIZE - 1] = '\0';
            if(search_input->visible() && search_input->editing())
                search_input->commit(event->text.text);
            else
                lv_sdl_keyboard_handler(event);
        }
        else if(event->type == SDL_KEYDOWN) {
            bool paste_command = event->key.keysym.sym == SDLK_v &&
                                 (event->key.keysym.mod & KMOD_CTRL) != 0 &&
                                 (event->key.keysym.mod & KMOD_ALT) == 0;
            if(paste_command && search_input->visible() && search_input->editing()) {
                char *text = SDL_GetClipboardText();
                if(text != NULL) search_input->commit(text);
                SDL_free(text);
            }
            else
                lv_sdl_keyboard_handler(event);
        }
    }
    return batch.deferred;
}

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
    search_input = NULL;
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

    bool search_events_deferred = pump_search_input();
    if(!search_events_deferred) lv_timer_handler();

    /* SDL_QUIT calls lv_deinit() inside the LVGL SDL driver's event timer. */
    if(!lv_is_initialized()) {
        search_input = NULL;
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
