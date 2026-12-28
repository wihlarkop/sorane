#include "ui.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define BEAM_MAX 32
#define BEAM_LINE 512

struct speaker {
	char name[128], model[96], addr[64];
	unsigned port;
};

struct beam {
	lv_obj_t *scr, *list, *status;
	struct speaker dev[BEAM_MAX];
	int n, fd, in, pid;
	bool playing;
	char line[BEAM_LINE];
	size_t used;
};

static struct beam *active;

static void reap(struct beam *b)
{
	if (b->fd >= 0) {
		loop_unwatch(b->fd);
		close(b->fd);
		b->fd = -1;
	}
	if (b->in >= 0) {
		close(b->in);
		b->in = -1;
	}
	if (b->pid > 0) {
		kill(b->pid, SIGTERM);
		while (waitpid(b->pid, NULL, 0) < 0 && errno == EINTR) {}
		b->pid = -1;
	}
}

static int count(void *ctx)
{
	return ((struct beam *)ctx)->n ? ((struct beam *)ctx)->n : 1;
}

static void row(void *ctx, int idx, struct vrow *r)
{
	struct beam *b = ctx;
	if (!b->n) {
		r->header = true;
		snprintf(r->text, sizeof(r->text), "%s", b->playing ? "No speakers found" : "Looking for speakers…");
		return;
	}
	r->icon = LV_SYMBOL_AUDIO;
	snprintf(r->text, sizeof(r->text), "%s", b->dev[idx].name);
	snprintf(r->sub, sizeof(r->sub), "%s", b->dev[idx].model);
}

static void show_status(struct beam *b, const char *s)
{
	lv_label_set_text(b->status, s);
}

static void event_line(struct beam *b, char *s)
{
	char *a = strchr(s, '\t');
	if (!a)
		return;
	*a++ = 0;
	if (!strcmp(s, "state"))
		show_status(b, a);
	else if (!strcmp(s, "end")) {
		show_status(b, strstr(a, "lost") ? "Lost" : "Failed");
		reap(b);
	}
}

static void read_cb(int fd, short events, void *ctx)
{
	struct beam *b = ctx;
	char buf[256];
	ssize_t n;
	if (events & (POLLERR | POLLHUP | POLLNVAL)) {
		show_status(b, b->playing ? "Lost" : "No speakers found");
		reap(b);
		return;
	}
	while ((n = read(fd, buf, sizeof(buf))) > 0)
		for (ssize_t i = 0; i < n; i++) {
			if (buf[i] == '\n') {
				b->line[b->used] = 0;
				if (!b->playing && !strncmp(b->line, "dev\t", 4) && b->n < BEAM_MAX) {
					char *p = b->line + 4, *q = strchr(p, '\t');
					if (!q) continue;
					*q++ = 0; snprintf(b->dev[b->n].name, sizeof(b->dev[b->n].name), "%s", p);
					p = q; q = strchr(p, '\t'); if (!q) continue; *q++ = 0;
					snprintf(b->dev[b->n].model, sizeof(b->dev[b->n].model), "%s", p);
					p = q; q = strchr(p, '\t'); if (!q) continue; *q++ = 0;
					snprintf(b->dev[b->n].addr, sizeof(b->dev[b->n].addr), "%s", p);
					b->dev[b->n++].port = (unsigned)strtoul(q, NULL, 10);
					vlist_reload(b->list);
				} else if (b->playing) event_line(b, b->line);
				b->used = 0;
			} else if (b->used + 1 < sizeof(b->line)) b->line[b->used++] = buf[i];
		}
	if (n == 0) {
		show_status(b, b->playing ? "Lost" : b->n ? "Choose a speaker" : "No speakers found");
		reap(b);
	}
}

static void start(struct beam *b, const char *mode, struct speaker *d)
{
	int out[2], in[2];
	if (pipe(out) || (d && pipe(in))) return;
	b->pid = fork();
	if (b->pid == 0) {
		dup2(out[1], STDOUT_FILENO); close(out[0]); close(out[1]);
		if (d) { dup2(in[0], STDIN_FILENO); close(in[0]); close(in[1]);
			execlp("discbeam", "discbeam", "play", d->addr, (char[16]){0}, d->model, (char *)NULL); }
		else execlp("discbeam", "discbeam", "scan", (char *)NULL);
		_exit(127);
	}
	close(out[1]); b->fd = out[0];
	if (d) { close(in[0]); b->in = in[1]; b->playing = true; show_status(b, "Connecting"); }
	loop_watch(b->fd, POLLIN, read_cb, b);
}

static void command(lv_event_t *e)
{
	struct beam *b = lv_event_get_user_data(e);
	const char *s = (const char *)lv_event_get_param(e);
	if (b->in >= 0 && s) { (void)write(b->in, s, strlen(s)); (void)write(b->in, "\n", 1); }
	else if (!s) { reap(b); show_status(b, "Stopped"); }
}

static void click(void *ctx, int idx)
{
	struct beam *b = ctx;
	if (!b->n || idx < 0 || idx >= b->n) return;
	reap(b); b->playing = false; start(b, "play", &b->dev[idx]);
}

static const struct vlist_ops ops = { .count = count, .row = row, .click = click };

static void deleted(lv_event_t *e)
{
	struct beam *b = lv_event_get_user_data(e);
	reap(b); if (active == b) active = NULL; free(b);
}

static lv_obj_t *create(void *arg)
{
	(void)arg;
	struct beam *b = calloc(1, sizeof(*b));
	b->fd = b->in = b->pid = -1; b->scr = ui_screen("Beam", NULL); active = b;
	b->status = ui_label(b->scr, &lv_font_montserrat_16, "Looking for speakers…");
	lv_obj_align(b->status, LV_ALIGN_TOP_MID, 0, CONTENT_Y);
	b->list = vlist_create(b->scr, &ops, b); lv_obj_set_size(b->list, SCR_W, 190); lv_obj_set_pos(b->list, 0, CONTENT_Y + 30);
	lv_obj_t *a = ui_text_button(b->scr, "Play / Pause", command, b); lv_obj_set_pos(a, 8, SCR_H - 82);
	lv_obj_t *d = ui_text_button(b->scr, "Vol −", command, b); lv_obj_set_pos(d, 126, SCR_H - 82);
	lv_obj_t *u = ui_text_button(b->scr, "Vol +", command, b); lv_obj_set_pos(u, 222, SCR_H - 82);
	lv_obj_t *x = ui_text_button(b->scr, "Stop beaming", command, b); lv_obj_set_pos(x, 80, SCR_H - 42);
	l_obj_set_user_data(a, (void *)"toggle"); lv_obj_set_user_data(d, (void *)"vol-\n"); lv_obj_set_user_data(u, (void *)"vol+\n"); lv_obj_set_user_data(x, NULL);
	lv_obj_add_event_cb(a, command, LV_EVENT_CLICKED, b); lv_obj_add_event_cb(d, command, LV_EVENT_CLICKED, b); lv_obj_add_event_cb(u, command, LV_EVENT_CLICKED, b); lv_obj_add_event_cb(x, command, LV_EVENT_CLICKED, b);
	lv_obj_add_event_cb(b->scr, deleted, LV_EVENT_DELETE, b); start(b, "scan", NULL); return b->scr;
}

const struct screen_ops scr_beam = { .name = "beam", .create = create };
