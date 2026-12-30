#include "groups.h"
#include "mpdc.h"
#include "ui.h"
#include "lang.h"

#include <disc/settings.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct queue {
	lv_obj_t *scr, *title, *list;
	struct pager z;
	struct groups g;
	int sel;
	char **labels, **presets;
	int n_presets;
};

static int count(void *ctx)
{
	return ((struct queue *)ctx)->g.n;
}

static void row(void *ctx, int rowi, struct vrow *r)
{
	struct queue *q = ctx;
	int idx = q->g.map[rowi];
	char buf[256];

	if (idx < 0) {
		snprintf(r->text, sizeof(r->text), "%s", q->g.head[-idx - 1]);
		snprintf(r->sub, sizeof(r->sub), "%s", q->g.head_sub[-idx - 1]);
		r->header = true;
		return;
	}
	const struct item *it = pager_at(&q->z, idx);

	r->active = idx == app.mpd.song_pos;
	r->icon = r->active ? (app.mpd.state == PS_PLAY ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE) : NULL;
	if (ui_theme_is_opensky() && r->active) {
		r->icon_tint = true;
		r->icon_color = app.accent;
	}
	if (!it)
		return;
	snprintf(r->text, sizeof(r->text), "%s", song_label(it, buf, sizeof(buf)));
	snprintf(r->sub, sizeof(r->sub), "%s", it->artist);
	if (it->dur_ms)
		fmt_time(r->right, sizeof(r->right), it->dur_ms);
}

static void set_title(struct queue *q)
{
	const char *o = mpdc_queue_origin(), *slash;
	char buf[300];

	if (!strncmp(o, "playlist:", 9))
		snprintf(buf, sizeof(buf), LV_SYMBOL_FILE " %s", o + 9);
	else if (!strncmp(o, "folder:", 7))
		snprintf(buf, sizeof(buf), LV_SYMBOL_DIRECTORY " %s", (slash = strrchr(o, '/')) ? slash + 1 : o + 7);
	else
		snprintf(buf, sizeof(buf), "%s", tr("Queue"));
	lv_label_set_text(q->title, buf);
}

static void queue_style_rows(lv_obj_t *list)
{
	int n, first;
	bool dark;

	if (!ui_theme_is_opensky() || !list)
		return;
	n = vlist_count(list);
	first = vlist_first(list);
	dark = ui_theme_is_dark();
	for (int i = first; i < n && i < first + 12; i++) {
		lv_obj_t *obj = vlist_row_obj(list, i);
		struct vrow r;

		if (!obj)
			continue;
		vlist_get_row(list, i, &r);
		if (r.header) {
			lv_obj_set_style_bg_color(obj, dark ? ui_color_sky_frame() : ui_color_surface(), 0);
			lv_obj_set_style_bg_opa(obj, dark ? 24 : LV_OPA_80, 0);
			lv_obj_set_style_border_width(obj, 0, 0);
		} else if (r.active) {
			lv_obj_set_style_bg_color(obj, dark ? ui_color_sky_frame() : ui_color_accent_soft(), 0);
			lv_obj_set_style_bg_opa(obj, dark ? 52 : LV_OPA_80, 0);
			lv_obj_set_style_border_width(obj, 1, 0);
			lv_obj_set_style_border_color(obj, app.accent, 0);
			lv_obj_set_style_border_opa(obj, dark ? LV_OPA_80 : LV_OPA_60, 0);
		} else if (dark && (r.icon || r.text[0] || r.sub[0] || r.right[0] || r.swatch)) {
			lv_obj_set_style_bg_color(obj, ui_color_sky_frame(), 0);
			lv_obj_set_style_bg_opa(obj, 34, 0);
			lv_obj_set_style_border_width(obj, 1, 0);
			lv_obj_set_style_border_color(obj, ui_color_sky_frame(), 0);
			lv_obj_set_style_border_opa(obj, LV_OPA_20, 0);
		}
	}
}

static void queue_list_scroll(lv_event_t *e)
{
	queue_style_rows(lv_event_get_user_data(e));
}

static void queue_attach_opensky(lv_obj_t *list)
{
	uint32_t n;

	if (!ui_theme_is_opensky() || !list)
		return;
	n = lv_obj_get_child_count(list);
	for (uint32_t i = 0; i < n; i++) {
		lv_obj_t *c = lv_obj_get_child(list, i);
		if (lv_obj_get_scroll_dir(c) == LV_DIR_VER) {
			lv_obj_add_event_cb(c, queue_list_scroll, LV_EVENT_SCROLL, list);
			break;
		}
	}
}

static void reload(struct queue *q, bool to_current)
{
	pager_open(&q->z, NULL);
	set_title(q);
	groups_build(&q->g, &q->z);
	vlist_reload(q->list);
	if (to_current && app.mpd.song_pos >= 0)
		vlist_scroll_to(q->list, groups_row_of(&q->g, app.mpd.song_pos), true);
	queue_style_rows(q->list);
}

static void on_event(uint32_t evs, void *ctx)
{
	struct queue *q = ctx;

	if (evs & (EV_QUEUE | EV_SETTINGS))
		reload(q, false);
	else {
		vlist_refresh(q->list);
		queue_style_rows(q->list);
	}
}

static void click(void *ctx, int row)
{
	int idx = groups_track_at(&((struct queue *)ctx)->g, row);

	if (idx >= 0 && !np_continue(idx == app.mpd.song_pos))
		mpdc_play_pos(idx);
}

enum { Q_PLAY, Q_NEXT, Q_UP, Q_DOWN, Q_REMOVE, Q_FOLDER, Q_INFO, Q_FAV };

static void item_picked(int choice, void *ctx)
{
	struct queue *q = lv_obj_get_user_data(lv_screen_active());
	int idx = (int)(intptr_t)ctx;
	const struct item *it = q ? pager_at(&q->z, idx) : NULL;
	char *path, *slash;

	if (!it)
		return;
	switch (choice) {
	case Q_PLAY:
		mpdc_play_pos(idx);
		break;
	case Q_NEXT:
		if (app.mpd.song_pos >= 0 && idx != app.mpd.song_pos)
			mpdc_queue_move(idx, idx > app.mpd.song_pos ? app.mpd.song_pos + 1 : app.mpd.song_pos);
		break;
	case Q_UP:
		if (idx > 0)
			mpdc_queue_move(idx, idx - 1);
		break;
	case Q_DOWN:
		if (idx + 1 < q->z.n)
			mpdc_queue_move(idx, idx + 1);
		break;
	case Q_REMOVE:
		mpdc_queue_delete(idx);
		break;
	case Q_FOLDER:
		path = mpdc_path_for_uri(it->uri);
		if (path && (slash = strrchr(path, '/'))) {
			*slash = 0;
			folders_open_at(path, slash + 1);
		}
		free(path);
		break;
	case Q_INFO:
		ui_info(tr("File"), it->uri);
		break;
	case Q_FAV:
		favs_toggle(it->uri);
		break;
	}
}

static void hold(void *ctx, int row)
{
	const char *items[] = { "Play", "Play next", "Move up", "Move down", "Remove", "Go to folder", "File", NULL };
	struct queue *q = ctx;
	const struct item *it = pager_at(&q->z, q->g.map[row]);
	char buf[256];

	if (!it)
		return;
	items[Q_FAV] = favs_label(it->uri);
	for (int i = 0; i < 8; i++) items[i] = tr(items[i]);
	ui_menu(song_label(it, buf, sizeof(buf)), items, 8, item_picked, (void *)(intptr_t)q->g.map[row]);
}

static const struct vlist_ops ops = { .count = count, .row = row, .click = click, .hold = hold };

static void save_named(const char *text, void *ctx)
{
	(void)ctx;
	if (!text[0] || strchr(text, '/')) {
		ui_toast("Invalid name");
		return;
	}
	if (mpdc_playlist_save_queue(text))
		ui_toast("Saved");
}

static void do_clear(void *ctx)
{
	(void)ctx;
	mpdc_queue_clear();
}

static void sort_picked(int idx, void *ctx)
{
	struct queue *q = ctx;

	if (idx < q->n_presets && mpdc_sort_queue(q->presets[idx]))
		ui_toast("Sorted");
	reload(q, true);
}

static const char *const groups_values[] = { "none", "album", "folder", "both" };
static const char *const groups_labels[] = { "No grouping", "Album", "Folder", "Album and folder" };

static void group_picked(int idx, void *ctx)
{
	(void)ctx;
	sysc_set("pl.group", groups_values[idx]);
}

static void title_picked(int idx, void *ctx)
{
	struct queue *q = ctx;
	const char *translated[4];

	switch (idx) {
	case 0:
		if (app.mpd.song_pos >= 0)
			vlist_scroll_to(q->list, groups_row_of(&q->g, app.mpd.song_pos), true);
		break;
	case 4:
		if (q->z.n > SORT_MAX) {
			ui_toast("Too many songs to sort");
			break;
		}
		sort_presets_free(q->labels, q->presets, q->n_presets);
		q->n_presets = sort_presets(&q->labels, &q->presets);
		ui_menu(tr("Sort by"), (const char *const *)q->labels, q->n_presets, sort_picked, q);
		break;
	case 5:
		for (int i = 0; i < 4; i++) translated[i] = tr(groups_labels[i]);
		ui_pick(tr("Group by"), translated, 4, set_get_enum("pl.group"), group_picked, NULL);
		break;
	case 1:
		ui_text_input(tr("Save as playlist"), "", false, save_named, NULL);
		break;
	case 2:
		mpdc_queue_shuffle();
		break;
	case 3:
		ui_confirm("Clear the queue?", "Clear", do_clear, NULL);
		break;
	}
}

static void title_click(lv_event_t *e)
{
	static const char *const items[] = { "Go to current", "Save as playlist…", "Shuffle queue", "Clear queue", "Sort…",
					     "Group by…" };
	const char *translated[6];
	for (int i = 0; i < 6; i++) translated[i] = tr(items[i]);
	ui_menu(tr("Queue"), translated, 6, title_picked, lv_event_get_user_data(e));
}

static void on_delete(lv_event_t *e)
{
	struct queue *q = lv_event_get_user_data(e);

	sort_presets_free(q->labels, q->presets, q->n_presets);
	groups_free(&q->g);
	pager_free(&q->z);
	free(q);
}

static lv_obj_t *create(void *arg)
{
	struct queue *q = calloc(1, sizeof(*q));

	(void)arg;
	q->scr = ui_screen(tr("Queue"), &q->title);
	lv_obj_set_user_data(q->scr, q);
	lv_obj_set_clickable(q->title, true);
	lv_obj_set_ext_click_area(q->title, 12);
	lv_obj_add_event_cb(q->title, title_click, LV_EVENT_CLICKED, q);
	q->list = vlist_create(q->scr, &ops, q);
	lv_obj_set_size(q->list, SCR_W, SCR_H - CONTENT_Y);
	lv_obj_set_pos(q->list, 0, CONTENT_Y);
	queue_attach_opensky(q->list);
	vlist_set_empty(q->list, "Queue is empty");
	reload(q, true);
	app_listen(q->scr, EV_QUEUE | EV_SONG | EV_STATUS | EV_SETTINGS, on_event, q);
	lv_obj_add_event_cb(q->scr, on_delete, LV_EVENT_DELETE, q);
	return q->scr;
}

const struct screen_ops scr_queue = { .name = "queue", .create = create };
