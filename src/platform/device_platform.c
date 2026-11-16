#if !defined(__linux__)
#error "Sorane device platform requires Linux fbdev and evdev"
#endif

#include "platform.h"

#include "lvgl.h"

bool sorane_device_platform_open(
    sorane_device_platform_t *platform,
    const sorane_device_platform_config_t *config)
{
    if(platform == NULL || config == NULL || platform->initialized ||
       !lv_is_initialized() || config->framebuffer_path == NULL ||
       config->touch_input_path == NULL) {
        return false;
    }

    if(!sorane_device_fb_open(&platform->framebuffer,
                              config->framebuffer_path,
                              config->rotate_180)) {
        sorane_device_platform_close(platform);
        return false;
    }

    if(!sorane_device_input_open(&platform->input,
                                 config->touch_input_path,
                                 config->key_input_path,
                                 platform->framebuffer.display,
                                 config->axes,
                                 config->keys,
                                 config->key_count,
                                 config->rotate_180)) {
        sorane_device_platform_close(platform);
        return false;
    }

    platform->initialized = true;
    return true;
}

bool sorane_device_platform_pump(sorane_device_platform_t *platform)
{
    if(platform == NULL || !platform->initialized || !lv_is_initialized() ||
       lv_display_get_default() == NULL) {
        return false;
    }

    if(!sorane_device_input_pump(&platform->input)) return false;

    lv_timer_handler();
    return lv_is_initialized() && lv_display_get_default() != NULL;
}

void sorane_device_platform_close(sorane_device_platform_t *platform)
{
    if(platform == NULL) return;

    sorane_device_input_close(&platform->input);
    sorane_device_fb_close(&platform->framebuffer);
    platform->initialized = false;
}
