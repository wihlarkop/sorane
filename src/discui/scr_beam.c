#include "ui.h"
#include "beamproc.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

#define MAX_SPEAKERS 64

struct speaker {
	char name[128], model[128], addr[128], port[16];
};

static struct speaker speakers[MAX_SPEAKERS];
static int nspeakers;
static lv_obj_t *screen, *status, *list, *retry;
static lv_obj_t *player, *title, *state, *song, *artist, *volume, *play_label;
static struct beamproc *proc;
static struct speaker selected;
static unsigned generation;
static bool playing, ended;
static struct {
	struct speaker speaker;
	unsigned generation;
} takeover;

static void start_play(bool replace);
static void scan(void);

static void take_over(void *ctx)
{
	(void)ctx;
	if (!screen || takeover.generation != generation)
		return;
	selected = takeover.speaker;
	start_play(true);
}

static void show_end(const char *message)
{
	lv_obj_set_hidden(player, true);
	lv_obj_set_hidden(list, true);
	lv_obj_set_hidden(status, false);
	lv_label_set_text(status, message);
	lv_label_set_text(lv_obj_get_child(retry, 0), tr(playing ? "Speakers" : "Search again"));
	lv_obj_set_hidden(retry, false);
}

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

static void click(void *ctx, int idx)
{
	(void)ctx;
	selected = speakers[idx];
	start_play(false);
}

static const struct vlist_ops list_ops = { .count = count, .row = row, .click = click };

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
		ended = true;
		if (!playing && !strcmp(f[0], "found")) {
			lv_label_set_text(status, tr("Speakers"));
		} else if (playing && !strcmp(f[0], "busy")) {
			beamproc_stop(proc);
			proc = NULL;
			takeover.speaker = selected;
			takeover.generation = generation;
			show_end(f[1]);
			ui_confirm(f[1], "Take over", take_over, &takeover);
		} else {
			show_end(f[1]);
		}
	} else if (!strcmp(kind, "state") && n >= 1) {
		const char *label = f[0];
		if (!strcmp(f[0], "connecting")) label = "Connecting…";
		else if (!strcmp(f[0], "loading")) label = "Loading…";
		else if (!strcmp(f[0], "buffering")) label = "Buffering…";
		else if (!strcmp(f[0], "playing")) label = "Playing";
		else if (!strcmp(f[0], "paused")) label = "Paused";
		lv_label_set_text(state, tr(label));
		lv_label_set_text(play_label, !strcmp(f[0], "playing") ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
	} else if (!strcmp(kind, "song") && n >= 2) {
		lv_label_set_text(song, f[0]);
		lv_label_set_text(artist, f[1]);
	} else if (!strcmp(kind, "vol") && n >= 1) {
		lv_label_set_text_fmt(volume, tr("Volume %s%%"), f[0]);
	}
}

static void closed(void *ctx)
{
	(void)ctx;
	proc = NULL;
	if (!ended)
		show_end(tr("Beam stopped unexpectedly"));
}

static const struct beamproc_ops ops = { .line = line, .closed = closed };

static void command(lv_event_t *e)
{
	beamproc_send(proc, lv_event_get_user_data(e));
}

static void start_play(bool replace)
{
	char *argv[] = { "", "play", replace ? "--replace" : selected.addr,
		replace ? selected.addr : selected.port, replace ? selected.port : selected.model,
		replace ? selected.model : NULL, NULL };
	beamproc_stop(proc);
	proc = NULL;
	generation++;
	playing = true;
	ended = false;
	lv_obj_set_hidden(list, true);
	lv_obj_set_hidden(status, true);
	lv_obj_set_hidden(retry, true);
	lv_obj_set_hidden(player, false);
	lv_label_set_text(title, selected.name);
	lv_label_set_text(state, tr("Connecting…"));
	lv_label_set_text(song, "");
	lv_label_set_text(artist, "");
	lv_label_set_text(volume, "");
	lv_label_set_text(play_label, LV_SYMBOL_PLAY);
	proc = beamproc_start(argv, true, &ops, NULL);
	if (!proc)
		show_end(tr("Could not start Beam"));
}

static void scan(void)
{
	char *argv[] = { "", "scan", NULL };
	beamproc_stop(proc);
	proc = NULL;
	generation++;
	playing = false;
	ended = false;
	nspeakers = 0;
	lv_obj_set_hidden(player, true);
	lv_obj_set_hidden(list, false);
	lv_obj_set_hidden(status, false);
	vlist_reload(list);
	lv_label_set_text(status, tr("Looking for speakers…"));
	lv_obj_set_hidden(retry, true);
	lv_label_set_text(lv_obj_get_child(retry, 0), tr("Search again"));
	proc = beamproc_start(argv, false, &ops, NULL);
	if (!proc) {
		lv_label_set_text(status, tr("Could not search for speakers"));
		lv_obj_set_hidden(retry, false);
	}
}

static lv_obj_t *centered(lv_obj_t *parent, const lv_font_t *font, int y)
{
	lv_obj_t *l = ui_label(parent, font, "");
	lv_obj_set_size(l, 260, lv_font_get_line_height(font));
	lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
	return l;
}

static void on_retry(lv_event_t *e)
{
	(void)e;
	scan();
}

static void on_delete(lv_event_t *e)
{
	if (lv_event_get_target(e) != screen)
		return;
	generation++;
	beamproc_stop(proc);
	proc = NULL;
	screen = NULL;
}

static lv_obj_t *create(void *arg)
{
	lv_obj_t *controls, *b;
	(void)arg;
	screen = ui_screen(tr("Beam"), NULL);
	status = ui_label(screen, app.font.s, "");
	lv_obj_set_width(status, 260);
	lv_obj_set_style_text_align(status, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(status, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_align(status, LV_ALIGN_TOP_MID, 0, 70);
	list = vlist_create(screen, &list_ops, NULL);
	lv_obj_set_size(list, 280, 180);
	lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 105);
	retry = ui_text_button(screen, "Search again", on_retry, NULL);
	lv_obj_align(retry, LV_ALIGN_BOTTOM_MID, 0, -40);
	player = lv_obj_create(screen);
	lv_obj_remove_style_all(player);
	lv_obj_set_size(player, 360, 360);
	lv_obj_set_scrollable(player, false);
	title = centered(player, app.font.title, 79);
	state = centered(player, app.font.s, 113);
	song = centered(player, app.font.l, 141);
	artist = centered(player, app.font.s, 174);
	volume = centered(player, app.font.s, 262);
	controls = lv_obj_create(player);
	lv_obj_remove_style_all(controls);
	lv_obj_set_size(controls, 200, 60);
	lv_obj_align(controls, LV_ALIGN_TOP_MID, 0, 198);
	lv_obj_set_flex_flow(controls, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(controls, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_scrollable(controls, false);
	ui_round_button(controls, LV_SYMBOL_MINUS, 46, command, "vol-");
	b = ui_round_button(controls, LV_SYMBOL_PLAY, 56, command, "toggle");
	play_label = lv_obj_get_child(b, 0);
	ui_round_button(controls, LV_SYMBOL_PLUS, 46, command, "vol+");
	b = ui_text_button(player, "Stop beaming", command, "stop");
	lv_obj_align(b, LV_ALIGN_BOTTOM_MID, 0, -32);
	lv_obj_add_event_cb(screen, on_delete, LV_EVENT_DELETE, NULL);
	scan();
	return screen;
}

const struct screen_ops scr_beam = { .name = "beam", .create = create };
