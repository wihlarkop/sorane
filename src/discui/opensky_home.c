#include "ui.h"

#include <disc/settings.h>
#include <stdlib.h>

struct home {
	lv_obj_t *clock, *date;
};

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
	struct home *h = calloc(1, sizeof(*h));

	opensky_sky_create(scr);
	h->clock = ui_label(scr, app.font.clock, "");
	lv_obj_align(h->clock, LV_ALIGN_TOP_MID, 0, 46);
	h->date = ui_label(scr, app.font.s, "");
	lv_obj_align(h->date, LV_ALIGN_TOP_MID, 0, 108);
	app_listen(scr, EV_SECOND | EV_SETTINGS, update_clock, h);
	lv_obj_add_event_cb(scr, deleted, LV_EVENT_DELETE, h);
	update_clock(0, h);
	return scr;
}
