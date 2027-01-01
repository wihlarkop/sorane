/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "gif_saver.h"
#include "cardio.h"
#include "lang.h"
#include "saver_gif.h"

#include <disc/paths.h>
#include <disc/settings.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define GIF_FOLDER "CustomCover"
#define GIF_NAME 256
#define GIF_FILES 128
#define GIF_ENTRIES 2048

struct gif_list {
	char names[GIF_FILES][GIF_NAME];
	int count;
	bool limited;
};

static const char *gif_error(enum saver_gif_result result)
{
	switch (result) {
	case GIF_TOO_LARGE: return "GIF exceeds 360 × 360 or 2 MB";
	case GIF_BAD: return "GIF is damaged or unsupported";
	case GIF_NO_MEMORY: return "Not enough memory to play GIF";
	default: return "GIF unavailable on SD card";
	}
}

static bool file_name(const char *name)
{
	size_t n = strlen(name);

	if (n <= 4 || n >= GIF_NAME || name[0] == '.' || strcasecmp(name + n - 4, ".gif"))
		return false;
	for (const unsigned char *p = (const unsigned char *)name; *p; p++)
		if (*p < 32 || *p == 127 || *p == '/' || *p == '\\')
			return false;
	/* The settings protocol skips spaces at the beginning of a value. */
	return name[0] != ' ';
}

static int folder_open(void)
{
	if (!card_present()) {
		errno = ENOENT;
		return -1;
	}
	int root = open(disc_music_root(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);

	if (root < 0)
		return -1;
	int dir = openat(root, GIF_FOLDER, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	int error = errno;

	close(root);
	errno = error;
	return dir;
}

static int name_compare(const void *a, const void *b)
{
	int order = strcasecmp(a, b);

	return order ? order : strcmp(a, b);
}

static const char *scan(struct gif_list *list)
{
	int fd = folder_open();
	unsigned entries = 0;
	int error = 0;
	DIR *dir;
	struct dirent *d;

	list->count = 0;
	list->limited = false;
	if (fd < 0)
		return errno == ENOENT ? "Put GIFs in\nCustomCover on SD card" : "Can't read CustomCover";
	dir = fdopendir(fd);
	if (!dir) {
		close(fd);
		return "Can't read CustomCover";
	}
	while (entries++ < GIF_ENTRIES) {
		struct stat st;

		errno = 0;
		d = readdir(dir);
		if (!d) {
			error = errno;
			break;
		}
		if (!file_name(d->d_name) || fstatat(fd, d->d_name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode))
			continue;
		if (list->count == GIF_FILES) {
			list->limited = true;
			break;
		}
		snprintf(list->names[list->count++], GIF_NAME, "%s", d->d_name);
	}
	list->limited |= entries > GIF_ENTRIES;
	closedir(dir);
	qsort(list->names, list->count, sizeof(list->names[0]), name_compare);
	if (error)
		return "Can't read CustomCover";
	return list->count ? NULL : "Put GIFs in\nCustomCover on SD card";
}

static enum saver_gif_result open_gif(const char *name, struct saver_gif **gif)
{
	if (!file_name(name))
		return GIF_MISSING;
	int dir = folder_open();
	struct stat st;

	if (dir < 0)
		return GIF_MISSING;
	int fd = -1;

	if (!fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode))
		fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
	close(dir);
	return saver_gif_open(fd, gif);
}

struct picker {
	lv_obj_t *list;
	struct gif_list files;
};

static int picker_count(void *ctx)
{
	struct gif_list *files = &((struct picker *)ctx)->files;

	return files->count + files->limited;
}

static void picker_row(void *ctx, int i, struct vrow *row)
{
	struct picker *p = ctx;

	if (i >= p->files.count) {
		snprintf(row->text, sizeof(row->text), "%s", tr("GIF list limit reached"));
		row->disabled = true;
		return;
	}
	snprintf(row->text, sizeof(row->text), "%s", p->files.names[i]);
	row->icon = LV_SYMBOL_IMAGE;
	row->active = !strcmp(p->files.names[i], set_get("saver.gif_file"));
}

static void picker_click(void *ctx, int i)
{
	struct picker *p = ctx;
	struct saver_gif *gif = NULL;
	unsigned delay;

	if (i >= p->files.count)
		return;
	enum saver_gif_result result = open_gif(p->files.names[i], &gif);

	if (result == GIF_OK)
		result = saver_gif_next(gif, &delay);
	saver_gif_close(gif);
	if (result != GIF_OK) {
		ui_toast(gif_error(result));
		return;
	}
	sysc_set("saver.gif_file", p->files.names[i]);
}

static const struct vlist_ops picker_ops = { .count = picker_count, .row = picker_row, .click = picker_click };

static void picker_event(uint32_t events, void *ctx)
{
	struct picker *p = ctx;

	if (events & EV_MOUNT) {
		const char *reason = scan(&p->files);

		vlist_set_empty(p->list, reason ? reason : "");
		vlist_reload(p->list);
	} else {
		vlist_refresh(p->list);
	}
}

static void picker_delete(lv_event_t *e)
{
	free(lv_event_get_user_data(e));
}

static lv_obj_t *picker_create(void *arg)
{
	(void)arg;
	lv_obj_t *scr = ui_screen(tr("Choose GIF"), NULL);
	struct picker *p = calloc(1, sizeof(*p));

	if (!p) {
		ui_toast(gif_error(GIF_NO_MEMORY));
		return scr;
	}
	p->list = vlist_create(scr, &picker_ops, p);
	lv_obj_set_size(p->list, SCR_W, SCR_H - CONTENT_Y);
	lv_obj_set_pos(p->list, 0, CONTENT_Y);
	picker_event(EV_MOUNT, p);
	app_listen(scr, EV_MOUNT | EV_SETTINGS, picker_event, p);
	lv_obj_add_event_cb(scr, picker_delete, LV_EVENT_DELETE, p);
	return scr;
}

const struct screen_ops scr_gif_picker = { .name = "gif_picker", .create = picker_create };

struct playback {
	lv_obj_t *image, *clock;
	lv_timer_t *timer;
	struct gif_list *files;
	struct saver_gif *gif;
	lv_image_dsc_t frame;
	uint16_t pixels[SCR_W * SCR_H];
	char selected[GIF_NAME];
	int index, failures;
	unsigned frames;
	bool fit;
};

static void playback_delete(lv_event_t *e)
{
	struct playback *p = lv_event_get_user_data(e);

	if (p->timer)
		lv_timer_delete(p->timer);
#if defined(LV_CACHE_DEF_SIZE) && LV_CACHE_DEF_SIZE > 0
	lv_image_cache_drop(&p->frame);
#endif
	saver_gif_close(p->gif);
	free(p->files);
	free(p);
}

static void refresh_clock(uint32_t events, void *ctx)
{
	struct playback *p = ctx;
	time_t now = time(NULL);
	struct tm tm;
	char text[24] = "--:--";

	(void)events;
	if (localtime_r(&now, &tm) && tm.tm_year >= 125)
		strftime(text, sizeof(text), set_get_bool("time.24h") ? "%H:%M" : "%I:%M %p", &tm);
	if (strcmp(lv_label_get_text(p->clock), text))
		lv_label_set_text(p->clock, text);
}

static void playback_event(uint32_t events, void *ctx)
{
	struct playback *p = ctx;

	if ((events & EV_MOUNT) || ((events & EV_SECOND) && !card_present())) {
		lv_obj_delete(p->image);
		ui_toast(gif_error(GIF_MISSING));
	} else if (p->clock) {
		refresh_clock(events, p);
	}
}

static void playback_tick(lv_timer_t *timer)
{
	struct playback *p = lv_timer_get_user_data(timer);
	unsigned delay;
	enum saver_gif_result result;

	if (!app.sys.screen_on || app.sys.shutting_down || !gif_saver_selected()) {
		lv_obj_delete(p->image);
		return;
	}
	if (!p->gif) {
		const char *name = p->files ? p->files->names[p->index] : p->selected;

		p->frames = 0;
		result = open_gif(name, &p->gif);
		if (result != GIF_OK)
			goto advance;
	}
	result = saver_gif_next(p->gif, &delay);
	if (result == GIF_OK) {
		p->frames++;
		saver_gif_render(p->gif, p->pixels, SCR_W, p->fit);
		lv_obj_set_hidden(p->image, false);
		lv_obj_invalidate(p->image);
		lv_timer_set_period(timer, delay);
		lv_timer_reset(timer);
		return;
	}
advance:
	saver_gif_close(p->gif);
	p->gif = NULL;
	if (result == GIF_END && !p->files && p->frames == 1) {
		lv_timer_pause(timer);
		return;
	}
	if (result != GIF_END && (!p->files || ++p->failures >= p->files->count)) {
		lv_obj_delete(p->image);
		ui_toast(gif_error(result));
		return;
	}
	if (result == GIF_END)
		p->failures = 0;
	else
		ui_toast(gif_error(result));
	if (p->files)
		p->index = (p->index + 1) % p->files->count;
	/* Yield before opening another file and present at most one frame per tick. */
	lv_timer_set_period(timer, 10);
	lv_timer_reset(timer);
}

bool gif_saver_selected(void)
{
	return !strcmp(set_get("saver.style"), "gif");
}

void gif_saver_start(lv_obj_t *parent)
{
	struct playback *p = calloc(1, sizeof(*p));
	const char *error = gif_error(GIF_NO_MEMORY);
	const char *chosen = set_get("saver.gif_file");

	if (!p)
		goto fail;
	if (set_get_bool("saver.gif_rotate")) {
		p->files = malloc(sizeof(*p->files));
		if (!p->files)
			goto fail;
		error = scan(p->files);
		if (!p->files->count)
			goto fail;
		for (int i = 0; i < p->files->count; i++)
			if (!strcmp(p->files->names[i], chosen))
				p->index = i;
	} else {
		enum saver_gif_result result = open_gif(chosen, &p->gif);

		if (result != GIF_OK) {
			error = gif_error(result);
			goto fail;
		}
		snprintf(p->selected, sizeof(p->selected), "%s", chosen);
	}
	p->fit = !strcmp(set_get("saver.gif_scale"), "fit");
	p->frame.header.magic = LV_IMAGE_HEADER_MAGIC;
	p->frame.header.cf = LV_COLOR_FORMAT_RGB565;
	p->frame.header.w = SCR_W;
	p->frame.header.h = SCR_H;
	p->frame.header.stride = SCR_W * sizeof(p->pixels[0]);
	p->frame.data_size = sizeof(p->pixels);
	p->frame.data = (const uint8_t *)p->pixels;
	p->image = lv_image_create(parent);
	lv_image_set_src(p->image, &p->frame);
	lv_obj_set_pos(p->image, 0, 0);
	lv_obj_set_clickable(p->image, false);
	lv_obj_set_scrollable(p->image, false);
	lv_obj_set_hidden(p->image, true);
	lv_obj_add_event_cb(p->image, playback_delete, LV_EVENT_DELETE, p);
	if (set_get_bool("saver.gif_clock")) {
		p->clock = ui_label(p->image, app.font.s, "");
		lv_obj_set_clickable(p->clock, false);
		lv_obj_set_style_text_color(p->clock, lv_color_white(), 0);
		lv_obj_set_style_bg_color(p->clock, lv_color_black(), 0);
		lv_obj_set_style_bg_opa(p->clock, LV_OPA_70, 0);
		lv_obj_set_style_radius(p->clock, 10, 0);
		lv_obj_set_style_pad_hor(p->clock, 8, 0);
		lv_obj_align(p->clock, LV_ALIGN_BOTTOM_MID, 0, -36);
		refresh_clock(0, p);
	}
	app_listen(p->image, EV_MOUNT | EV_SECOND, playback_event, p);
	p->timer = lv_timer_create(playback_tick, 10, p);
	if (!p->timer) {
		lv_obj_delete(p->image);
		ui_toast(gif_error(GIF_NO_MEMORY));
		return;
	}
	lv_timer_ready(p->timer);
	return;
fail:
	if (p) {
		saver_gif_close(p->gif);
		free(p->files);
		free(p);
	}
	ui_toast(error);
}
