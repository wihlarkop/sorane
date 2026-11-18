/* Compile the real screen implementation into this fixture so it can assert
 * its private route state while a synthetic LVGL pointer drives the event path. */
#include "../../src/screens/library.c"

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

int main(void)
{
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

    /* Vertical movement remains owned by the list's scroll behavior. */
    lv_obj_update_layout(view.list);
    pointer_sample(indev, 120, 250, LV_INDEV_STATE_PRESSED);
    pointer_sample(indev, 120, 205, LV_INDEV_STATE_PRESSED);
    CHECK(lv_indev_get_scroll_obj(indev) == view.list);
    pointer_sample(indev, 120, 205, LV_INDEV_STATE_RELEASED);
    pump(5);
    CHECK(view.category == SORANE_DEMO_ARTISTS);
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
