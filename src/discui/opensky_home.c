#include "ui.h"
#include "lang.h"

#include <disc/settings.h>
#include <stdlib.h>

struct home {
	lv_obj_t *clock, *date;
	lv_obj_t *icons[3], *labels[3], *dots[7];
	int selected, press_x, press_y;
	bool moved;
};

static const struct {
	const char *label, *icon;
	const struct screen_ops *screen;
} items[] = {
	{ "Library", LV_SYMBOL_AUDIO, &scr_library },
	{ "Albums", LV_SYMBOL_DIRECTORY, NULL },
	{ "Favorites", LV_SYMBOL_HEART, NULL },
	{ "Playlists", LV_SYMBOL_FILE, &scr_playlists },
	{ "Folders", LV_SYMBOL_DIRECTORY, &scr_folders },
	{ "Connect", LV_SYMBOL_BLUETOOTH, &scr_mode },
	{ "Settings", LV_SYMBOL_SETTINGS, &scr_settings },
};

static void carousel_update(struct home *h)
{
	for (int i = 0; i < 3; i++) {
		int n = (h->selected + i + 6) % 7;
		lv_label_set_text(h->icons[i], items[n].icon);
		lv_label_set_text(h->labels[i], tr(items[n].label));
	}
	for (int i = 0; i < 7; i++)
		lv_obj_set_style_bg_color(h->dots[i], i == h->selected ? ui_color_accent() : ui_color_muted(), 0);
}

static void carousel_event(lv_event_t *e)
{
	struct home *h = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	lv_point_t p;
	lv_indev_t *in = lv_indev_active();

	if (!in)
		return;
	lv_indev_get_point(in, &p);
	if (code == LV_EVENT_PRESSED) {
		h->press_x = p.x;
		h->press_y = p.y;
		h->moved = false;
	} else if (code == LV_EVENT_RELEASED) {
		int dx = p.x - h->press_x, dy = p.y - h->press_y;
		if (abs(dx) > 35 && abs(dx) > abs(dy)) {
			h->selected = (h->selected + (dx < 0 ? 1 : 6)) % 7;
			h->moved = true;
			carousel_update(h);
		}
	} else if (code == LV_EVENT_CLICKED && !h->moved) {
		if (h->selected == 1 || h->selected == 2)
			library_open_category(h->selected == 1);
		else
			nav_push(items[h->selected].screen, NULL);
	}
}

__attribute__((weak)) void opensky_sky_create(lv_obj_t *scr)
{
	(void)scr;
}

static void update_clock(uint32_t evs, void *ctx)
{
	struct home *h = ctx;
	time_t now = time(NULL);
	struct tm tm;
	char buf[64];

	(void)evs;
	localtime_r(&now, &tm);
	strftime(buf, sizeof(buf), set_get_bool("time.24h") ? "%H:%M" : "%I:%M", &tm);
	lv_label_set_text(h->clock, buf);
	strftime(buf, sizeof(buf), "%A, %d %B", &tm);
	lv_label_set_text(h->date, buf);
}

static void deleted(lv_event_t *e)
{
	free(lv_event_get_user_data(e));
}

lv_obj_t *opensky_home_create(void)
{
	lv_obj_t *scr = ui_screen("", NULL);
	lv_obj_t *carousel;
	struct home *h = calloc(1, sizeof(*h));

	opensky_sky_create(scr);
	h->clock = ui_label(scr, app.font.clock, "");
	lv_obj_align(h->clock, LV_ALIGN_TOP_MID, 0, 46);
	h->date = ui_label(scr, app.font.s, "");
	lv_obj_align(h->date, LV_ALIGN_TOP_MID, 0, 108);
	carousel = lv_obj_create(scr);
	lv_obj_remove_style_all(carousel);
	lv_obj_set_size(carousel, 300, 115);
	lv_obj_align(carousel, LV_ALIGN_TOP_MID, 0, 133);
	lv_obj_set_clickable(carousel, true);
	lv_obj_set_scrollable(carousel, false);
	lv_obj_add_event_cb(carousel, carousel_event, LV_EVENT_ALL, h);
	for (int i = 0; i < 3; i++) {
		h->icons[i] = ui_label(carousel, i == 1 ? app.font.icon_big : app.font.icon, "");
		lv_obj_align(h->icons[i], LV_ALIGN_TOP_MID, (i - 1) * 94, i == 1 ? 0 : 10);
		lv_obj_set_style_text_color(h->icons[i], i == 1 ? ui_color_accent() : ui_color_muted(), 0);
		h->labels[i] = ui_label(carousel, app.font.s, "");
		lv_obj_align(h->labels[i], LV_ALIGN_TOP_MID, (i - 1) * 94, 64);
		lv_obj_set_style_text_color(h->labels[i], i == 1 ? ui_color_text() : ui_color_muted(), 0);
	}
	for (int i = 0; i < 7; i++) {
		h->dots[i] = lv_obj_create(carousel);
		lv_obj_remove_style_all(h->dots[i]);
		lv_obj_set_size(h->dots[i], 6, 6);
		lv_obj_set_style_radius(h->dots[i], LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_opa(h->dots[i], LV_OPA_COVER, 0);
		lv_obj_align(h->dots[i], LV_ALIGN_BOTTOM_MID, (i - 3) * 13, -2);
	}
	carousel_update(h);
	app_listen(scr, EV_SECOND | EV_SETTINGS, update_clock, h);
	lv_obj_add_event_cb(scr, deleted, LV_EVENT_DELETE, h);
	update_clock(0, h);
	return scr;
}
