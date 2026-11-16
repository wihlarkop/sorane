#include "../../src/platform/device_input_parser.h"

#include <stdio.h>

#define CHECK(expr) do { \
    if(!(expr)) { \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); \
        return 1; \
    } \
} while(0)

static void event(sorane_device_input_parser_t *parser,
                  uint16_t type, uint16_t code, int32_t value)
{
    sorane_device_input_parser_feed(parser, type, code, value);
}

int main(void)
{
    const sorane_device_key_map_t map[] = {{158, 27}, {28, 10}};
    sorane_device_input_parser_t parser;
    const sorane_device_axis_range_t axes = {100, 1100, 200, 2200};
    CHECK(sorane_device_input_parser_init(&parser, axes, map, 2));

    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_SLOT, 0);
    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_TRACKING_ID, 91);
    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_POSITION_X, 600);
    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_POSITION_Y, 1200);
    event(&parser, SORANE_EV_SYN, SORANE_SYN_REPORT, 0);

    sorane_device_input_state_t state;
    sorane_device_input_parser_get_state(&parser, &state);
    CHECK(state.pressed);
    CHECK(state.x == 179);
    CHECK(state.y == 179);

    int16_t x;
    int16_t y;
    CHECK(sorane_device_transform_point(state.x, state.y, 360, 360,
                                        true, &x, &y));
    CHECK(x == 180 && y == 180);
    CHECK(!sorane_device_transform_point(-1, 0, 360, 360, true, &x, &y));

    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_POSITION_X, 100);
    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_POSITION_Y, 200);
    event(&parser, SORANE_EV_SYN, SORANE_SYN_REPORT, 0);
    sorane_device_input_parser_get_state(&parser, &state);
    CHECK(state.x == 0 && state.y == 0);
    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_POSITION_X, 1100);
    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_POSITION_Y, 2200);
    event(&parser, SORANE_EV_SYN, SORANE_SYN_REPORT, 0);
    sorane_device_input_parser_get_state(&parser, &state);
    CHECK(state.x == 359 && state.y == 359);
    CHECK(sorane_device_transform_point(state.x, state.y, 360, 360,
                                        true, &x, &y));
    CHECK(x == 0 && y == 0);

    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_SLOT, 10);
    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_POSITION_X, 0);
    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_SLOT, 0);
    event(&parser, SORANE_EV_KEY, 158, 1);
    event(&parser, SORANE_EV_SYN, SORANE_SYN_REPORT, 0);
    sorane_device_input_parser_get_state(&parser, &state);
    CHECK(state.pressed && state.key_pressed && state.key == 27);

    event(&parser, SORANE_EV_SYN, SORANE_SYN_DROPPED, 0);
    sorane_device_input_parser_get_state(&parser, &state);
    CHECK(!state.pressed && !state.key_pressed);
    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_TRACKING_ID, 7);
    event(&parser, SORANE_EV_SYN, SORANE_SYN_REPORT, 0);
    sorane_device_input_parser_get_state(&parser, &state);
    CHECK(!state.pressed);

    event(&parser, SORANE_EV_KEY, 28, 2);
    sorane_device_input_parser_get_state(&parser, &state);
    CHECK(state.key_pressed && state.key == 10);
    event(&parser, SORANE_EV_KEY, 28, 0);
    sorane_device_input_parser_get_state(&parser, &state);
    CHECK(!state.key_pressed);

    /* New contacts must not inherit the prior contact's coordinates. */
    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_TRACKING_ID, -1);
    event(&parser, SORANE_EV_SYN, SORANE_SYN_REPORT, 0);
    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_TRACKING_ID, 8);
    event(&parser, SORANE_EV_SYN, SORANE_SYN_REPORT, 0);
    sorane_device_input_parser_get_state(&parser, &state);
    CHECK(!state.pressed && state.x == 0 && state.y == 0);
    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_POSITION_X, 600);
    event(&parser, SORANE_EV_ABS, SORANE_ABS_MT_POSITION_Y, 1200);
    event(&parser, SORANE_EV_SYN, SORANE_SYN_REPORT, 0);
    sorane_device_input_parser_get_state(&parser, &state);
    CHECK(state.pressed && state.x == 179 && state.y == 179);

    /* Separate endpoint parsers keep touch and key state independent. */
    sorane_device_input_parser_t touch_stream;
    sorane_device_input_parser_t key_stream;
    CHECK(sorane_device_input_parser_init(&touch_stream, axes, NULL, 0));
    CHECK(sorane_device_input_parser_init(&key_stream, axes, map, 2));
    event(&touch_stream, SORANE_EV_ABS, SORANE_ABS_MT_TRACKING_ID, 3);
    event(&touch_stream, SORANE_EV_ABS, SORANE_ABS_MT_POSITION_X, 400);
    event(&touch_stream, SORANE_EV_ABS, SORANE_ABS_MT_POSITION_Y, 800);
    event(&touch_stream, SORANE_EV_SYN, SORANE_SYN_REPORT, 0);
    event(&key_stream, SORANE_EV_KEY, 158, 1);
    sorane_device_input_parser_get_state(&touch_stream, &state);
    CHECK(state.pressed);
    sorane_device_input_state_t key_state;
    sorane_device_input_parser_get_state(&key_stream, &key_state);
    CHECK(key_state.key_pressed && key_state.key == 27);

    event(&key_stream, SORANE_EV_SYN, SORANE_SYN_DROPPED, 0);
    event(&key_stream, SORANE_EV_SYN, SORANE_SYN_REPORT, 0);
    sorane_device_input_parser_get_state(&touch_stream, &state);
    sorane_device_input_parser_get_state(&key_stream, &key_state);
    CHECK(state.pressed);
    CHECK(!key_state.key_pressed);

    event(&key_stream, SORANE_EV_KEY, 28, 1);
    event(&touch_stream, SORANE_EV_SYN, SORANE_SYN_DROPPED, 0);
    event(&touch_stream, SORANE_EV_SYN, SORANE_SYN_REPORT, 0);
    sorane_device_input_parser_get_state(&touch_stream, &state);
    sorane_device_input_parser_get_state(&key_stream, &key_state);
    CHECK(!state.pressed);
    CHECK(key_state.key_pressed && key_state.key == 10);
    CHECK(!sorane_device_input_parser_init(&parser, axes, map, 17));

    puts("device input synthetic parser: PASS");
    return 0;
}
