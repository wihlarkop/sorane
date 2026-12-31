#include "groups.h"
#include "mpdc.h"
#include "ui.h"
#include "lang.h"

#include <disc/settings.h>

#include <disc/text.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct pls {
	lv_obj_t *scr, *list;
	char **names;
	int n;
	int target;
};

static void free_names(struct pls *p)
{
	for (int i = 0; i < p->n; i++)
		free(p->names[i]);
	free(p->names);
	p->names = NULL;
	p->n = 0;
}

static void reload(struct pls *p)
{
	free_names(p);
	p->n = mpdc_playlists(&p->names);
	if (p->n < 0)
		p->n = 0;
	vlist_reload(p->list);
}

static int count(void *ctx)
{
	return ((struct pls *)ctx)->n;
}

static void mode_key(char *key, size_t len, const char *name)
{
	snprintf(key, len, "pl.mode.%s", name);
}

static void row(void *ctx, int idx, struct vrow *r)
{
	struct pls *p = ctx;
	char key[300];
	const char *mode;

	r->icon = LV_SYMBOL_FILE;
	r->icon_tint = true;
	r->icon_color = ui_color_icon_playlist();
	snprintf(r->text, sizeof(r->text), "%s", p->names[idx]);
	r->active = !strcmp(p->names[idx], app_loaded_playlist());
	mode_key(key, sizeof(key), p->names[idx]);
	mode = state_get(key);
	if (mode && *mode)
		snprintf(r->right, sizeof(r->right), "%s", !strcmp(mode, "random") ? LV_SYMBOL_SHUFFLE : !strcmp(mode, "noloop") ? "1×" : LV_SYMBOL_LOOP);
}

static uint32_t letter(void *ctx, int idx)
{
	return index_letter(((struct pls *)ctx)->names[idx]);
}

static void click(void *ctx, int idx)
{
	nav_push(&scr_playlist, ((struct pls *)ctx)->names[idx]);
}

static void save_order(struct pls *p)
{
	mpdc_playlist_order_set(p->names, p->n);
}

static void renamed(const char *text, void *ctx)
{
	struct pls *p = ctx;

	if (!text[0] || strchr(text, '/')) {
		ui_toast("Invalid name");
		return;
	}
	if (p->target < p->n && mpdc_playlist_rename(p->names[p->target], text)) {
		free(p->names[p->target]);
		p->names[p->target] = strdup(text);
		save_order(p);
	}
}

static void do_delete(void *ctx)
{
	struct pls *p = ctx;

	if (p->target < p->n)
		mpdc_playlist_delete(p->names[p->target]);
}

static const char *const modes[] = { "", "seq", "random", "noloop" };
static const char *const mode_labels[] = { "Default", "Sequential", "Shuffle", "Sequential, no loop" };

static void mode_picked(int idx, void *ctx)
{
	struct pls *p = ctx;
	char key[300];

	if (p->target < 0 || p->target >= p->n)
		return;
	mode_key(key, sizeof(key), p->names[p->target]);
	state_set(key, idx ? modes[idx] : NULL);
	if (!strcmp(p->names[p->target], app_loaded_playlist()))
		mpdc_set_order(idx ? modes[idx] : "seq");
	vlist_refresh(p->list);
}

static void move(struct pls *p, int d)
{
	int i = p->target, j = i + d;
	char *t;

	if (j < 0 || j >= p->n)
		return;
	t = p->names[i];
	p->names[i] = p->names[j];
	p->names[j] = t;
	save_order(p);
	vlist_refresh(p->list);
}

static void item_picked(int choice, void *ctx)
{
	struct pls *p = ctx;
	char key[300];
	const char *mode;
	int cur = 0;
	const char *translated[4];

	if (p->target >= p->n)
		return;
	switch (choice) {
	case 0:
		mpdc_playlist_play(p->names[p->target], 0, NULL, true);
		break;
	case 1:
		mpdc_playlist_play(p->names[p->target], 0, "random", true);
		break;
	case 2:
		ui_text_input(tr("Rename"), p->names[p->target], false, renamed, p);
		break;
	case 3:
		mode_key(key, sizeof(key), p->names[p->target]);
		mode = state_get(key);
		for (int i = 1; i < 4; i++)
			if (mode && !strcmp(mode, modes[i]))
				cur = i;
		for (int i = 0; i < 4; i++) translated[i] = tr(mode_labels[i]);
		ui_pick(tr("Play order"), translated, 4, cur, mode_picked, p);
		break;
	case 4:
		move(p, -1);
		break;
	case 5:
		move(p, 1);
		break;
	case 6:
		plexport_one(p->names[p->target]);
		break;
	case 7:
		ui_confirm("Delete this playlist?", "Delete", do_delete, p);
		break;
	}
}

static void hold(void *ctx, int idx)
{
	static const char *const items[] = { "Play", "Shuffle", "Rename", "Play order", "Move up", "Move down", "Export to card", "Delete" };
	struct pls *p = ctx;
	const char *translated[8];

	p->target = idx;
	for (int i = 0; i < 8; i++) translated[i] = tr(items[i]);
	ui_menu(p->names[idx], translated, 8, item_picked, p);
}

static const struct vlist_ops ops = { .count = count, .row = row, .click = click, .hold = hold, .letter = letter };

/* Creating over an existing name would silently empty that playlist. */
static bool exists(const char *name)
{
	char **names;
	int n = mpdc_playlists(&names);
	bool found = false;

	for (int i = 0; i < n; i++) {
		found |= !strcmp(names[i], name);
		free(names[i]);
	}
	if (n > 0)
		free(names);
	return found;
}

static void new_named(const char *text, void *ctx)
{
	(void)ctx;
	if (!text[0] || strchr(text, '/')) {
		ui_toast("Invalid name");
		return;
	}
	if (exists(text))
		ui_toast("A playlist with this name exists");
	else if (mpdc_playlist_create(text, NULL, 0) >= 0)
		ui_toast("Created");
}

static void title_picked(int idx, void *ctx)
{
	(void)ctx;
	if (idx == 0)
		ui_text_input(tr("New playlist"), "", false, new_named, NULL);
	else if (idx == 1)
		plexport_all();
	else if (idx == 2 && app_loaded_playlist()[0])
		nav_push(&scr_playlist, (void *)app_loaded_playlist());
}

static void title_click(lv_event_t *e)
{
	static const char *const items[] = { "New empty playlist…", "Export all to card", "Open loaded playlist" };
	const char *translated[3];
	for (int i = 0; i < 3; i++) translated[i] = tr(items[i]);
	ui_menu(tr("Playlists"), translated, app_loaded_playlist()[0] ? 3 : 2, title_picked, lv_event_get_user_data(e));
}

static void on_event(uint32_t evs, void *ctx)
{
	struct pls *p = ctx;

	if (evs & EV_PLAYLISTS)
		reload(p);
	else
		vlist_refresh(p->list);
}

static void on_delete(lv_event_t *e)
{
	struct pls *p = lv_event_get_user_data(e);

	free_names(p);
	free(p);
}

static void smart_click(lv_event_t *e)
{
	(void)e;
	nav_push(&scr_smart_pl, NULL);
}

static lv_obj_t *create(void *arg)
{
	struct pls *p = calloc(1, sizeof(*p));
	lv_obj_t *title, *smart;

	(void)arg;
	p->scr = ui_screen(tr("Playlists"), &title);
	lv_obj_set_clickable(title, true);
	lv_obj_set_ext_click_area(title, 12);
	lv_obj_add_event_cb(title, title_click, LV_EVENT_CLICKED, p);
	p->list = vlist_create(p->scr, &ops, p);
	lv_obj_set_size(p->list, SCR_W, SCR_H - CONTENT_Y - 58);
	lv_obj_set_pos(p->list, 0, CONTENT_Y);
	vlist_set_empty(p->list, "No playlists.\nHold a folder → Create playlist,\nor copy .m3u files to the\nPlaylists folder on the card");
	smart = ui_text_button(p->scr, "Smart Playlists", smart_click, NULL);
	lv_obj_set_size(smart, 160, 34);
	lv_obj_align(smart, LV_ALIGN_BOTTOM_MID, 0, -22);
	if (ui_theme_is_opensky())
		discui_opensky_style_dialog_btn(smart, false);
	reload(p);
	app_listen(p->scr, EV_PLAYLISTS | EV_QUEUE, on_event, p);
	lv_obj_add_event_cb(p->scr, on_delete, LV_EVENT_DELETE, p);
	return p->scr;
}

const struct screen_ops scr_playlists = { .name = "playlists", .create = create };

struct pl {
	lv_obj_t *scr, *list;
	char name[512];
	struct pager z;
	struct groups g;
	int target;
	char **labels, **presets;
	int n_presets;
};

static bool pl_is_current(const struct pl *p, int idx, const struct item *it)
{
	return idx == app.mpd.song_pos && !strcmp(it->uri, app.mpd.cur.uri) && !strcmp(p->name, app_loaded_playlist());
}

static void pl_reload(struct pl *p)
{
	pager_open(&p->z, p->name);
	groups_build(&p->g, &p->z);
	vlist_reload(p->list);
}

static int pl_count(void *ctx)
{
	return ((struct pl *)ctx)->g.n;
}

static void pl_row(void *ctx, int row, struct vrow *r)
{
	struct pl *p = ctx;
	char buf[256];
	int idx = p->g.map[row];

	if (idx < 0) {
		snprintf(r->text, sizeof(r->text), "%s", p->g.head[-idx - 1]);
		snprintf(r->sub, sizeof(r->sub), "%s", p->g.head_sub[-idx - 1]);
		r->header = true;
		return;
	}

	const struct item *it = pager_at(&p->z, idx);

	r->active = it && pl_is_current(p, idx, it);
	if (!it)
		return;
	snprintf(r->text, sizeof(r->text), "%s", song_label(it, buf, sizeof(buf)));
	snprintf(r->sub, sizeof(r->sub), "%s", it->artist);
	if (it->dur_ms)
		fmt_time(r->right, sizeof(r->right), it->dur_ms);
}

static void pl_play(struct pl *p, int idx)
{
	if (strcmp(p->name, app_loaded_playlist()) || app.mpd.queue_len != p->z.n)
		mpdc_playlist_play(p->name, idx, NULL, true);
	else if (mpdc_play_pos(idx))
		nav_push(&scr_np, NULL);
}

static void pl_click(void *ctx, int row)
{
	struct pl *p = ctx;
	int idx = groups_track_at(&p->g, row);
	const struct item *it = pager_at(&p->z, idx);

	if (idx >= 0 && !np_continue(it && pl_is_current(p, idx, it)))
		pl_play(p, idx);
}

static void pl_picked(int choice, void *ctx)
{
	struct pl *p = ctx;
	int i = p->target;
	char *path, *slash;

	const struct item *it = pager_at(&p->z, i);

	if (!it)
		return;
	switch (choice) {
	case 0:
		pl_play(p, i);
		break;
	case 1:
		if (i > 0)
			mpdc_playlist_move(p->name, i, i - 1);
		break;
	case 2:
		if (i + 1 < p->z.n)
			mpdc_playlist_move(p->name, i, i + 1);
		break;
	case 3:
		mpdc_playlist_remove(p->name, i);
		break;
	case 4:
		path = mpdc_path_for_uri(it->uri);
		if (path && (slash = strrchr(path, '/'))) {
			*slash = 0;
			folders_open_at(path, slash + 1);
		}
		free(path);
		break;
	case 5:
		ui_play_next(it->uri);
		break;
	case 6:
		favs_toggle(it->uri);
		break;
	}
}

static void pl_hold(void *ctx, int row)
{
	const char *items[] = { "Play from here", "Move up", "Move down", "Remove", "Go to folder", "Play next", NULL };
	struct pl *p = ctx;
	const struct item *it = pager_at(&p->z, p->g.map[row]);
	char buf[256];

	if (!it)
		return;
	p->target = p->g.map[row];
	items[6] = favs_label(it->uri);
	for (int i = 0; i < 7; i++) items[i] = tr(items[i]);
	ui_menu(song_label(it, buf, sizeof(buf)), items, 7, pl_picked, p);
}

static const struct vlist_ops pl_ops = { .count = pl_count, .row = pl_row, .click = pl_click, .hold = pl_hold };

static void pl_event(uint32_t evs, void *ctx)
{
	struct pl *p = ctx;

	if (evs & (EV_PLAYLISTS | EV_SETTINGS))
		pl_reload(p);
	else
		vlist_refresh(p->list);
}

static void pl_sort_picked(int idx, void *ctx)
{
	struct pl *p = ctx;

	if (idx < p->n_presets && mpdc_sort_playlist(p->name, p->presets[idx]))
		ui_toast("Sorted");
	pl_reload(p);
	if (!strcmp(p->name, app_loaded_playlist()) && app.mpd.song_pos >= 0)
		vlist_scroll_to(p->list, groups_row_of(&p->g, app.mpd.song_pos), true);
	else
		vlist_scroll_to(p->list, 0, false);
}

static const char *const groups_values[] = { "none", "album", "folder", "both" };
static const char *const groups_labels[] = { "No grouping", "Album", "Folder", "Album and folder" };

static void group_picked(int idx, void *ctx)
{
	(void)ctx;
	sysc_set("pl.group", groups_values[idx]);
}

static void pl_title_picked(int idx, void *ctx)
{
	struct pl *p = ctx;
	const char *translated[4];

	switch (idx) {
	case 0:
		mpdc_playlist_play(p->name, 0, NULL, true);
		break;
	case 1:
		if (p->z.n > SORT_MAX) {
			ui_toast("Too many songs to sort");
			break;
		}
		sort_presets_free(p->labels, p->presets, p->n_presets);
		p->n_presets = sort_presets(&p->labels, &p->presets);
		ui_menu(tr("Sort by"), (const char *const *)p->labels, p->n_presets, pl_sort_picked, p);
		break;
	case 2:
		for (int i = 0; i < 4; i++) translated[i] = tr(groups_labels[i]);
		ui_pick(tr("Group by"), translated, 4, set_get_enum("pl.group"), group_picked, NULL);
		break;
	}
}

static void pl_title_click(lv_event_t *e)
{
	static const char *const items[] = { "Play", "Sort…", "Group by…" };
	struct pl *p = lv_event_get_user_data(e);
	const char *translated[3];

	for (int i = 0; i < 3; i++) translated[i] = tr(items[i]);
	ui_menu(p->name, translated, 3, pl_title_picked, p);
}

static void pl_delete(lv_event_t *e)
{
	struct pl *p = lv_event_get_user_data(e);

	sort_presets_free(p->labels, p->presets, p->n_presets);
	groups_free(&p->g);
	pager_free(&p->z);
	free(p);
}

static lv_obj_t *pl_create(void *arg)
{
	struct pl *p = calloc(1, sizeof(*p));

	lv_obj_t *title;

	snprintf(p->name, sizeof(p->name), "%s", arg ? (const char *)arg : "");
	p->scr = ui_screen(p->name, &title);
	lv_obj_set_user_data(p->scr, p);
	lv_obj_set_clickable(title, true);
	lv_obj_set_ext_click_area(title, 12);
	lv_obj_add_event_cb(title, pl_title_click, LV_EVENT_CLICKED, p);
	p->list = vlist_create(p->scr, &pl_ops, p);
	lv_obj_set_size(p->list, SCR_W, SCR_H - CONTENT_Y);
	lv_obj_set_pos(p->list, 0, CONTENT_Y);
	vlist_set_empty(p->list, "Empty playlist");
	pl_reload(p);
	if (!strcmp(p->name, app_loaded_playlist()) && app.mpd.song_pos >= 0 && app.mpd.song_pos < p->z.n)
		vlist_scroll_to(p->list, groups_row_of(&p->g, app.mpd.song_pos), true);
	app_listen(p->scr, EV_PLAYLISTS | EV_SONG | EV_QUEUE | EV_SETTINGS, pl_event, p);
	lv_obj_add_event_cb(p->scr, pl_delete, LV_EVENT_DELETE, p);
	return p->scr;
}

static const char *pl_describe(lv_obj_t *scr, int *level)
{
	(void)level;
	return ((struct pl *)lv_obj_get_user_data(scr))->name;
}

const struct screen_ops scr_playlist = { .name = "playlist", .create = pl_create, .describe = pl_describe };

struct add_ctx {
	char **uris, **names;
	int n, n_names, requested;
	char suggest[256];
};

static struct add_ctx *pending_add;

static void add_free(struct add_ctx *a)
{
	if (a == pending_add)
		pending_add = NULL;
	for (int i = 0; i < a->n; i++)
		free(a->uris[i]);
	for (int i = 0; i < a->n_names; i++)
		free(a->names[i]);
	free(a->uris);
	free(a->names);
	free(a);
}

static void add_named(const char *text, void *ctx)
{
	struct add_ctx *a = ctx;

	if (text[0] && !strchr(text, '/')) {
		mpdc_playlist_append(text, a->uris, a->n, a->requested);
	} else if (text[0]) {
		ui_toast("Invalid name");
	}
	add_free(a);
}

static void add_picked(int idx, void *ctx)
{
	struct add_ctx *a = ctx;

	if (idx == 0)
		ui_text_input(tr("New playlist"), a->suggest, false, add_named, a);
	else
		add_named(a->names[idx - 1], a);
}

void playlist_add_uris(char *const *uris, int n, const char *suggest)
{
	struct add_ctx *a;
	const char **items;

	if (pending_add)
		add_free(pending_add);
	a = calloc(1, sizeof(*a));
	a->uris = calloc(n + 1, sizeof(char *));
	a->requested = n;
	for (int i = 0; i < n; i++)
		if (strncmp(uris[i], "file://", 7) && uris[i][0] != '/')
			a->uris[a->n++] = strdup(uris[i]);
	if (!a->n) {
		ui_toast("Nothing to add (not in library)");
		add_free(a);
		return;
	}
	snprintf(a->suggest, sizeof(a->suggest), "%s", suggest ? suggest : "");
	a->n_names = mpdc_playlists(&a->names);
	if (a->n_names < 0)
		a->n_names = 0;
	items = calloc(a->n_names + 1, sizeof(char *));
	items[0] = tr(LV_SYMBOL_PLUS " New playlist…");
	for (int i = 0; i < a->n_names; i++)
		items[i + 1] = a->names[i];
	pending_add = a;
	ui_menu(tr("Add to playlist"), items, a->n_names + 1, add_picked, a);
	free(items);
}
