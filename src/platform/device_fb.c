#if !defined(__linux__)
#error "Sorane device framebuffer adapter requires Linux fbdev"
#endif

#include "device_fb.h"
#include "device_input_parser.h"

#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

enum {
    DEVICE_WIDTH = 360,
    DEVICE_HEIGHT = 360,
    DEVICE_DRAW_ROWS = 20,
    DEVICE_BYTES_PER_PIXEL = 4
};

static bool rgb32_layout_valid(const struct fb_var_screeninfo *var)
{
    return var->bits_per_pixel == 32 &&
           var->red.offset == 16 && var->red.length == 8 &&
           var->red.msb_right == 0 &&
           var->green.offset == 8 && var->green.length == 8 &&
           var->green.msb_right == 0 &&
           var->blue.offset == 0 && var->blue.length == 8 &&
           var->blue.msb_right == 0 &&
           (var->transp.length == 0 ||
            (var->transp.offset == 24 && var->transp.length == 8 &&
             var->transp.msb_right == 0));
}

static bool framebuffer_mode_valid(const struct fb_fix_screeninfo *fix,
                                   const struct fb_var_screeninfo *var)
{
    const uint64_t right = (uint64_t)var->xoffset + DEVICE_WIDTH;
    const uint64_t bottom = (uint64_t)var->yoffset + DEVICE_HEIGHT;
    if(var->xres != DEVICE_WIDTH || var->yres != DEVICE_HEIGHT ||
       var->xres_virtual < right || var->yres_virtual < bottom ||
       !rgb32_layout_valid(var) ||
       fix->line_length < right * DEVICE_BYTES_PER_PIXEL) {
        return false;
    }

    const uint64_t end = (bottom - 1) *
                         fix->line_length +
                         right *
                         DEVICE_BYTES_PER_PIXEL;
    return end <= fix->smem_len;
}

static void flush_display(lv_display_t *display, const lv_area_t *area,
                          uint8_t *pixels)
{
    sorane_device_fb_t *fb = lv_display_get_user_data(display);
    if(fb == NULL || fb->mapping == MAP_FAILED || area == NULL || pixels == NULL) {
        lv_display_flush_ready(display);
        return;
    }

    int32_t x1 = area->x1 < 0 ? 0 : area->x1;
    int32_t y1 = area->y1 < 0 ? 0 : area->y1;
    int32_t x2 = area->x2 >= DEVICE_WIDTH ? DEVICE_WIDTH - 1 : area->x2;
    int32_t y2 = area->y2 >= DEVICE_HEIGHT ? DEVICE_HEIGHT - 1 : area->y2;
    const int32_t source_width = (int32_t)area->x2 - area->x1 + 1;

    if(source_width <= 0 || x1 > x2 || y1 > y2) {
        lv_display_flush_ready(display);
        return;
    }

    for(int32_t y = y1; y <= y2; ++y) {
        for(int32_t x = x1; x <= x2; ++x) {
            const int32_t source_x = x - area->x1;
            const int32_t source_y = y - area->y1;
            const size_t source_offset =
                ((size_t)source_y * (size_t)source_width + (size_t)source_x) *
                DEVICE_BYTES_PER_PIXEL;
            int16_t dest_x;
            int16_t dest_y;
            if(!sorane_device_transform_point(x, y, DEVICE_WIDTH, DEVICE_HEIGHT,
                                              fb->rotate_180,
                                              &dest_x, &dest_y)) continue;

            uint32_t pixel;
            memcpy(&pixel, pixels + source_offset, sizeof(pixel));
            uint8_t *target = (uint8_t *)fb->mapping +
                             (size_t)(fb->yoffset + (uint32_t)dest_y) * fb->line_length +
                             (size_t)(fb->xoffset + (uint32_t)dest_x) *
                             DEVICE_BYTES_PER_PIXEL;
            memcpy(target, &pixel, sizeof(pixel));
        }
    }
    lv_display_flush_ready(display);
}

bool sorane_device_fb_open(sorane_device_fb_t *fb, const char *path,
                           bool rotate_180)
{
    if(fb == NULL || path == NULL || path[0] == '\0' || fb->owns_fd ||
       fb->display != NULL ||
       (fb->mapping != NULL && fb->mapping != MAP_FAILED) ||
       !lv_is_initialized()) return false;
    memset(fb, 0, sizeof(*fb));
    fb->fd = -1;
    fb->mapping = MAP_FAILED;

    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    fb->fd = open(path, O_RDWR | O_CLOEXEC);
    fb->owns_fd = fb->fd >= 0;
    if(fb->fd < 0 || ioctl(fb->fd, FBIOGET_FSCREENINFO, &fix) != 0 ||
       ioctl(fb->fd, FBIOGET_VSCREENINFO, &var) != 0 ||
       !framebuffer_mode_valid(&fix, &var)) {
        sorane_device_fb_close(fb);
        return false;
    }

    fb->mapping_size = fix.smem_len;
    fb->mapping = mmap(NULL, fb->mapping_size, PROT_READ | PROT_WRITE,
                       MAP_SHARED, fb->fd, 0);
    if(fb->mapping == MAP_FAILED) {
        sorane_device_fb_close(fb);
        return false;
    }

    const size_t buffer_size = DEVICE_WIDTH * DEVICE_DRAW_ROWS *
                               DEVICE_BYTES_PER_PIXEL;
    fb->draw_buffer = malloc(buffer_size);
    if(fb->draw_buffer == NULL) {
        sorane_device_fb_close(fb);
        return false;
    }

    fb->line_length = fix.line_length;
    fb->xoffset = var.xoffset;
    fb->yoffset = var.yoffset;
    fb->rotate_180 = rotate_180;
    fb->display = lv_display_create(DEVICE_WIDTH, DEVICE_HEIGHT);
    if(fb->display == NULL) {
        sorane_device_fb_close(fb);
        return false;
    }
    lv_display_set_user_data(fb->display, fb);
    lv_display_set_color_format(fb->display, LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_flush_cb(fb->display, flush_display);
    lv_display_set_buffers(fb->display, fb->draw_buffer, NULL,
                           (uint32_t)buffer_size,
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
    return true;
}

void sorane_device_fb_close(sorane_device_fb_t *fb)
{
    if(fb == NULL) return;
    if(fb->display != NULL) {
        lv_display_delete(fb->display);
        fb->display = NULL;
    }
    if(fb->mapping != NULL && fb->mapping != MAP_FAILED) {
        munmap(fb->mapping, fb->mapping_size);
    }
    if(fb->owns_fd && fb->fd >= 0) close(fb->fd);
    free(fb->draw_buffer);
    memset(fb, 0, sizeof(*fb));
    fb->fd = -1;
    fb->mapping = MAP_FAILED;
}
