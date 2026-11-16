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
    data->point.x = input->pointer_state.x;
    data->point.y = input->pointer_state.y;
    data->state = input->pointer_state.pressed ? LV_INDEV_STATE_PRESSED
                                               : LV_INDEV_STATE_RELEASED;
}

static void keypad_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    sorane_device_input_t *input = lv_indev_get_user_data(indev);
    if(input == NULL) return;
    data->key = input->keys.state.key;
    data->state = input->keys.state.key_pressed ? LV_INDEV_STATE_PRESSED
                                                : LV_INDEV_STATE_RELEASED;
}

static void refresh_stream_state(sorane_device_input_stream_t *stream)
{
    sorane_device_input_parser_get_state(&stream->parser, &stream->state);
}

static void disconnect_stream(sorane_device_input_stream_t *stream, int error)
{
    if(stream->connected && stream->fd >= 0) close(stream->fd);
    stream->fd = -1;
    stream->pending_size = 0;
    stream->connected = false;
    stream->last_error = error;
    sorane_device_input_parser_feed(&stream->parser, SORANE_EV_SYN,
                                    SORANE_SYN_DROPPED, 0);
    sorane_device_input_parser_feed(&stream->parser, SORANE_EV_SYN,
                                    SORANE_SYN_REPORT, 0);
    refresh_stream_state(stream);
}

static bool copy_path(sorane_device_input_stream_t *stream,
                      const char *path)
{
    if(path == NULL || path[0] == '\0') return false;
    const size_t length = strlen(path);
    if(length >= sizeof(stream->path)) return false;
    memcpy(stream->path, path, length + 1);
    stream->enabled = true;
    return true;
}

static void connect_stream(sorane_device_input_stream_t *stream)
{
    if(!stream->enabled || stream->connected) return;
    const int fd = open(stream->path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if(fd < 0) {
        stream->last_error = errno;
        return;
    }
    stream->fd = fd;
    stream->pending_size = 0;
    stream->connected = true;
    stream->last_error = 0;
}

static void handle_event(sorane_device_input_stream_t *stream,
                         const struct input_event *event)
{
    sorane_device_input_parser_feed(&stream->parser, event->type, event->code,
                                    event->value);
}

static void pump_stream(sorane_device_input_stream_t *stream)
{
    if(!stream->enabled) return;
    if(!stream->connected) {
        connect_stream(stream);
        return;
    }

    const size_t max_read = sizeof(struct input_event) *
                            SORANE_DEVICE_INPUT_BATCH_EVENTS;
    if(max_read > sizeof(stream->pending) ||
       stream->pending_size > sizeof(stream->pending)) {
        disconnect_stream(stream, EOVERFLOW);
        return;
    }
    const size_t capacity = sizeof(stream->pending) - stream->pending_size;
    const ssize_t count = read(stream->fd, stream->pending + stream->pending_size,
                               capacity < max_read ? capacity : max_read);
    if(count < 0) {
        if(errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return;
        disconnect_stream(stream, errno);
        return;
    }
    if(count == 0) {
        disconnect_stream(stream, 0);
        return;
    }

    stream->pending_size += (size_t)count;
    const size_t event_size = sizeof(struct input_event);
    const size_t complete_size = stream->pending_size -
                                 stream->pending_size % event_size;
    for(size_t offset = 0; offset < complete_size; offset += event_size) {
        struct input_event event;
        memcpy(&event, stream->pending + offset, event_size);
        handle_event(stream, &event);
    }
    const size_t remainder = stream->pending_size - complete_size;
    if(remainder != 0) {
        memmove(stream->pending, stream->pending + complete_size, remainder);
    }
    stream->pending_size = remainder;
    refresh_stream_state(stream);
}

bool sorane_device_input_open(sorane_device_input_t *input,
                              const char *touch_path,
                              const char *key_path,
                              lv_display_t *display,
                              sorane_device_axis_range_t axes,
                              const sorane_device_key_map_t *keys,
                              size_t key_count,
                              bool rotate_180)
{
    if(input == NULL || touch_path == NULL || touch_path[0] == '\0' ||
       (key_path != NULL && key_path[0] == '\0') || display == NULL ||
       input->touch.enabled || input->keys.enabled || input->pointer != NULL ||
       input->keypad != NULL || !lv_is_initialized()) return false;

    memset(input, 0, sizeof(*input));
    input->touch.fd = -1;
    input->keys.fd = -1;
    if(!copy_path(&input->touch, touch_path) ||
       (key_path != NULL && !copy_path(&input->keys, key_path)) ||
       !sorane_device_input_parser_init(&input->touch.parser, axes, NULL, 0) ||
       !sorane_device_input_parser_init(&input->keys.parser, axes, keys,
                                        key_path == NULL ? 0 : key_count)) {
        sorane_device_input_close(input);
        return false;
    }

    input->rotate_180 = rotate_180;
    connect_stream(&input->touch);
    connect_stream(&input->keys);

    input->pointer = lv_indev_create();
    if(key_path != NULL) input->keypad = lv_indev_create();
    if(input->pointer == NULL || (key_path != NULL && input->keypad == NULL)) {
        sorane_device_input_close(input);
        return false;
    }
    lv_indev_set_type(input->pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(input->pointer, display);
    lv_indev_set_user_data(input->pointer, input);
    lv_indev_set_read_cb(input->pointer, pointer_read);
    if(input->keypad != NULL) {
        lv_indev_set_type(input->keypad, LV_INDEV_TYPE_KEYPAD);
        lv_indev_set_display(input->keypad, display);
        lv_indev_set_user_data(input->keypad, input);
        lv_indev_set_read_cb(input->keypad, keypad_read);
    }
    return true;
}

bool sorane_device_input_pump(sorane_device_input_t *input)
{
    if(input == NULL || !input->touch.enabled || input->pointer == NULL) {
        return false;
    }

    /* Each endpoint owns its connection, buffer, parser, state, and retry. */
    pump_stream(&input->touch);
    pump_stream(&input->keys);

    input->pointer_state = input->touch.state;
    if(input->rotate_180 && input->pointer_state.pressed) {
        int16_t transformed_x;
        int16_t transformed_y;
        if(sorane_device_transform_point(input->pointer_state.x,
                                         input->pointer_state.y, 360, 360, true,
                                         &transformed_x, &transformed_y)) {
            input->pointer_state.x = transformed_x;
            input->pointer_state.y = transformed_y;
        }
        else {
            input->pointer_state.pressed = false;
        }
    }
    return true;
}

void sorane_device_input_close(sorane_device_input_t *input)
{
    if(input == NULL) return;
    if(input->pointer != NULL) lv_indev_delete(input->pointer);
    if(input->keypad != NULL) lv_indev_delete(input->keypad);
    if(input->touch.connected && input->touch.fd >= 0) close(input->touch.fd);
    if(input->keys.connected && input->keys.fd >= 0) close(input->keys.fd);
    memset(input, 0, sizeof(*input));
    input->touch.fd = -1;
    input->keys.fd = -1;
}
