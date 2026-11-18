#ifndef LV_CONF_H
#define LV_CONF_H

/* Sorane host-preview configuration. Not a hardware/runtime profile. */
#define LV_COLOR_DEPTH 32
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB
#define LV_USE_SDL 1
/* SDL2 FetchContent uses include/SDL.h; Linux pkg-config supports the same path. */
#define LV_SDL_INCLUDE_PATH <SDL.h>
#define LV_USE_LOG 0
#define LV_USE_ASSERT_MALLOC 1
#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_18 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_FONT_MONTSERRAT_32 1
#define LV_FONT_SIMSUN_16_CJK 1 /* Common CJK fallback for sample metadata. */
#define LV_FONT_DEFAULT &lv_font_montserrat_14
#endif /* LV_CONF_H */
