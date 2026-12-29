#include "ui.h"
#include "beamproc.h"

#include <stdio.h>
#include <string.h>

#define MAX_SPEAKERS 64

struct speaker {
	char name[128], model[128], addr[128], port[16];
};

static struct speaker speakers[MAX_SPEAKERS];
static int nspeakers;
static lv_obj_t *screen, *status, *list, *retry;
static struct beamproc *proc;

static int count(void *ctx)
{
	(void)ctx;
	return nspeakers;
}

static void row(void *ctx, int idx, struct vrow *r)
{
	(void)ctx;
	snprintf(r->text, sizeof(r->text), "%s", speakers[idx].name);
	snprintf(r->sub, sizeof(r->sub), "%s", speakers[idx].model);
}

static const struct vlist_ops list_ops = { .count = count, .row = row };

static void line(void *ctx, char *kind, char **f, int n)
{
	(void)ctx;
	if (!strcmp(kind, "dev") && n >= 4 && nspeakers < MAX_SPEAKERS) {
		struct speaker *s = &speakers[nspeakers++];
		snprintf(s->name, sizeof(s->name), "%s", f[0]);
		snprintf(s->model, sizeof(s->model), "%s", f[1]);
		snprintf(s->addr, sizeof(s->addr), "%s", f[2]);
		snprintf(s->port, sizeof(s->port), "%s", f[3]);
		vlist_reload(list);
	} else if (!strcmp(kind, "end") && n >= 2) {
		lv_label_set_text(status, !strcmp(f[0], "found") ? "Speakers" : f[1]);
		lv_obj_set_hidden(retry, !strcmp(f[0], "found"));
	}
}

static void closed(void *ctx)
{
	(void)ctx;
	proc = NULL;
}

static const struct beamproc_ops ops = { .line = line, .closed = closed };

static void scan(void)
{
	char *argv[] = { "", "scan", NULL };
	beamproc_stop(proc);
	proc = NULL;
	nspeakers = 0;
	vlist_reload(list);
	lv_label_set_text(status, "Looking for speakers…");
	lv_obj_set_hidden(retry, true);
	proc = beamproc_start(argv, false, &ops, NULL);
	if (!proc) {
		lv_label_set_text(status, "Could not search for speakers");
		lv_obj_set_hidden(retry, false);
	}
}

static void on_retry(lv_event_t *e)
{
	(void)e;
	scan();
}

static void on_delete(lv_event_t *e)
{
	(void)e;
	beamproc_stop(proc);
	proc = NULL;
	screen = NULL;
}

static lv_obj_t *create(void *arg)
{
	(void)arg;
	screen = ui_screen("Beam", NULL);
	status = ui_label(screen, app.font.s, "");
	lv_obj_set_width(status, 260);
	lv_obj_set_style_text_align(status, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(status, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_align(status, LV_ALIGN_TOP_MID, 0, 70);
	list = vlist_create(screen, &list_ops, NULL);
	retry = ui_text_button(screen, "Search again", on_retry, NULL);
	lv_obj_align(retry, LV_ALIGN_BOTTOM_MID, 0, -40);
	lv_obj_add_event_cb(screen, on_delete, LV_EVENT_DELETE, NULL);
	scan();
	return screen;
}

const struct screen_ops scr_beam = { .name = "beam", .create = create };
