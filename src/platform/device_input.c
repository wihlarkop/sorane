#if !defined(__linux__)
#error "Sorane device evdev adapter requires Linux evdev"
#endif

#include "device_input.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <string.h>
#include <unistd.h>

static void pointer_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    sorane_device_input_t *input = lv_indev_get_user_data(indev);
    if(input == NULL) return;
    data->point.x = input->state.x;
    data->point.y = input->state.y;
    data->state = input->state.pressed ? LV_INDEV_STATE_PRESSED
                                       : LV_INDEV_STATE_RELEASED;
}

static void keypad_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    sorane_device_input_t *input = lv_indev_get_user_data(indev);
    if(input == NULL) return;
    data->key = input->state.key;
    data->state = input->state.key_pressed ? LV_INDEV_STATE_PRESSED
                                           : LV_INDEV_STATE_RELEASED;
}

static void lose_connection(sorane_device_input_t *input)
{
    sorane_device_input_parser_feed(&input->parser, SORANE_EV_SYN,
                                    SORANE_SYN_DROPPED, 0);
    sorane_device_input_parser_feed(&input->parser, SORANE_EV_SYN,
                                    SORANE_SYN_REPORT, 0);
    sorane_device_input_parser_get_state(&input->parser, &input->state);
    input->pending_size = 0;
    input->connected = false;
}

static void handle_event(sorane_device_input_t *input,
                         const struct input_event *event)
{
    sorane_device_input_parser_feed(&input->parser, event->type, event->code,
                                    event->value);
}

bool sorane_device_input_open(sorane_device_input_t *input,
                              const char *path,
                              lv_display_t *display,
                              sorane_device_axis_range_t axes,
                              const sorane_device_key_map_t *keys,
                              size_t key_count,
                              bool rotate_180)
{
    if(input == NULL || path == NULL || path[0] == '\0' || display == NULL ||
       input->owns_fd || input->pointer != NULL || input->keypad != NULL ||
       !lv_is_initialized()) return false;
    memset(input, 0, sizeof(*input));
    input->fd = -1;
    if(!sorane_device_input_parser_init(&input->parser, axes, keys, key_count)) {
        return false;
    }

    input->fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if(input->fd < 0) {
        sorane_device_input_close(input);
        return false;
    }
    input->owns_fd = true;
    input->connected = true;
    input->rotate_180 = rotate_180;
    input->pointer = lv_indev_create();
    input->keypad = lv_indev_create();
    if(input->pointer == NULL || input->keypad == NULL) {
        sorane_device_input_close(input);
        return false;
    }
    lv_indev_set_type(input->pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(input->pointer, display);
    lv_indev_set_user_data(input->pointer, input);
    lv_indev_set_read_cb(input->pointer, pointer_read);
    lv_indev_set_type(input->keypad, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_display(input->keypad, display);
    lv_indev_set_user_data(input->keypad, input);
    lv_indev_set_read_cb(input->keypad, keypad_read);
    return true;
}

bool sorane_device_input_pump(sorane_device_input_t *input)
{
    if(input == NULL || !input->connected || !input->owns_fd || input->fd < 0) {
        return false;
    }

    const size_t max_read = sizeof(struct input_event) *
                            SORANE_DEVICE_INPUT_BATCH_EVENTS;
    if(max_read > sizeof(input->pending) ||
       input->pending_size > sizeof(input->pending)) {
        lose_connection(input);
        return false;
    }
    const size_t capacity = sizeof(input->pending) - input->pending_size;
    const ssize_t count = read(input->fd, input->pending + input->pending_size,
                               capacity < max_read ? capacity : max_read);
    if(count < 0) {
        if(errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return true;
        lose_connection(input);
        return false;
    }
    if(count == 0) {
        lose_connection(input);
        return false;
    }

    input->pending_size += (size_t)count;
    const size_t event_size = sizeof(struct input_event);
    const size_t complete_size = input->pending_size -
                                 input->pending_size % event_size;
    for(size_t offset = 0; offset < complete_size; offset += event_size) {
        struct input_event event;
        memcpy(&event, input->pending + offset, event_size);
        handle_event(input, &event);
    }
    const size_t remainder = input->pending_size - complete_size;
    if(remainder != 0) {
        memmove(input->pending, input->pending + complete_size, remainder);
    }
    input->pending_size = remainder;

    sorane_device_input_state_t state;
    sorane_device_input_parser_get_state(&input->parser, &state);
    if(input->rotate_180 && state.pressed) {
        int16_t transformed_x;
        int16_t transformed_y;
        if(sorane_device_transform_point(state.x, state.y, 360, 360, true,
                                         &transformed_x, &transformed_y)) {
            state.x = transformed_x;
            state.y = transformed_y;
        }
        else {
            state.pressed = false;
        }
    }
    input->state = state;
    return true;
}

void sorane_device_input_close(sorane_device_input_t *input)
{
    if(input == NULL) return;
    if(input->pointer != NULL) lv_indev_delete(input->pointer);
    if(input->keypad != NULL) lv_indev_delete(input->keypad);
    if(input->owns_fd && input->fd >= 0) close(input->fd);
    memset(input, 0, sizeof(*input));
    input->fd = -1;
}
