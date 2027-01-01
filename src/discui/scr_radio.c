#include "scr_radio.h"
#include "mpdc.h"
#include "radio.h"
#include "ui.h"
#include "lang.h"

#include <disc/paths.h>
#include <dirent.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_FILES 32
#define MAX_DIR_ENTRIES 256
#define FILTER_ALL 0
#define FILTER_FAVORITES 1
#define FILTER_CATEGORY_START 2

struct radio_screen {
	struct radio_list stations;
	lv_obj_t *list, *wifi, *station, *track, *stop, *filter, *hint;
	char categories[RADIO_MAX_STATIONS][RADIO_CATEGORY_SIZE];
	char favorites[RADIO_MAX_STATIONS][17];
	int rows[RADIO_MAX_STATIONS], n_rows, n_categories, selected;
	unsigned generation, filter_generation;
	int active;
};

static void load_dir(struct radio_list *list, int root, const char *path, char *buf)
{
	int fd = openat(root, path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	DIR *dir;
	struct dirent *entry;
	unsigned files = 0;

	if (fd < 0)
		return;
	dir = fdopendir(fd);
	if (!dir) {
		close(fd);
		return;
	}
	for (unsigned i = 0; i < MAX_DIR_ENTRIES && files < MAX_FILES &&
	     list->count < RADIO_MAX_STATIONS && (entry = readdir(dir)); i++) {
		char category[RADIO_CATEGORY_SIZE];
		const char *ext = strrchr(entry->d_name, '.');
		enum radio_format format;
		struct stat st;
		FILE *f;
		int file;

		if (!ext || ext == entry->d_name)
			continue;
		if (!strcasecmp(ext, ".pls"))
			format = RADIO_PLS;
		else if (!strcasecmp(ext, ".m3u") || !strcasecmp(ext, ".m3u8"))
			format = RADIO_M3U;
		else
			continue;
		files++;
		file = openat(dirfd(dir), entry->d_name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
		if (file < 0)
			continue;
		if (fstat(file, &st) || !S_ISREG(st.st_mode) || st.st_size > (off_t)RADIO_MAX_BYTES ||
		    !(f = fdopen(file, "r"))) {
			close(file);
			continue;
		}
		size_t n = fread(buf, 1, RADIO_MAX_BYTES + 1, f);
		if (!ferror(f) && n <= RADIO_MAX_BYTES) {
			snprintf(category, sizeof(category), "%.*s", (int)(ext - entry->d_name), entry->d_name);
			radio_parse(list, format, buf, n, category);
		}
		fclose(f);
	}
	closedir(dir);
}

static void load_stations(struct radio_list *list)
{
	char *buf = malloc(RADIO_MAX_BYTES + 1);

	list->count = 0;
	if (!buf)
		return;
	int root = open(disc_music_root(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (root >= 0) {
		int hidden = openat(root, ".discfw", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
		if (hidden >= 0) {
			load_dir(list, hidden, "radio", buf);
			close(hidden);
		}
		load_dir(list, root, "Radio", buf);
		close(root);
	}
	free(buf);
}

/* Stable on the device across playlist edits and independent of display name or category. */
static void favorite_id(const char *url, char id[17])
{
	uint64_t hash = UINT64_C(14695981039346656037);

	for (const unsigned char *p = (const unsigned char *)url; *p; p++)
		hash = (hash ^ *p) * UINT64_C(1099511628211);
	snprintf(id, 17, "%016" PRIx64, hash);
}

static void favorite_key(char key[32], int slot)
{
	snprintf(key, 32, "radio.favorite.%d", slot);
}

static int favorite_slot(const struct radio_screen *r, const char *url)
{
	char id[17];

	favorite_id(url, id);
	for (int i = 0; i < RADIO_MAX_STATIONS; i++)
		if (!strcmp(r->favorites[i], id))
			return i;
	return -1;
}

static bool online(void)
{
	return app.sys.connected && app.sys.wifi_connected;
}

static const char *filter_name(const struct radio_screen *r, int idx)
{
	if (idx == FILTER_ALL)
		return tr("All stations");
	if (idx == FILTER_FAVORITES)
		return tr("Favorites");
	return r->categories[idx - FILTER_CATEGORY_START];
}

static void filter_rows(struct radio_screen *r)
{
	r->n_rows = 0;
	for (size_t i = 0; i < r->stations.count; i++) {
		const struct radio_station *s = &r->stations.stations[i];

		if (r->selected == FILTER_ALL ||
		    (r->selected == FILTER_FAVORITES && favorite_slot(r, s->url) >= 0) ||
		    (r->selected >= FILTER_CATEGORY_START && !strcmp(s->category, filter_name(r, r->selected))))
			r->rows[r->n_rows++] = (int)i;
	}
	lv_label_set_text(lv_obj_get_child(r->filter, 0), filter_name(r, r->selected));
	vlist_set_empty(r->list, r->stations.count ? "No stations in this filter" : "");
	lv_obj_set_hidden(r->hint, r->stations.count != 0);
	vlist_reload(r->list);
}

static void reload(struct radio_screen *r)
{
	load_stations(&r->stations);
	r->generation++;
	r->n_categories = 0;
	r->selected = FILTER_ALL;
	for (size_t i = 0; i < r->stations.count; i++) {
		const char *category = r->stations.stations[i].category;
		int j = 0;

		if (!*category)
			continue;
		while (j < r->n_categories && strcmp(category, r->categories[j]))
			j++;
		if (j == r->n_categories) {
			snprintf(r->categories[j], sizeof(r->categories[j]), "%s", category);
			r->n_categories++;
		}
	}
	filter_rows(r);
}

static void update(uint32_t evs, void *ctx)
{
	struct radio_screen *r = ctx;
	bool connected = online();
	bool radio = app.mpd.connected && !strcmp(mpdc_queue_origin(), "radio");
	bool current = radio &&
		       app.mpd.cur.id >= 0 && app.mpd.cur.id == app.mpd.song_id;
	bool active = current && (app.mpd.state == PS_PLAY || app.mpd.state == PS_PAUSE);
	const char *station = NULL;

	if (evs & EV_MOUNT)
		reload(r);
	r->active = -1;
	if (current) {
		for (size_t i = 0; i < r->stations.count; i++)
			if (!strcmp(r->stations.stations[i].url, app.mpd.cur.uri)) {
				station = r->stations.stations[i].name;
				if (active)
					r->active = (int)i;
				break;
			}
	}
	lv_label_set_text(r->wifi, connected ? tr("Wi-Fi connected") : tr("Wi-Fi offline"));
	lv_obj_set_style_bg_color(r->wifi, connected ? ui_color_accent_soft() : ui_color_raised(), 0);
	lv_obj_set_style_text_color(r->wifi, connected ? ui_color_text() : ui_color_warning(), 0);
	lv_label_set_text(r->station, active ? (app.mpd.cur.name[0] ? app.mpd.cur.name :
					      station ? station : tr("Radio stream")) : tr("Radio idle"));
	const char *detail = !connected ? tr("Connect to Wi-Fi to play radio") :
		active && strcmp(app.mpd.cur.title, lv_label_get_text(r->station)) ? app.mpd.cur.title :
		radio && app.mpd.error[0] ? tr("Radio stream unavailable") : "";
	lv_label_set_text(r->track, detail);
	lv_obj_set_state(r->stop, LV_STATE_DISABLED, !active);
	vlist_refresh(r->list);
}

static int count(void *ctx)
{
	return ((struct radio_screen *)ctx)->n_rows;
}

static void row(void *ctx, int idx, struct vrow *out)
{
	const struct radio_screen *r = ctx;
	int i = r->rows[idx];
	const struct radio_station *s = &r->stations.stations[i];

	out->icon = LV_SYMBOL_AUDIO;
	out->active = i == r->active;
	out->accent_tint = out->active;
	out->dim = !online();
	snprintf(out->text, sizeof(out->text), "%s", s->name);
	snprintf(out->sub, sizeof(out->sub), "%s", s->category);
	if (favorite_slot(r, s->url) >= 0)
		snprintf(out->right, sizeof(out->right), "%s", LV_SYMBOL_OK);
}

static void play(void *ctx, int idx)
{
	struct radio_screen *r = ctx;

	if (mpdc_play_radio(r->stations.stations[r->rows[idx]].url))
		mpdc_refresh();
}

static void favorite(void *ctx, int idx)
{
	struct radio_screen *r = ctx;
	const char *url = r->stations.stations[r->rows[idx]].url;
	char key[32];
	int slot = favorite_slot(r, url);

	if (slot >= 0) {
		favorite_key(key, slot);
		r->favorites[slot][0] = 0;
		state_set(key, NULL);
		ui_toast("Station removed from favorites");
	} else {
		for (slot = 0; slot < RADIO_MAX_STATIONS && r->favorites[slot][0]; slot++)
			;
		if (slot == RADIO_MAX_STATIONS) {
			ui_toast("Radio favorites are full");
			return;
		}
		favorite_key(key, slot);
		favorite_id(url, r->favorites[slot]);
		state_set(key, r->favorites[slot]);
		ui_toast("Station added to favorites");
	}
	if (r->selected == FILTER_FAVORITES)
		filter_rows(r);
	else
		vlist_refresh(r->list);
}

static const struct vlist_ops ops = { .count = count, .row = row, .click = play, .hold = favorite };

static void stop(lv_event_t *e)
{
	(void)e;
	if (mpdc_stop_radio())
		mpdc_refresh();
}

static void picked(int idx, void *ctx)
{
	struct radio_screen *r = ctx;

	if (r->filter_generation != r->generation || idx < 0 || idx >= r->n_categories + FILTER_CATEGORY_START)
		return;
	r->selected = idx;
	filter_rows(r);
	vlist_scroll_to(r->list, 0, false);
}

static void pick_filter(lv_event_t *e)
{
	struct radio_screen *r = lv_event_get_user_data(e);
	const char *items[RADIO_MAX_STATIONS + FILTER_CATEGORY_START];
	int n = r->n_categories + FILTER_CATEGORY_START;

	for (int i = 0; i < n; i++)
		items[i] = filter_name(r, i);
	r->filter_generation = r->generation;
	ui_pick(tr("Filter radio stations"), items, n, r->selected, picked, r);
}

static lv_obj_t *center_label(lv_obj_t *scr, const lv_font_t *font, const char *text, int width, int y)
{
	lv_obj_t *label = ui_label(scr, font, text);

	lv_obj_set_width(label, width);
	lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_align(label, LV_ALIGN_TOP_MID, 0, y);
	return label;
}

static void destroy(lv_event_t *e)
{
	free(lv_event_get_user_data(e));
}

static lv_obj_t *create(void *arg)
{
	struct radio_screen *r = calloc(1, sizeof(*r));
	lv_obj_t *scr;

	(void)arg;
	if (!r) {
		ui_toast("Out of memory");
		return NULL;
	}
	scr = ui_screen(tr("Pocket Radio"), NULL);
	lv_obj_set_user_data(scr, r);
	r->wifi = center_label(scr, app.font.s, "", 176, CONTENT_Y);
	lv_obj_set_style_bg_opa(r->wifi, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(r->wifi, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_pad_ver(r->wifi, 3, 0);
	r->station = center_label(scr, app.font.m, "", 260, 90);
	r->track = center_label(scr, app.font.s, "", 270, 116);
	lv_label_set_long_mode(r->station, LV_LABEL_LONG_MODE_DOTS);
	lv_label_set_long_mode(r->track, ui_marquee_mode(true));
	lv_obj_set_style_text_color(r->station, ui_color_text(), 0);
	lv_obj_set_style_text_color(r->track, ui_color_muted(), 0);

	r->filter = ui_text_button(scr, "All stations", pick_filter, r);
	lv_obj_set_size(r->filter, 166, 44);
	lv_obj_set_pos(r->filter, 53, 139);
	lv_obj_t *filter_label = lv_obj_get_child(r->filter, 0);
	lv_obj_set_width(filter_label, 148);
	lv_obj_set_style_text_align(filter_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(filter_label, LV_LABEL_LONG_MODE_DOTS);
	r->stop = ui_text_button(scr, "Stop", stop, r);
	lv_obj_set_size(r->stop, 82, 44);
	lv_obj_set_pos(r->stop, 225, 139);

	r->list = vlist_create(scr, &ops, r);
	lv_obj_set_size(r->list, SCR_W, 128);
	lv_obj_set_pos(r->list, 0, 187);
	r->hint = center_label(scr, app.font.s, "", 268, 205);
	lv_label_set_text_fmt(r->hint, "%s\n/media/sd/.discfw/radio/\n\n#EXTINF:-1,%s\nhttps://radio.example.org/live",
			      tr("Save a station playlist (.m3u, .m3u8 or .pls) in"), tr("Example FM"));
	lv_obj_set_style_text_color(r->hint, ui_color_muted(), 0);
	lv_obj_t *tip = center_label(scr, app.font.s, tr("Hold a station to toggle favorite"), 210, 316);
	lv_obj_set_style_text_color(tip, ui_color_muted(), 0);

	for (int i = 0; i < RADIO_MAX_STATIONS; i++) {
		char key[32];

		favorite_key(key, i);
		const char *value = state_get(key);
		if (value && strlen(value) == 16)
			memcpy(r->favorites[i], value, 17);
	}
	reload(r);
	update(0, r);
	app_listen(scr, EV_MOUNT | EV_SYS | EV_STATUS, update, r);
	lv_obj_add_event_cb(scr, destroy, LV_EVENT_DELETE, r);
	return scr;
}

static void shown(lv_obj_t *scr)
{
	update(0, lv_obj_get_user_data(scr));
}

const struct screen_ops scr_radio = { .name = "radio", .create = create, .shown = shown };
