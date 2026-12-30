#include "md.h"
#include "ui.h"
#include "lang.h"

#include <disc/paths.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct credit {
	char *title, *sub, *details;
};

struct credits {
	lv_obj_t *scr, *list;
	struct credit *v;
	int n;
};

static const char *file_of(const char *which)
{
	return disc_share_path(!strcmp(which, "blobs") ? "blobs.tsv" : "packages.tsv");
}

static char *field(char **s)
{
	char *f = *s, *tab;

	if (!f)
		return strdup("");
	tab = strchr(f, '\t');
	*s = tab ? tab + 1 : NULL;
	if (tab)
		*tab = 0;
	return strdup(f);
}

static void unescape(char *s)
{
	char *w = s;

	for (; *s; s++)
		if (s[0] == '\\' && s[1] == 'n') {
			*w++ = '\n';
			s++;
		} else {
			*w++ = *s;
		}
	*w = 0;
}

static void load(struct credits *c, const char *path)
{
	FILE *f = fopen(path, "r");
	char *line = NULL;
	size_t cap = 0;
	ssize_t len;

	while (f && (len = getline(&line, &cap, f)) > 0) {
		char *s = line;
		struct credit *e;

		line[strcspn(line, "\r\n")] = 0;
		if (!line[0] || line[0] == '#')
			continue;
		c->v = realloc(c->v, (c->n + 1) * sizeof(*c->v));
		e = &c->v[c->n++];
		e->title = field(&s);
		e->sub = field(&s);
		e->details = field(&s);
		unescape(e->details);
	}
	free(line);
	if (f)
		fclose(f);
}

static void unload(struct credits *c)
{
	for (int i = 0; i < c->n; i++) {
		free(c->v[i].title);
		free(c->v[i].sub);
		free(c->v[i].details);
	}
	free(c->v);
}

int about_entries(const char *which)
{
	struct credits c = { 0 };

	load(&c, file_of(which));
	unload(&c);
	return c.n;
}

static int count(void *ctx)
{
	return ((struct credits *)ctx)->n;
}

static void row(void *ctx, int idx, struct vrow *r)
{
	struct credit *e = &((struct credits *)ctx)->v[idx];

	snprintf(r->text, sizeof(r->text), "%s", e->title);
	snprintf(r->sub, sizeof(r->sub), "%s", e->sub);
	if (e->details[0])
		r->icon = LV_SYMBOL_RIGHT;
}

static void click(void *ctx, int idx)
{
	struct credit *e = &((struct credits *)ctx)->v[idx];

	if (e->details[0])
		ui_info(e->title, e->details);
}

static const struct vlist_ops ops = { .count = count, .row = row, .click = click };

static void on_delete(lv_event_t *e)
{
	struct credits *c = lv_event_get_user_data(e);

	unload(c);
	free(c);
}

static lv_obj_t *create(void *arg)
{
	struct credits *c = calloc(1, sizeof(*c));
	const char *which = arg;

	load(c, file_of(which));
	c->scr = ui_screen(tr(!strcmp(which, "blobs") ? "Stock firmware" : "Open source"), NULL);
	c->list = vlist_create(c->scr, &ops, c);
	lv_obj_set_size(c->list, SCR_W, SCR_H - CONTENT_Y);
	lv_obj_set_pos(c->list, 0, CONTENT_Y);
	vlist_set_empty(c->list, "List not found");
	vlist_reload(c->list);
	lv_obj_add_event_cb(c->scr, on_delete, LV_EVENT_DELETE, c);
	return c->scr;
}

const struct screen_ops scr_credits = { .name = "credits", .create = create };

static lv_obj_t *wrapped(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *text)
{
	lv_obj_t *l = ui_label(parent, font, text);

	lv_obj_set_width(l, LV_PCT(100));
	lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_color(l, color, 0);
	return l;
}

static void bullet(lv_obj_t *box, const char *text)
{
	lv_obj_t *row = lv_obj_create(box);

	lv_obj_remove_style_all(row);
	lv_obj_set_clickable(row, false);
	lv_obj_set_scrollable(row, false);
	lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_style_pad_column(row, 6, 0);
	ui_label(row, app.font.s, "•");
	lv_obj_set_flex_grow(wrapped(row, app.font.s, ui_color_text(), text), 1);
}

static void style_glass_card(lv_obj_t *o, int radius)
{
	bool dark = ui_theme_is_dark();

	lv_obj_set_style_bg_color(o, dark ? ui_color_sky_frame() : ui_color_surface(), 0);
	lv_obj_set_style_bg_opa(o, dark ? 34 : LV_OPA_70, 0);
	lv_obj_set_style_radius(o, radius, 0);
	lv_obj_set_style_border_width(o, 1, 0);
	lv_obj_set_style_border_color(o, dark ? ui_color_sky_frame() : ui_color_border(), 0);
	lv_obj_set_style_border_opa(o, dark ? LV_OPA_20 : LV_OPA_50, 0);
	lv_obj_set_style_shadow_width(o, 0, 0);
}

static lv_obj_t *changelog_create(void *arg)
{
	bool offered = arg && !strcmp(arg, "update");
	bool sky = ui_theme_is_opensky();
	lv_obj_t *scr = ui_screen(tr(offered ? "What's new" : "Changelog"), NULL), *box, *l;
	FILE *f = fopen(offered ? disc_run_path("ota.changelog.md") : disc_share_path("CHANGELOG.md"), "r");
	struct md_block *v = NULL;
	int n = 0;

	if (sky) {
		box = lv_obj_create(scr);
		lv_obj_remove_style_all(box);
		lv_obj_set_size(box, 252, 240);
		lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 64);
		style_glass_card(box, 22);
		lv_obj_set_style_pad_hor(box, 14, 0);
		lv_obj_set_style_pad_ver(box, 12, 0);
		lv_obj_set_scroll_dir(box, LV_DIR_VER);
		lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
	} else {
		box = ui_text_box(scr);
	}
	if (f) {
		n = md_read(f, &v);
		fclose(f);
	}
	lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(box, 6, 0);
	for (int i = 0; i < n; i++)
		switch (v[i].kind) {
		case MD_HEADING:
			if (v[i].level <= 2) {
				l = wrapped(box, sky ? app.font.m : app.font.l, ui_color_text(), v[i].text);
				lv_obj_set_style_pad_top(l, i ? (sky ? 12 : 18) : 0, 0);
			} else {
				lv_obj_set_style_pad_top(wrapped(box, app.font.s, app.accent, v[i].text), 4, 0);
			}
			break;
		case MD_ITEM:
			bullet(box, v[i].text);
			break;
		case MD_PARA:
			wrapped(box, app.font.s, ui_color_text(), v[i].text);
			break;
		}
	if (!n)
		wrapped(box, app.font.s, ui_color_or(0x8a8a8a, ui_color_muted()), tr("Changelog not found"));
	md_free(v, n);
	return scr;
}

const struct screen_ops scr_changelog = { .name = "changelog", .create = changelog_create };

void about_qr(void)
{
	lv_obj_t *root = ui_modal(NULL, NULL), *qr, *l;

	if (ui_theme_is_opensky()) {
		lv_obj_t *card = lv_obj_create(root), *pill = lv_obj_create(root);

		lv_obj_remove_style_all(card);
		lv_obj_set_size(card, 198, 198);
		lv_obj_align(card, LV_ALIGN_CENTER, 0, -22);
		lv_obj_set_style_radius(card, 20, 0);
		lv_obj_set_style_bg_color(card, lv_color_white(), 0);
		lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
		lv_obj_set_style_border_width(card, 1, 0);
		lv_obj_set_style_border_color(card, ui_theme_is_dark() ? ui_color_sky_frame() : ui_color_border(), 0);
		lv_obj_set_style_border_opa(card, ui_theme_is_dark() ? LV_OPA_30 : LV_OPA_50, 0);
		lv_obj_set_scrollable(card, false);
		lv_obj_set_clickable(card, false);

		qr = lv_qrcode_create(card);
		lv_qrcode_set_size(qr, 168);
		lv_qrcode_set_dark_color(qr, lv_color_black());
		lv_qrcode_set_light_color(qr, lv_color_white());
		lv_qrcode_set_quiet_zone(qr, true);
		lv_qrcode_update(qr, "https://" DISCFW_REPO, strlen("https://" DISCFW_REPO));
		lv_obj_center(qr);

		lv_obj_remove_style_all(pill);
		lv_obj_set_size(pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
		style_glass_card(pill, LV_RADIUS_CIRCLE);
		lv_obj_set_style_pad_hor(pill, 14, 0);
		lv_obj_set_style_pad_ver(pill, 6, 0);
		lv_obj_align(pill, LV_ALIGN_CENTER, 0, 102);
		lv_obj_set_clickable(pill, false);
		l = ui_label(pill, app.font.s, DISCFW_REPO);
		lv_obj_set_style_text_color(l, ui_color_text(), 0);
		return;
	}
	qr = lv_qrcode_create(root);
	lv_qrcode_set_size(qr, 180);
	lv_qrcode_set_dark_color(qr, lv_color_black());
	lv_qrcode_set_light_color(qr, lv_color_white());
	lv_qrcode_set_quiet_zone(qr, true);
	lv_qrcode_update(qr, "https://" DISCFW_REPO, strlen("https://" DISCFW_REPO));
	lv_obj_align(qr, LV_ALIGN_CENTER, 0, -18);
	l = ui_label(root, app.font.s, DISCFW_REPO);
	lv_obj_align(l, LV_ALIGN_CENTER, 0, 96);
}
