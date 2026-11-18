/* Compile the real screen implementation here to assert private route state
 * under both deterministic LVGL pointer input and the host SDL event path. */
#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "../../src/screens/library.c"
#include "platform/platform.h"

#include <stdio.h>

static struct {
    lv_point_t point;
    lv_indev_state_t state;
} pointer_input;

static sorane_destination_t last_destination;
static unsigned navigation_count;

static lv_color32_t frame_buffer[360 * 360];

static void flush_ready(lv_display_t *display, const lv_area_t *area,
                        uint8_t *pixels)
{
    LV_UNUSED(area);
    LV_UNUSED(pixels);
    lv_display_flush_ready(display);
}

static void read_pointer(lv_indev_t *indev, lv_indev_data_t *data)
{
    LV_UNUSED(indev);
    data->point = pointer_input.point;
    data->state = pointer_input.state;
}

static void navigate(void *user_data, sorane_destination_t destination)
{
    LV_UNUSED(user_data);
    last_destination = destination;
    navigation_count++;
}

static void pump(unsigned milliseconds)
{
    for(unsigned i = 0; i < milliseconds; ++i) {
        lv_tick_inc(1);
        (void)lv_timer_handler();
    }
}

static void pointer_sample(lv_indev_t *indev, int x, int y,
                           lv_indev_state_t state)
{
    pointer_input.point.x = x;
    pointer_input.point.y = y;
    pointer_input.state = state;
    pump(5);
    LV_UNUSED(indev);
}

static void swipe(lv_indev_t *indev, int x1, int y1, int x2, int y2)
{
    pointer_sample(indev, x1, y1, LV_INDEV_STATE_PRESSED);
    pointer_sample(indev, x2, y2, LV_INDEV_STATE_PRESSED);
    pointer_sample(indev, x2, y2, LV_INDEV_STATE_RELEASED);
    pump(5);
}

#define CHECK(condition) do { \
    if(!(condition)) { \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); \
        return 1; \
    } \
} while(0)

static bool sdl_pump(sorane_platform_t *platform, unsigned milliseconds)
{
    uint32_t start = SDL_GetTicks();
    do {
        if(!sorane_platform_pump(platform)) return false;
    } while(SDL_GetTicks() - start < milliseconds);
    return true;
}

static bool sdl_mouse(sorane_platform_t *platform, uint32_t window_id,
                      uint32_t type, int x, int y)
{
    SDL_Event event = { 0 };
    event.type = type;
    if(type == SDL_MOUSEMOTION) {
        event.motion.windowID = window_id;
        event.motion.state = SDL_BUTTON_LMASK;
        event.motion.x = x;
        event.motion.y = y;
    }
    else {
        event.button.windowID = window_id;
        event.button.button = SDL_BUTTON_LEFT;
        event.button.state = type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED;
        event.button.x = x;
        event.button.y = y;
    }
    return SDL_PushEvent(&event) == 1 && sdl_pump(platform, 50);
}

static bool sdl_escape(sorane_platform_t *platform, uint32_t window_id)
{
    SDL_Event event = { 0 };
    event.type = SDL_KEYDOWN;
    event.key.windowID = window_id;
    event.key.state = SDL_PRESSED;
    event.key.keysym.sym = SDLK_ESCAPE;
    if(SDL_PushEvent(&event) != 1 || !sdl_pump(platform, 50)) return false;
    event.type = SDL_KEYUP;
    event.key.state = SDL_RELEASED;
    return SDL_PushEvent(&event) == 1 && sdl_pump(platform, 50);
}

static int run_sdl_mouse(void)
{
    sorane_platform_t platform = { 0 };
    CHECK(sorane_platform_init(&platform));
    lv_display_t *display = lv_display_get_default();
    SDL_Window *window = SDL_RenderGetWindow(lv_sdl_window_get_renderer(display));
    CHECK(window != NULL);
    uint32_t id = SDL_GetWindowID(window);
    CHECK(id != 0);
    lv_obj_t *page = lv_obj_create(lv_screen_active());
    sorane_theme_apply_page(page);
    sorane_ui_context_t context = { .navigate = navigate };
    lv_group_t *group = lv_group_create();
    CHECK(group != NULL);
    lv_group_set_default(group);
    lv_group_add_obj(group, page);
    for(lv_indev_t *indev = lv_indev_get_next(NULL); indev != NULL;
        indev = lv_indev_get_next(indev)) {
        if(lv_indev_get_type(indev) == LV_INDEV_TYPE_KEYPAD) {
            lv_indev_set_group(indev, group);
        }
    }
    sorane_library_create(page, &context);
    CHECK(sdl_pump(&platform, 250));

    lv_area_t rail;
    lv_obj_get_coords(view.az_rail, &rail);
    lv_area_t label;
    lv_obj_get_coords(view.az_letter, &label);
    CHECK(label.x1 >= rail.x1 && label.x2 <= rail.x2);
    CHECK(label.y1 >= rail.y1 && label.y2 <= rail.y2);
    CHECK(sorane_theme_rect_inside_safe_circle(rail.x1, rail.y1,
        lv_area_get_width(&rail), lv_area_get_height(&rail), 3));
    lv_area_t list_area;
    lv_obj_get_coords(view.list, &list_area);
    CHECK(lv_area_get_height(&list_area) == 3 * LIBRARY_ROW_HEIGHT);
    CHECK(list_area.x2 < rail.x1);
    CHECK(sorane_theme_rect_inside_safe_circle(list_area.x1, list_area.y1,
        lv_area_get_width(&list_area), lv_area_get_height(&list_area), 3));

    int x = (rail.x1 + rail.x2) / 2;
    int start_y = (label.y1 + label.y2) / 2;
    int end_y = rail.y1 + (rail.y2 - rail.y1) * 3 / 4;
    size_t selection = current_selection(&view);

    /* A press well short of the hold deadline must not arm the scrubber. */
    CHECK(sdl_mouse(&platform, id, SDL_MOUSEBUTTONDOWN, x, start_y));
    CHECK(view.press_active && !view.scrub_active);
    CHECK(sdl_mouse(&platform, id, SDL_MOUSEMOTION, x, end_y));
    CHECK(sdl_pump(&platform, HOLD_MS));
    CHECK(!view.scrub_active);
    CHECK(sdl_mouse(&platform, id, SDL_MOUSEBUTTONUP, x, end_y));
    CHECK(current_selection(&view) == selection);

    CHECK(sdl_mouse(&platform, id, SDL_MOUSEBUTTONDOWN, x, start_y));
    CHECK(view.press_active && !view.scrub_active);
    CHECK(sdl_pump(&platform, HOLD_MS));
    CHECK(view.scrub_active);
    char start_bucket = view.shown_bucket;
    CHECK(sdl_mouse(&platform, id, SDL_MOUSEMOTION, x, end_y));
    CHECK(view.scrub_active && view.shown_bucket != start_bucket);
    CHECK(current_selection(&view) == selection);
    printf("A-Z sample at y=%d targets %c / %c and shows '%s'\n",
           end_y, view.shown_bucket, view.scrub_bucket, lv_label_get_text(view.hint));
    CHECK(strcmp(lv_label_get_text(view.hint), "Preview W / release to jump") == 0);
    CHECK(strcmp(lv_label_get_text(view.az_letter), "W") == 0);
    size_t expected = nearest_bucket_item(&view, view.scrub_bucket, NULL);
    CHECK(expected != selection && expected < view.item_count);
    CHECK(sdl_mouse(&platform, id, SDL_MOUSEBUTTONUP, x, end_y));
    CHECK(!view.scrub_active && current_selection(&view) == expected);
    CHECK(strcmp(lv_label_get_text(view.hint), "Jumped to W") == 0);
    CHECK(view.mode == LIBRARY_ROOT);

    /* Escape cancels a live hold without a jump, opening a row, or leaving Library. */
    CHECK(sdl_mouse(&platform, id, SDL_MOUSEBUTTONDOWN, x, start_y));
    CHECK(sdl_pump(&platform, HOLD_MS));
    CHECK(view.scrub_active);
    lv_group_focus_obj(page);
    CHECK(sdl_escape(&platform, id));
    CHECK(!view.scrub_active && !view.press_active);
    CHECK(sdl_mouse(&platform, id, SDL_MOUSEBUTTONUP, x, start_y));
    CHECK(current_selection(&view) == expected && navigation_count == 0);

    /* An armed pointer can slide sideways to cancel without using a keyboard. */
    CHECK(sdl_mouse(&platform, id, SDL_MOUSEBUTTONDOWN, x, start_y));
    CHECK(sdl_pump(&platform, HOLD_MS));
    CHECK(view.scrub_active);
    int outside_x = rail.x1 - HOLD_SLOP - 1;
    CHECK(sdl_mouse(&platform, id, SDL_MOUSEMOTION, outside_x, start_y));
    CHECK(!view.scrub_active && !view.press_active);
    CHECK(sdl_mouse(&platform, id, SDL_MOUSEBUTTONUP, outside_x, start_y));
    CHECK(current_selection(&view) == expected && navigation_count == 0);
    CHECK(view.mode == LIBRARY_ROOT);
    sorane_platform_deinit(&platform);
    puts("SDL mouse Library A-Z press, hold, slide, commit and cancel: PASS");
    return 0;
}

int main(int argc, char **argv)
{
    if(argc == 2 && strcmp(argv[1], "--sdl") == 0) return run_sdl_mouse();
    lv_init();
    lv_display_t *display = lv_display_create(360, 360);
    CHECK(display != NULL);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_ARGB8888);
    lv_display_set_buffers(display, frame_buffer, NULL, sizeof(frame_buffer),
                           LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, flush_ready);

    lv_indev_t *indev = lv_indev_create();
    CHECK(indev != NULL);
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(indev, display);
    lv_indev_set_read_cb(indev, read_pointer);
    lv_timer_set_period(lv_indev_get_read_timer(indev), 1);

    lv_obj_t *page = lv_obj_create(NULL);
    CHECK(page != NULL);
    sorane_theme_apply_page(page);
    lv_obj_add_flag(page, LV_OBJ_FLAG_PRESS_LOCK);
    sorane_ui_context_t context = { .navigate = navigate };
    sorane_library_create(page, &context);
    lv_screen_load(page);
    pump(5);

    CHECK(view.category == SORANE_DEMO_ALBUMS);
    pointer_sample(indev, 150, 205, LV_INDEV_STATE_PRESSED);
    pointer_sample(indev, 110, 205, LV_INDEV_STATE_PRESSED);
    CHECK(view.category == SORANE_DEMO_ALBUMS);
    pointer_sample(indev, 110, 205, LV_INDEV_STATE_RELEASED);
    pump(5);

    CHECK(view.category == SORANE_DEMO_ARTISTS);
    CHECK(view.mode == LIBRARY_ROOT);

    /* A press-loss cancellation after recognition must not commit the swipe. */
    pointer_sample(indev, 110, 205, LV_INDEV_STATE_PRESSED);
    pointer_sample(indev, 150, 205, LV_INDEV_STATE_PRESSED);
    CHECK(view.category == SORANE_DEMO_ARTISTS);
    lv_obj_send_event(view.mode_press_row, LV_EVENT_PRESS_LOST, indev);
    lv_indev_wait_release(indev);
    pointer_sample(indev, 150, 205, LV_INDEV_STATE_RELEASED);
    pump(5);
    CHECK(view.category == SORANE_DEMO_ARTISTS);
    CHECK(view.mode == LIBRARY_ROOT);

    /* A later ordinary row tap is not swallowed by a stale gesture guard. */
    pointer_sample(indev, 120, 205, LV_INDEV_STATE_PRESSED);
    pointer_sample(indev, 120, 205, LV_INDEV_STATE_RELEASED);
    pump(5);
    CHECK(view.mode == LIBRARY_ARTIST_DETAIL);
    swipe(indev, 350, 150, 290, 150);
    CHECK(view.mode == LIBRARY_ROOT);

    /* The three Artist rows now fit. Tracks still needs to scroll vertically. */
    swipe(indev, 150, 205, 110, 205);
    CHECK(view.category == SORANE_DEMO_TRACKS);
    lv_obj_update_layout(view.list);
    pointer_sample(indev, 120, 250, LV_INDEV_STATE_PRESSED);
    pointer_sample(indev, 120, 205, LV_INDEV_STATE_PRESSED);
    CHECK(lv_indev_get_scroll_obj(indev) == view.list);
    pointer_sample(indev, 120, 205, LV_INDEV_STATE_RELEASED);
    pump(5);
    CHECK(view.category == SORANE_DEMO_TRACKS);
    CHECK(lv_obj_get_scroll_y(view.list) > 0);

    /* The A-Z hold still activates and commits on the ordinary release. */
    pointer_sample(indev, 270, 205, LV_INDEV_STATE_PRESSED);
    pump(HOLD_MS + 10);
    CHECK(view.scrub_active);
    pointer_sample(indev, 270, 205, LV_INDEV_STATE_RELEASED);
    pump(5);
    CHECK(!view.scrub_active);
    CHECK(view.mode == LIBRARY_ROOT);

    /* A right-edge return from the Library root still navigates Home. */
    navigation_count = 0;
    swipe(indev, 350, 150, 290, 150);
    CHECK(navigation_count == 1);
    CHECK(last_destination == SORANE_DEST_HOME);
    puts("LVGL Library swipe, scroll, row, Back and A-Z: PASS");
    return 0;
}
