#pragma once
#include "core_types.h"
#include <lvgl/lvgl.h>

#define SCR_W 360
#define SCR_H 360
#define SCR_R 180

struct fonts {
	const lv_font_t *s, *m, *l, *title, *clock, *big, *icon, *icon_big;
};

struct app {
	struct mpdstate mpd;
	struct sysstate sys;
	struct batstate bat;
	struct fonts font;
	bool safe_mode;
	bool host;
	lv_color_t accent;
};

extern struct app app;

typedef void (*app_listener)(uint32_t evs, void *ctx);
void app_listen(lv_obj_t *owner, uint32_t mask, app_listener cb, void *ctx);
void app_notify(uint32_t evs);
unsigned mpd_elapsed_now(void);

lv_display_t *disp_create(void);
void disp_set_rotation(int deg);
int disp_rotation(void);
void disp_set_active(bool on);
bool disp_active(void);
int disp_shot(const char *path);

void input_init(void);
void input_inject(int x, int y, bool pressed);
void input_set_back_handler(bool (*cb)(void));
bool input_busy(void);

void hid_init(void);
int hid_dbg(const char *op, const char *kind, int type, int code, int value);
bool hid_cursor(int *x, int *y);

void sysc_init(void);
bool sysc_send(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void sysc_alive(void);
void sysc_set(const char *key, const char *val);
void sysc_set_int(const char *key, int val);
void sysc_send_line(const char *line);
void sysc_sleep_fade_sync_playback(void);

void dbg_init(void);

void fonts_init(void);
void theme_apply(lv_display_t *d);
lv_color_t accent_color(int idx);
