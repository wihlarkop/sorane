/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "scr_booklet.h"
#include "booklet.h"
#include "lang.h"
#include "mpdc.h"

#include <disc/text.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct booklet_view {
	lv_obj_t *scr, *title_lbl, *toolbar;
	lv_obj_t *file_btn, *file_lbl;
	lv_obj_t *font_btn, *font_lbl;
	lv_obj_t *night_btn, *night_lbl;
	lv_obj_t *card;
	struct booklet_list list;
	int cur_idx;
	int font_tier;
	bool night_dim;
	char cur_uri[1024];
};

struct booklet_palette {
	lv_color_t bg, fg, muted, border, meta_bg;
};

static void get_palette(bool night_dim, struct booklet_palette *p)
{
	if (ui_theme_is_opensky()) {
		if (!ui_sky_is_dark()) {
			if (!night_dim) {
				p->bg = lv_color_hex(0xfbf6ea);
				p->fg = lv_color_hex(0x241f1a);
				p->muted = lv_color_hex(0x6e6559);
				p->border = lv_color_hex(0xe2d8c5);
				p->meta_bg = lv_color_hex(0xf2ead9);
			} else {
				p->bg = lv_color_hex(0x141821);
				p->fg = lv_color_hex(0xd2cabd);
				p->muted = lv_color_hex(0x848c9c);
				p->border = lv_color_hex(0x262e3d);
				p->meta_bg = lv_color_hex(0x1b212d);
			}
		} else {
			if (!night_dim) {
				p->bg = lv_color_hex(0x161c26);
				p->fg = lv_color_hex(0xe8e4dc);
				p->muted = lv_color_hex(0x8e98a8);
				p->border = lv_color_hex(0x283242);
				p->meta_bg = lv_color_hex(0x1d2532);
			} else {
				p->bg = lv_color_hex(0x0d1016);
				p->fg = lv_color_hex(0xb3aba0);
				p->muted = lv_color_hex(0x6f7785);
				p->border = lv_color_hex(0x1c222d);
				p->meta_bg = lv_color_hex(0x131720);
			}
		}
		return;
	}
	if (!night_dim) {
		p->bg = lv_color_hex(0x161616);
		p->fg = lv_color_hex(0xeaeaea);
		p->muted = lv_color_hex(0x8a8a8a);
		p->border = lv_color_hex(0x2c2c2c);
		p->meta_bg = lv_color_hex(0x1f1f1f);
	} else {
		p->bg = lv_color_hex(0x0b0b0b);
		p->fg = lv_color_hex(0xa8a298);
		p->muted = lv_color_hex(0x666666);
		p->border = lv_color_hex(0x1d1d1d);
		p->meta_bg = lv_color_hex(0x121212);
	}
}

static const lv_font_t *body_font_for(int tier)
{
	switch (tier) {
	case 1:
		return app.font.m;
	case 2:
		return app.font.l;
	default:
		return app.font.s;
	}
}

static const lv_font_t *heading_font_for(int tier)
{
	return tier >= 1 ? app.font.l : app.font.m;
}

static lv_obj_t *wrapped_lbl(lv_obj_t *parent, const lv_font_t *font,
			     lv_color_t color, const char *text)
{
	lv_obj_t *l = ui_label(parent, font, text);

	lv_obj_set_width(l, LV_PCT(100));
	lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_color(l, color, 0);
	return l;
}

static void add_bullet(lv_obj_t *parent, const lv_font_t *font,
		       lv_color_t color, const char *text)
{
	lv_obj_t *row = lv_obj_create(parent), *dot, *lbl;

	lv_obj_remove_style_all(row);
	lv_obj_set_clickable(row, false);
	lv_obj_set_scrollable(row, false);
	lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_style_pad_column(row, 6, 0);
	dot = ui_label(row, font, "•");
	lv_obj_set_style_text_color(dot, color, 0);
	lbl = wrapped_lbl(row, font, color, text);
	lv_obj_set_flex_grow(lbl, 1);
}

static void format_specs(char *buf, size_t len)
{
	const char *uri = app.mpd.cur.uri;
	const char *dot = uri[0] ? strrchr(uri, '.') : NULL;
	char ext[12] = "";
	size_t o = 0;

	buf[0] = '\0';
	if (dot && dot[1] && strlen(dot + 1) < sizeof(ext)) {
		for (int i = 0; dot[i + 1]; i++)
			ext[i] = (char)toupper((unsigned char)dot[i + 1]);
	}
	if (ext[0])
		o += (size_t)snprintf(buf + o, len - o, "%s", ext);
	if (app.mpd.rate > 0 && o < len) {
		o += (size_t)snprintf(buf + o, len - o, "%s%u.%u kHz",
				      o ? " · " : "",
				      app.mpd.rate / 1000,
				      (app.mpd.rate % 1000) / 100);
		if (app.mpd.bits == MPD_SAMPLE_FORMAT_FLOAT && o < len)
			o += (size_t)snprintf(buf + o, len - o, " / float");
		else if (app.mpd.bits > 0 && app.mpd.bits <= 32 && o < len)
			o += (size_t)snprintf(buf + o, len - o, " / %u bit", app.mpd.bits);
	}
	if (app.mpd.kbps > 0 && o < len)
		snprintf(buf + o, len - o, "%s%u kbps", o ? " · " : "", app.mpd.kbps);
}

static void build_meta_card(struct booklet_view *b, const struct booklet_palette *p)
{
	lv_obj_t *mc = lv_obj_create(b->card);
	const struct song *s = &app.mpd.cur;
	const char *heading;
	const char *artist;
	int year = s->date[0] ? year_of(s->date) : 0;
	char line2[320] = "", specs[96] = "";

	lv_obj_remove_style_all(mc);
	lv_obj_set_clickable(mc, false);
	lv_obj_set_scrollable(mc, false);
	lv_obj_set_size(mc, LV_PCT(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(mc, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_all(mc, 10, 0);
	lv_obj_set_style_pad_row(mc, 3, 0);
	lv_obj_set_style_radius(mc, 12, 0);
	lv_obj_set_style_bg_color(mc, p->meta_bg, 0);
	lv_obj_set_style_bg_opa(mc, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(mc, 1, 0);
	lv_obj_set_style_border_color(mc, p->border, 0);

	if (s->album[0])
		heading = s->album;
	else if (s->title[0])
		heading = s->title;
	else
		heading = tr("No track playing");
	wrapped_lbl(mc, app.font.m, p->fg, heading);

	artist = s->albumartist[0] ? s->albumartist : s->artist;
	if (artist[0] && year > 0)
		snprintf(line2, sizeof(line2), "%s · %d", artist, year);
	else if (artist[0])
		snprintf(line2, sizeof(line2), "%s", artist);
	else if (year > 0)
		snprintf(line2, sizeof(line2), "%d", year);
	if (line2[0])
		wrapped_lbl(mc, app.font.s, p->muted, line2);

	if (s->uri[0]) {
		format_specs(specs, sizeof(specs));
		if (specs[0])
			wrapped_lbl(mc, app.font.s, p->muted, specs);
	}
}

static void style_pill(lv_obj_t *btn, lv_obj_t *lbl, bool active,
		       const struct booklet_palette *p)
{
	lv_color_t bg = active ? app.accent : p->meta_bg;
	lv_color_t fg = active ? ui_color_on_accent() : p->fg;

	lv_obj_set_style_bg_color(btn, bg, 0);
	lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(btn, active ? 0 : 1, 0);
	lv_obj_set_style_border_color(btn, p->border, 0);
	lv_obj_set_style_text_color(lbl, fg, 0);
}

static void update_toolbar(struct booklet_view *b, const struct booklet_palette *p)
{
	static const char *const tiers[] = { "S", "M", "L" };

	if (b->list.count > 1) {
		lv_label_set_text_fmt(b->file_lbl, "%d/%d · %s",
				      b->cur_idx + 1, b->list.count,
				      b->list.entries[b->cur_idx].name);
	} else if (b->list.count == 1) {
		lv_label_set_text(b->file_lbl, b->list.entries[0].name);
	} else {
		lv_label_set_text(b->file_lbl, tr("No notes"));
	}
	lv_obj_set_clickable(b->file_btn, b->list.count > 1);
	style_pill(b->file_btn, b->file_lbl, false, p);
	if (b->list.count == 0)
		lv_obj_set_style_text_color(b->file_lbl, p->muted, 0);

	lv_label_set_text_fmt(b->font_lbl, "Aa %s", tiers[b->font_tier % 3]);
	style_pill(b->font_btn, b->font_lbl, false, p);

	lv_label_set_text(b->night_lbl, tr("Dim"));
	style_pill(b->night_btn, b->night_lbl, b->night_dim, p);
}

static void render_content(struct booklet_view *b, bool reset_scroll)
{
	struct booklet_palette p;
	const lv_font_t *bf = body_font_for(b->font_tier);
	const lv_font_t *hf = heading_font_for(b->font_tier);

	get_palette(b->night_dim, &p);
	lv_obj_set_style_bg_color(b->card, p.bg, 0);
	lv_obj_set_style_bg_opa(b->card, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(b->card, 1, 0);
	lv_obj_set_style_border_color(b->card, p.border, 0);
	update_toolbar(b, &p);

	lv_obj_clean(b->card);
	build_meta_card(b, &p);

	if (b->list.count == 0) {
		lv_obj_t *empty = wrapped_lbl(b->card, app.font.m, p.fg,
					      tr("No booklet or liner notes found"));
		lv_obj_set_style_pad_top(empty, 8, 0);
		wrapped_lbl(b->card, app.font.s, p.muted,
			    tr("Place INFO.txt, booklet.txt, or notes.md in the album folder"));
	} else {
		const struct booklet_entry *ent = &b->list.entries[b->cur_idx];
		const char *hint = app.mpd.cur.album[0] ? app.mpd.cur.album : app.mpd.cur.artist;
		struct booklet_doc doc;

		if (!booklet_load(ent, hint, &doc) || doc.n_blocks == 0) {
			booklet_doc_free(&doc);
			wrapped_lbl(b->card, bf, p.muted, tr("Could not read booklet file"));
		} else {
			for (int i = 0; i < doc.n_blocks; i++) {
				const struct booklet_block *blk = &doc.blocks[i];

				switch (blk->kind) {
				case BOOKLET_HEADING: {
					lv_color_t hc = blk->level <= 2 ? p.fg : app.accent;
					lv_obj_t *hl = wrapped_lbl(b->card,
								   blk->level <= 2 ? hf : bf,
								   hc, blk->text);
					lv_obj_set_style_pad_top(hl, i ? 6 : 2, 0);
					break;
				}
				case BOOKLET_ITEM:
					add_bullet(b->card, bf, p.fg, blk->text);
					break;
				case BOOKLET_RULE: {
					lv_obj_t *hr = lv_obj_create(b->card);
					lv_obj_remove_style_all(hr);
					lv_obj_set_clickable(hr, false);
					lv_obj_set_size(hr, LV_PCT(100), 1);
					lv_obj_set_style_bg_color(hr, p.border, 0);
					lv_obj_set_style_bg_opa(hr, LV_OPA_COVER, 0);
					break;
				}
				case BOOKLET_PARA:
				default:
					wrapped_lbl(b->card, bf, p.fg, blk->text);
					break;
				}
			}
			if (doc.truncated) {
				lv_obj_t *tr_lbl = wrapped_lbl(b->card, app.font.s, p.muted,
							       tr("Showing first 64 KB"));
				lv_obj_set_style_pad_top(tr_lbl, 6, 0);
			}
			booklet_doc_free(&doc);
		}
	}

	if (reset_scroll)
		lv_obj_scroll_to_y(b->card, 0, LV_ANIM_OFF);
}

static void rescan_track(struct booklet_view *b)
{
	char *path = NULL;

	snprintf(b->cur_uri, sizeof(b->cur_uri), "%s", app.mpd.cur.uri);
	memset(&b->list, 0, sizeof(b->list));
	b->cur_idx = 0;
	if (app.mpd.cur.uri[0])
		path = mpdc_path_for_uri(app.mpd.cur.uri);
	if (path) {
		booklet_scan(path, &b->list);
		free(path);
	}
}

static void on_file_click(lv_event_t *e)
{
	struct booklet_view *b = lv_event_get_user_data(e);

	if (b->list.count <= 1)
		return;
	b->cur_idx = (b->cur_idx + 1) % b->list.count;
	render_content(b, true);
}

static void on_font_click(lv_event_t *e)
{
	struct booklet_view *b = lv_event_get_user_data(e);

	b->font_tier = (b->font_tier + 1) % 3;
	state_set_int("booklet.font", b->font_tier);
	render_content(b, false);
}

static void on_night_click(lv_event_t *e)
{
	struct booklet_view *b = lv_event_get_user_data(e);

	b->night_dim = !b->night_dim;
	state_set_int("booklet.night", b->night_dim ? 1 : 0);
	render_content(b, false);
}

static void on_song_event(uint32_t evs, void *ctx)
{
	struct booklet_view *b = ctx;

	(void)evs;
	if (strcmp(b->cur_uri, app.mpd.cur.uri) != 0) {
		rescan_track(b);
		render_content(b, true);
	}
}

static void on_delete(lv_event_t *e)
{
	struct booklet_view *b = lv_event_get_user_data(e);

	free(b);
}

static lv_obj_t *make_pill_btn(lv_obj_t *parent, int width, lv_event_cb_t cb,
			       void *ud, lv_obj_t **lbl_out)
{
	lv_obj_t *btn = lv_button_create(parent), *lbl = lv_label_create(btn);

	lv_obj_remove_style_all(btn);
	lv_obj_set_size(btn, width, 26);
	lv_obj_set_style_radius(btn, 13, 0);
	lv_obj_set_style_pad_hor(btn, 4, 0);
	lv_obj_set_style_shadow_width(btn, 0, 0);
	lv_obj_set_style_text_font(lbl, app.font.s, 0);
	lv_label_set_long_mode(lbl, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_set_width(lbl, LV_PCT(100));
	lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_center(lbl);
	lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, ud);
	*lbl_out = lbl;
	return btn;
}

static lv_obj_t *create(void *arg)
{
	struct booklet_view *b = calloc(1, sizeof(*b));

	(void)arg;
	b->font_tier = state_get_int("booklet.font", 0);
	if (b->font_tier < 0 || b->font_tier > 2)
		b->font_tier = 0;
	b->night_dim = state_get_int("booklet.night", 0) != 0;

	b->scr = ui_screen(tr("Booklet"), &b->title_lbl);
	lv_obj_set_user_data(b->scr, b);
	lv_obj_add_event_cb(b->scr, on_delete, LV_EVENT_DELETE, b);

	b->toolbar = lv_obj_create(b->scr);
	lv_obj_remove_style_all(b->toolbar);
	lv_obj_set_clickable(b->toolbar, false);
	lv_obj_set_scrollable(b->toolbar, false);
	lv_obj_set_size(b->toolbar, 248, 28);
	lv_obj_align(b->toolbar, LV_ALIGN_TOP_MID, 0, 58);
	lv_obj_set_flex_flow(b->toolbar, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(b->toolbar, LV_FLEX_ALIGN_CENTER,
			      LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(b->toolbar, 6, 0);

	b->file_btn = make_pill_btn(b->toolbar, 110, on_file_click, b, &b->file_lbl);
	lv_obj_set_flex_grow(b->file_btn, 1);
	b->font_btn = make_pill_btn(b->toolbar, 64, on_font_click, b, &b->font_lbl);
	b->night_btn = make_pill_btn(b->toolbar, 58, on_night_click, b, &b->night_lbl);

	b->card = lv_obj_create(b->scr);
	lv_obj_remove_style_all(b->card);
	lv_obj_set_size(b->card, 248, 218);
	lv_obj_align(b->card, LV_ALIGN_TOP_MID, 0, 90);
	lv_obj_set_style_radius(b->card, 20, 0);
	lv_obj_set_style_pad_hor(b->card, 14, 0);
	lv_obj_set_style_pad_top(b->card, 12, 0);
	lv_obj_set_style_pad_bottom(b->card, 20, 0);
	lv_obj_set_style_pad_row(b->card, 8, 0);
	lv_obj_set_flex_flow(b->card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_scroll_dir(b->card, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(b->card, LV_SCROLLBAR_MODE_OFF);

	rescan_track(b);
	render_content(b, true);
	app_listen(b->scr, EV_SONG, on_song_event, b);
	return b->scr;
}

static void shown(lv_obj_t *scr)
{
	struct booklet_view *b = lv_obj_get_user_data(scr);

	if (b && strcmp(b->cur_uri, app.mpd.cur.uri) != 0) {
		rescan_track(b);
		render_content(b, true);
	}
}

static const char *describe(lv_obj_t *scr, int *depth)
{
	struct booklet_view *b = lv_obj_get_user_data(scr);

	*depth = 1;
	if (b && b->list.count > 0)
		return b->list.entries[b->cur_idx].name;
	return "";
}

const struct screen_ops scr_booklet = {
	.name = "booklet",
	.create = create,
	.shown = shown,
	.describe = describe,
};
