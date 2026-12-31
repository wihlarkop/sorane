#include "mpdc.h"
#include "ui.h"
#include "lang.h"

#include <disc/text.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define PAGE 16
#define STEP 14
#define PITCH 170
#define LIST_LIMIT (8 * 1024 * 1024)

struct album_index { size_t name, artist; };

struct flow {
	lv_obj_t *scr, *strip, *pill, *title, *artist, *card[PAGE], *img[PAGE], *initial[PAGE];
	struct albums albums;
	char *names;
	struct album_index *list;
	size_t used, capacity, list_capacity;
	int offset, total, index, slot[5];
	bool updating, needs_thumbnails;
	void (*selected)(void *, const char *, const char *);
	void *ctx;
};

static bool append_album(struct flow *f, const char *name, const char *artist)
{
	size_t a = strlen(name) + 1, b = strlen(artist) + 1, need = f->used + a + b;
	if (need > LIST_LIMIT || need < f->used)
		return false;
	if (need > f->capacity) {
		size_t cap = f->capacity ? f->capacity : 1024;
		while (cap < need) cap *= 2;
		char *p = realloc(f->names, cap);
		if (!p) return false;
		f->names = p;
		f->capacity = cap;
	}
	if ((size_t)f->total == f->list_capacity) {
		size_t cap = f->list_capacity ? f->list_capacity * 2 : 64;
		if (cap > LIST_LIMIT / sizeof(*f->list)) return false;
		struct album_index *p = realloc(f->list, cap * sizeof(*p));
		if (!p) return false;
		f->list = p;
		f->list_capacity = cap;
	}
	f->list[f->total++] = (struct album_index){ f->used, f->used + a };
	memcpy(f->names + f->used, name, a);
	memcpy(f->names + f->used + a, artist, b);
	f->used = need;
	return true;
}

static int read_albums(struct flow *f)
{
#ifdef SORANE_WEBDEMO
	struct albums all = { 0 };
	int n = mpdc_albums((const char *const[]){ NULL }, 1, &all);
	bool ok = n >= 0;

	for (int i = 0; ok && i < n; i++)
		ok = append_album(f, all.v[i].name, all.v[i].artist);
	albums_free(&all);
	return ok ? 0 : -1;
#else
	struct mpd_connection *c = mpdc();
	struct mpd_pair *p;
	char artist[512] = "";
	bool ok = true;

	if (!c || !mpd_search_db_tags(c, MPD_TAG_ALBUM) ||
	    !mpd_search_add_group_tag(c, MPD_TAG_ALBUM_ARTIST) || !mpd_search_commit(c)) {
		mpdc_check("list");
		return -1;
	}
	while ((p = mpd_recv_pair(c))) {
		if (!strcasecmp(p->name, "AlbumArtist")) {
			snprintf(artist, sizeof(artist), "%s", p->value);
		} else if (!strcasecmp(p->name, "Album") && p->value[0]) {
			if (ok && !append_album(f, p->value, artist))
				ok = false;
		}
		mpd_return_pair(c, p);
	}
	if (mpd_connection_get_error(c) != MPD_ERROR_SUCCESS || !ok) {
		mpdc_check("list");
		return -1;
	}
	return 0;
#endif
}

static int page(struct flow *f, int offset)
{
	f->albums.n = f->total - offset;
	if (f->albums.n > PAGE) f->albums.n = PAGE;
	for (int i = 0; i < f->albums.n; i++) {
		struct album_index *a = &f->list[offset + i];
		f->albums.v[i] = (struct album){ f->names + a->name, f->names + a->artist, 0 };
	}
	f->offset = offset;
	return f->albums.n;
}

static void update_images(struct flow *f)
{
	for (int i = 0; i < 5; i++) {
		int n = f->slot[i];
		const lv_image_dsc_t *d = cover_thumb(i);
		if (n < 0 || n >= f->albums.n)
			continue;
		lv_image_set_src(f->img[n], d);
		lv_obj_set_hidden(f->img[n], !d);
		lv_obj_set_hidden(f->initial[n], d != NULL);
	}
}

static void cover_event(uint32_t evs, void *ctx)
{
	if (evs & EV_COVER)
		update_images(ctx);
}

static void thumbnails(struct flow *f)
{
	for (int i = 0; i < 5; i++) {
		int n = f->slot[i];
		if (n >= 0 && (n < f->index - 2 || n > f->index + 2)) {
			lv_image_set_src(f->img[n], NULL);
			lv_obj_set_hidden(f->img[n], true);
			lv_obj_set_hidden(f->initial[n], false);
			cover_thumb_clear(i);
			f->slot[i] = -1;
		}
	}
	for (int n = f->index - 2; n <= f->index + 2; n++) {
		char a[1100], b[1100], expr[2300];
		struct items songs = { 0 };
		int i;

		if (n < 0 || n >= f->albums.n)
			continue;
		for (i = 0; i < 5 && f->slot[i] != n; i++);
		if (i < 5)
			continue;
		for (i = 0; i < 5 && f->slot[i] >= 0; i++);
		if (i == 5)
			continue;
		f->slot[i] = n;
		if (
		    !filter_quote(a, sizeof(a), f->albums.v[n].name) ||
		    !filter_quote(b, sizeof(b), f->albums.v[n].artist) ||
		    snprintf(expr, sizeof(expr), "((Album == %s) AND (AlbumArtist == %s))", a, b) >= (int)sizeof(expr))
			continue;
		if (mpdc_songs(expr, 1, &songs) > 0)
			cover_thumb_request(i, songs.v[0].uri);
		items_free(&songs);
	}
	f->needs_thumbnails = false;
}

static void style_glass_obj(lv_obj_t *o, int radius, int dark_opa, int light_opa)
{
	bool dark = ui_theme_is_dark();

	lv_obj_set_style_bg_color(o, dark ? ui_color_sky_frame() : ui_color_surface(), 0);
	lv_obj_set_style_bg_opa(o, dark ? dark_opa : light_opa, 0);
	lv_obj_set_style_radius(o, radius, 0);
	lv_obj_set_style_border_width(o, 1, 0);
	lv_obj_set_style_border_color(o, dark ? ui_color_sky_frame() : ui_color_border(), 0);
	lv_obj_set_style_border_opa(o, dark ? LV_OPA_20 : LV_OPA_50, 0);
	lv_obj_set_style_shadow_width(o, 0, 0);
}

static void style_sky_card(lv_obj_t *card, lv_obj_t *initial, bool active)
{
	bool dark = ui_theme_is_dark();

	style_glass_obj(card, active ? 18 : 14, active ? 50 : 32, active ? LV_OPA_80 : LV_OPA_60);
	lv_obj_set_style_clip_corner(card, true, 0);
	lv_obj_set_style_border_width(card, active ? 2 : 1, 0);
	lv_obj_set_style_border_color(card, active ? app.accent : (dark ? ui_color_sky_frame() : ui_color_border()), 0);
	lv_obj_set_style_border_opa(card, active ? (dark ? LV_OPA_80 : LV_OPA_70) : (dark ? LV_OPA_20 : LV_OPA_50), 0);
	lv_obj_set_style_border_post(card, true, 0);
	lv_obj_set_style_text_color(initial, active ? app.accent : ui_color_text(), 0);
}

static lv_obj_t *make_sky_ring(lv_obj_t *scr)
{
	lv_obj_t *ring = lv_obj_create(scr);

	lv_obj_remove_style_all(ring);
	lv_obj_set_size(ring, 336, 336);
	lv_obj_center(ring);
	lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(ring, 1, 0);
	lv_obj_set_style_border_color(ring, ui_color_sky_frame(), 0);
	lv_obj_set_style_border_opa(ring, ui_theme_is_dark() ? LV_OPA_20 : LV_OPA_60, 0);
	lv_obj_set_clickable(ring, false);
	lv_obj_set_scrollable(ring, false);
	return ring;
}

static void present(struct flow *f)
{
	bool sky = ui_theme_is_opensky();

	if (!f->albums.n) {
		lv_label_set_text(f->title, tr(app.mpd.connected ? "No albums" : "Music service not running"));
		lv_label_set_text(f->artist, "");
		if (sky && f->pill) {
			lv_obj_set_hidden(f->artist, true);
			lv_obj_align(f->title, LV_ALIGN_CENTER, 0, 0);
		}
		return;
	}
	if (sky && f->pill) {
		lv_obj_set_hidden(f->artist, false);
		lv_obj_align(f->title, LV_ALIGN_TOP_MID, 0, 6);
		lv_obj_align(f->artist, LV_ALIGN_BOTTOM_MID, 0, -6);
	}
	lv_label_set_text(f->title, f->albums.v[f->index].name);
	lv_label_set_text(f->artist, f->albums.v[f->index].artist);
	for (int i = 0; i < f->albums.n; i++) {
		bool active = i == f->index;
		int size = active ? 160 : 108;
		lv_obj_set_size(f->card[i], size, size);
		lv_image_set_scale(f->img[i], active ? 256 : 173);
		if (sky)
			style_sky_card(f->card[i], f->initial[i], active);
	}
}

static void clicked(lv_event_t *e)
{
	struct flow *f = lv_event_get_user_data(e);
	int n = (int)(intptr_t)lv_obj_get_user_data(lv_event_get_target_obj(e)) - 1;
	if (n == f->index && f->selected)
		f->selected(f->ctx, f->albums.v[n].name, f->albums.v[n].artist);
	else if (n >= 0 && n < f->albums.n)
		lv_obj_scroll_to_x(f->strip, n * PITCH, LV_ANIM_ON);
}

static void rebuild(struct flow *f, int offset, int index)
{
	f->updating = true;
	for (int i = 0; i < f->albums.n; i++)
		lv_image_set_src(f->img[i], NULL);
	for (int i = 0; i < 5; i++) {
		if (f->slot[i] >= 0) {
			int n = f->slot[i] + f->offset - offset;
			if (n < 0 || n >= PAGE || n < index - 2 || n > index + 2) {
				cover_thumb_clear(i);
				f->slot[i] = -1;
			} else {
				f->slot[i] = n;
			}
		}
	}
	lv_obj_clean(f->strip);
	if (page(f, offset) < 0) {
		lv_label_set_text(f->title, tr("Could not load albums"));
		lv_label_set_text(f->artist, "");
		f->updating = false;
		return;
	}
	f->index = index < f->albums.n ? index : f->albums.n ? f->albums.n - 1 : 0;
	for (int i = 0; i < f->albums.n; i++) {
		lv_obj_t *cell = lv_obj_create(f->strip);
		lv_obj_remove_style_all(cell);
		lv_obj_set_size(cell, PITCH, 180);
		lv_obj_set_flex_grow(cell, 0);
		lv_obj_set_scrollable(cell, false);
		lv_obj_set_user_data(cell, (void *)(intptr_t)(i + 1));
		lv_obj_add_event_cb(cell, clicked, LV_EVENT_CLICKED, f);
		f->card[i] = lv_obj_create(cell);
		lv_obj_remove_style_all(f->card[i]);
		lv_obj_set_style_bg_opa(f->card[i], LV_OPA_COVER, 0);
		lv_obj_set_style_bg_color(f->card[i], ui_theme_is_default() ? ui_color_faint() : ui_color_raised(), 0);
		if (!ui_theme_is_opensky() && !ui_theme_is_default()) {
			lv_obj_set_style_radius(f->card[i], 12, 0);
			lv_obj_set_style_border_width(f->card[i], 1, 0);
			lv_obj_set_style_border_color(f->card[i], ui_color_border(), 0);
		}
		lv_obj_center(f->card[i]);
		lv_obj_set_clickable(f->card[i], false);
		f->initial[i] = ui_label(f->card[i], app.font.l, "");
		if (ui_theme_is_opensky())
			style_sky_card(f->card[i], f->initial[i], i == f->index);
		else if (!ui_theme_is_default())
			lv_obj_set_style_text_color(f->initial[i], ui_color_text(), 0);
		char initial[8] = "?";
		const char *name = f->albums.v[i].name;
		const char *end = name;
		utf8_next(&end);
		if (end > name && end - name < (int)sizeof(initial)) {
			memcpy(initial, name, end - name);
			initial[end - name] = 0;
		}
		lv_label_set_text(f->initial[i], initial);
		lv_obj_center(f->initial[i]);
		f->img[i] = lv_image_create(f->card[i]);
		lv_obj_center(f->img[i]);
		lv_obj_set_clickable(f->img[i], false);
	}
	present(f);
	lv_obj_update_layout(f->strip);
	lv_obj_scroll_to_x(f->strip, f->index * PITCH, LV_ANIM_OFF);
	f->updating = false;
	thumbnails(f);
	update_images(f);
}

static void scroll_end(lv_event_t *e)
{
	struct flow *f = lv_event_get_user_data(e);
	int n;

	if (f->updating || !f->albums.n)
		return;
	n = (lv_obj_get_scroll_x(f->strip) + PITCH / 2) / PITCH;
	if (n < 0) n = 0;
	if (n >= f->albums.n) n = f->albums.n - 1;
	if (n == PAGE - 1 && f->offset + PAGE < f->total) {
		rebuild(f, f->offset + STEP, 1);
		return;
	}
	if (!n && f->offset > 0) {
		rebuild(f, f->offset - STEP, STEP);
		return;
	}
	if (n != f->index) {
		f->index = n;
		present(f);
		f->needs_thumbnails = true;
	}
	if (f->needs_thumbnails)
		thumbnails(f);
}

static void scrolling(lv_event_t *e)
{
	struct flow *f = lv_event_get_user_data(e);
	int n;

	if (f->updating || !f->albums.n)
		return;
	n = (lv_obj_get_scroll_x(f->strip) + PITCH / 2) / PITCH;
	if (n < 0) n = 0;
	if (n >= f->albums.n) n = f->albums.n - 1;
	if (n == f->index)
		return;
	f->index = n;
	f->needs_thumbnails = true;
	present(f);
	thumbnails(f);
}

static void deleted(lv_event_t *e)
{
	struct flow *f = lv_event_get_user_data(e);
	cover_thumbs_clear();
	free(f->albums.v);
	free(f->names);
	free(f->list);
	free(f);
}

struct flow_args {
	void (*selected)(void *, const char *, const char *);
	void *ctx;
};

static lv_obj_t *create(void *arg)
{
	struct flow_args *args = arg;
	struct flow *f = calloc(1, sizeof(*f));
	if (!f)
		return NULL;
	f->albums.v = calloc(PAGE, sizeof(*f->albums.v));
	if (!f->albums.v) {
		free(f);
		return NULL;
	}
	f->selected = args->selected;
	f->ctx = args->ctx;
	for (int i = 0; i < 5; i++)
		f->slot[i] = -1;
	f->scr = ui_screen(tr("Cover Flow"), NULL);
	if (ui_theme_is_opensky())
		make_sky_ring(f->scr);
	f->strip = lv_obj_create(f->scr);
	lv_obj_remove_style_all(f->strip);
	lv_obj_set_pos(f->strip, 0, 80);
	lv_obj_set_size(f->strip, SCR_W, 180);
	lv_obj_set_flex_flow(f->strip, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(f->strip, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_left(f->strip, (SCR_W - PITCH) / 2, 0);
	lv_obj_set_style_pad_right(f->strip, (SCR_W - PITCH) / 2, 0);
	lv_obj_set_style_pad_column(f->strip, 0, 0);
	lv_obj_set_scroll_dir(f->strip, LV_DIR_HOR);
	lv_obj_set_scroll_snap_x(f->strip, LV_SCROLL_SNAP_CENTER);
	lv_obj_set_scrollbar_mode(f->strip, LV_SCROLLBAR_MODE_OFF);
	lv_obj_add_event_cb(f->strip, scrolling, LV_EVENT_SCROLL, f);
	lv_obj_add_event_cb(f->strip, scroll_end, LV_EVENT_SCROLL_END, f);
	if (ui_theme_is_opensky()) {
		int th = lv_font_get_line_height(app.font.m);
		int ah = lv_font_get_line_height(app.font.s);

		f->pill = lv_obj_create(f->scr);
		lv_obj_remove_style_all(f->pill);
		lv_obj_set_size(f->pill, 224, th + ah + 14);
		lv_obj_align(f->pill, LV_ALIGN_TOP_MID, 0, 262);
		style_glass_obj(f->pill, 22, 36, LV_OPA_70);
		lv_obj_set_clickable(f->pill, false);
		lv_obj_set_scrollable(f->pill, false);

		f->title = ui_label(f->pill, app.font.m, "");
		lv_obj_set_size(f->title, 200, th);
		lv_label_set_long_mode(f->title, LV_LABEL_LONG_MODE_DOTS);
		lv_obj_set_style_text_align(f->title, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_set_style_text_color(f->title, ui_color_text(), 0);
		lv_obj_align(f->title, LV_ALIGN_TOP_MID, 0, 6);

		f->artist = ui_label(f->pill, app.font.s, "");
		lv_obj_set_size(f->artist, 192, ah);
		lv_label_set_long_mode(f->artist, LV_LABEL_LONG_MODE_DOTS);
		lv_obj_set_style_text_align(f->artist, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_set_style_text_color(f->artist, ui_color_text(), 0);
		lv_obj_set_style_text_opa(f->artist, LV_OPA_80, 0);
		lv_obj_align(f->artist, LV_ALIGN_BOTTOM_MID, 0, -6);
	} else {
		f->title = ui_label(f->scr, app.font.m, "");
		lv_obj_set_size(f->title, 256, lv_font_get_line_height(app.font.m));
		lv_label_set_long_mode(f->title, LV_LABEL_LONG_MODE_DOTS);
		lv_obj_set_style_text_align(f->title, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_align(f->title, LV_ALIGN_TOP_MID, 0, 272);
		f->artist = ui_label(f->scr, app.font.s, "");
		lv_obj_set_size(f->artist, 200, lv_font_get_line_height(app.font.s));
		lv_label_set_long_mode(f->artist, LV_LABEL_LONG_MODE_DOTS);
		lv_obj_set_style_text_align(f->artist, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_set_style_text_color(f->artist, ui_color_muted(), 0);
		lv_obj_align(f->artist, LV_ALIGN_TOP_MID, 0, 302);
	}
	lv_obj_add_event_cb(f->scr, deleted, LV_EVENT_DELETE, f);
	app_listen(f->scr, EV_COVER, cover_event, f);
	if (read_albums(f) < 0) {
		lv_label_set_text(f->title, tr("Could not load albums"));
	} else {
		rebuild(f, 0, 0);
	}
	return f->scr;
}

static const struct screen_ops screen = { .name = "coverflow", .create = create };

void coverflow_open(void (*selected)(void *, const char *, const char *), void *ctx)
{
	struct flow_args args = { selected, ctx };
	nav_push(&screen, &args);
}
