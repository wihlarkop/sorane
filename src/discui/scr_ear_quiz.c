#include "scr_ear_quiz.h"

#include "ear_quiz.h"
#include "lang.h"
#include "ui.h"

#include <disc/kv.h>
#include <disc/paths.h>
#include <disc/settings.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum request { WAIT_NONE, WAIT_BEGIN, WAIT_PLAY, WAIT_CLEAR };
enum control { MODE_EQ, MODE_BALANCE, MODE_AB, LEVEL, START, PLAY_A, PLAY_B, ANSWER_0, NEXT = ANSWER_0 + 6, EXIT, NCONTROLS };

struct quiz_screen {
	struct ear_quiz q;
	struct ear_scores scores;
	lv_obj_t *buttons[NCONTROLS], *heading, *detail;
	lv_timer_t *timer;
	const char *notice;
	enum request pending;
	long request_id;
	int64_t due;
	int song, side, desired_side;
	unsigned guessed;
	bool session;
	char heading_text[96], detail_text[160];
};

static struct quiz_screen *visible;
static long sequence;
static const char *const modes[] = { "EQ Boost/Cut", "Stereo Balance", "Blind A/B" };
static const char *const levels[] = { "Easy", "Medium", "Hard" };
static const char *const eq_answers[] = { "+125 Hz", "+1 kHz", "+8 kHz", "-125 Hz", "-1 kHz", "-8 kHz" };
static const char *const balance_answers[] = { "Left", "Right" };
static const char *const ab_answers[] = { "A", "B" };

static bool playing(void)
{
	return app.mpd.connected && app.mpd.state == PS_PLAY && app.mpd.song_id >= 0;
}

static bool headphones(void)
{
	return app.sys.out == OUT_DAC && !set_get_bool("audio.spdif") && !strcmp(disc_boot_mode(), "player");
}

static const char *answer_label(enum ear_mode mode, unsigned answer)
{
	return mode == EAR_EQ ? eq_answers[answer] : mode == EAR_BALANCE ? balance_answers[answer] : ab_answers[answer];
}

static void button(struct quiz_screen *s, int control, const char *text, bool enabled, bool selected)
{
	lv_obj_t *obj = s->buttons[control];

	lv_obj_set_hidden(obj, !text);
	if (!text)
		return;
	lv_label_set_text_static(lv_obj_get_child(obj, 0), tr(text));
	if (enabled)
		lv_obj_remove_state(obj, LV_STATE_DISABLED);
	else
		lv_obj_add_state(obj, LV_STATE_DISABLED);
	lv_obj_set_style_border_width(obj, selected ? 2 : 0, 0);
	lv_obj_set_style_border_color(obj, ui_color_text(), 0);
}

static void render(struct quiz_screen *s)
{
	struct ear_quiz *q = &s->q;
	const char *heading = s->notice, *detail = NULL;
	bool busy = s->pending != WAIT_NONE;

	for (int i = 0; i < NCONTROLS; i++)
		lv_obj_set_hidden(s->buttons[i], true);
	button(s, EXIT, q->phase == EAR_SUMMARY ? "Done" : "Exit", true, false);
	switch (q->phase) {
	case EAR_SETUP:
		if (!playing())
			heading = "Play a track first";
		else if (!headphones())
			heading = "Use wired headphones";
		else if (!heading)
			heading = "Choose a quiz";
		for (int i = 0; i < EAR_MODES; i++)
			button(s, MODE_EQ + i, modes[i], true, i == (int)q->mode);
		button(s, LEVEL, q->mode == EAR_AB ? NULL : levels[q->level], true, false);
		button(s, START, "Start round", playing() && headphones() && app.sys.connected, false);
		break;
	case EAR_LISTEN: {
		unsigned n = q->mode == EAR_EQ ? 6 : 2;
		const char *prompt = q->mode == EAR_EQ ? "Which band was boosted or cut?" :
				     q->mode == EAR_BALANCE ? "Which way did B shift?" : "Which clip uses your EQ?";

		snprintf(s->heading_text, sizeof(s->heading_text), tr("Round %u/%u  ·  Streak %u"), q->round,
			 (unsigned)EAR_QUIZ_ROUNDS, q->streak);
		heading = s->heading_text;
		detail = busy ? "Switching audio…" : q->heard != 3 ? "Listen to A and B" : prompt;
		button(s, PLAY_A, "A", !busy, s->side == 0);
		button(s, PLAY_B, "B", !busy, s->side == 1);
		for (unsigned i = 0; i < n; i++) {
			lv_obj_t *obj = s->buttons[ANSWER_0 + i];

			lv_obj_set_x(obj, n == 2 ? 77 + 126 * (int)i : 48 + 90 * (int)(i % 3));
			button(s, ANSWER_0 + i, answer_label(q->mode, i), !busy && q->heard == 3, false);
		}
		break;
	}
	case EAR_FEEDBACK:
		heading = busy ? "Restoring audio…" : s->guessed == q->answer ? "Correct!" : "Incorrect";
		snprintf(s->detail_text, sizeof(s->detail_text), tr("Answer: %s  ·  Streak %u"),
			 tr(answer_label(q->mode, q->answer)), q->streak);
		detail = s->detail_text;
		button(s, NEXT, q->round == EAR_QUIZ_ROUNDS ? "See score" : "Next round", !busy, false);
		break;
	case EAR_SUMMARY:
		snprintf(s->heading_text, sizeof(s->heading_text), tr("Score %u/%u"), q->correct,
			 (unsigned)EAR_QUIZ_ROUNDS);
		snprintf(s->detail_text, sizeof(s->detail_text), tr("Personal best %u/%u  ·  Longest streak %u"),
			 s->scores.best[q->mode][q->level], (unsigned)EAR_QUIZ_ROUNDS, q->longest);
		heading = s->heading_text;
		detail = s->detail_text;
		button(s, NEXT, "Play again", true, false);
		break;
	}
	lv_obj_set_y(s->heading, q->phase == EAR_FEEDBACK || q->phase == EAR_SUMMARY ? 124 : 69);
	lv_obj_set_y(s->detail, q->phase == EAR_FEEDBACK || q->phase == EAR_SUMMARY ? 170 : 99);
	lv_label_set_text(s->heading, heading == s->heading_text ? heading : tr(heading));
	lv_label_set_text(s->detail, detail == s->detail_text ? detail : tr(detail));
}

static void stop(struct quiz_screen *s, const char *notice)
{
	if (s->session || s->pending != WAIT_NONE) {
		if (app.sys.connected)
			sysc_send("eq quiz clear");
		s->session = false;
		s->pending = WAIT_NONE;
	}
	s->q.phase = EAR_SETUP;
	s->notice = notice;
}

static long request(struct quiz_screen *s, enum request kind)
{
	if (sequence == LONG_MAX)
		sequence = 0;
	s->pending = kind;
	s->due = mono_ms() + 2500;
	return s->request_id = ++sequence;
}

static void play_side(struct quiz_screen *s, int side)
{
	struct ear_quiz *q = &s->q;
	const char *kind;
	int gain = ear_quiz_amount(q);

	if (q->mode == EAR_EQ) {
		kind = side ? "boost" : "reference";
		if (q->answer >= 3)
			gain = -gain;
	} else if (q->mode == EAR_BALANCE) {
		kind = side ? "tilt" : "center";
		if (q->answer == 0)
			gain = -gain;
	} else {
		kind = side == (int)q->answer ? "active" : "flat";
	}
	s->desired_side = side;
	if (!sysc_send("eq quiz play id=%ld kind=%s band=%u gain=%d", request(s, WAIT_PLAY), kind, q->answer % 3, gain))
		stop(s, "Audio preview unavailable");
}

void ear_quiz_reply(const char *line)
{
	struct quiz_screen *s = visible;
	char status[24];
	long id = kv_get_int(line, "id", 0);
	enum request waited;

	if (!s || !kv_get(line, "status", status, sizeof(status)))
		return;
	if (!id && !strcmp(status, "ended")) {
		if (s->session || s->pending != WAIT_NONE) {
			stop(s, "Round ended");
			render(s);
		}
		return;
	}
	if (!id || s->pending == WAIT_NONE || id != s->request_id)
		return;
	waited = s->pending;
	if (strcmp(status, "ok")) {
		const char *notice = !strcmp(status, "profile") ? "Enable an EQ preset for Blind A/B" :
				     !strcmp(status, "track") ? "Play a track first" :
				     !strcmp(status, "output") ? "Use wired headphones" : "Audio preview unavailable";
		stop(s, notice);
	} else {
		s->pending = WAIT_NONE;
		if (waited == WAIT_BEGIN) {
			s->session = true;
			play_side(s, 0);
		} else if (waited == WAIT_PLAY) {
			s->side = s->desired_side;
			ear_quiz_heard(&s->q, (unsigned)s->side);
		} else if (waited == WAIT_CLEAR && s->q.round == EAR_QUIZ_ROUNDS) {
			sysc_send("eq quiz clear");
			s->session = false;
			if (ear_scores_record(&s->scores, &s->q) &&
			    !ear_scores_save(disc_data_path(EAR_QUIZ_SCORE_FILE), &s->scores))
				ui_toast("Could not save best score");
		}
	}
	render(s);
}

static void click(lv_event_t *e)
{
	struct quiz_screen *s = visible;
	int control = (int)(intptr_t)lv_event_get_user_data(e);
	struct ear_quiz *q;

	if (!s)
		return;
	if (control == EXIT) {
		nav_back();
		return;
	}
	if (s->pending != WAIT_NONE)
		return;
	q = &s->q;
	if (control <= MODE_AB && q->phase == EAR_SETUP) {
		q->mode = (enum ear_mode)control;
		s->notice = NULL;
	} else if (control == LEVEL && q->phase == EAR_SETUP) {
		q->level = (q->level + 1) % EAR_LEVELS;
		s->notice = NULL;
	} else if (control == START && q->phase == EAR_SETUP && playing() && headphones() && app.sys.connected) {
		if (q->mode == EAR_BALANCE && app.mpd.channels != 2) {
			s->notice = "Play a stereo track";
		} else {
			s->song = app.mpd.song_id;
			s->side = -1;
			ear_quiz_start(q, q->mode, q->level, (uint32_t)mono_ms());
			if (!sysc_send("eq quiz begin id=%ld song=%d ab=%d", request(s, WAIT_BEGIN), s->song, q->mode == EAR_AB))
				stop(s, "Audio preview unavailable");
		}
	} else if ((control == PLAY_A || control == PLAY_B) && q->phase == EAR_LISTEN) {
		play_side(s, control - PLAY_A);
	} else if (control >= ANSWER_0 && control < NEXT && ear_quiz_answer(q, control - ANSWER_0)) {
		s->guessed = control - ANSWER_0;
		if (!sysc_send("eq quiz neutral id=%ld", request(s, WAIT_CLEAR)))
			stop(s, "Audio preview unavailable");
	} else if (control == NEXT && q->phase == EAR_SUMMARY) {
		stop(s, NULL);
	} else if (control == NEXT && ear_quiz_next(q)) {
		if (q->phase == EAR_LISTEN) {
			s->side = -1;
			play_side(s, 0);
		}
	}
	render(s);
}

static void changed(uint32_t events, void *ctx)
{
	struct quiz_screen *s = ctx;

	(void)events;
	if (visible != s)
		return;
	if ((s->session || s->pending != WAIT_NONE) &&
	    (!playing() || app.mpd.song_id != s->song || !app.sys.connected || !app.sys.screen_on ||
	     app.sys.locked || app.sys.shutting_down || !headphones()))
		stop(s, "Round ended");
	if (s->q.phase == EAR_SETUP)
		render(s);
}

static void timeout(lv_timer_t *timer)
{
	struct quiz_screen *s = lv_timer_get_user_data(timer);

	if (visible != s)
		return;
	if ((s->session || s->pending != WAIT_NONE) && opensky_saver_active()) {
		stop(s, "Round ended");
		render(s);
	} else if (s->pending != WAIT_NONE && mono_ms() >= s->due) {
		stop(s, "Audio preview timed out");
		render(s);
	}
}

static void unloaded(lv_event_t *e)
{
	struct quiz_screen *s = lv_event_get_user_data(e);

	stop(s, NULL);
	if (visible == s)
		visible = NULL;
}

static void deleted(lv_event_t *e)
{
	struct quiz_screen *s = lv_event_get_user_data(e);

	unloaded(e);
	lv_timer_delete(s->timer);
	free(s);
}

static void make_button(struct quiz_screen *s, lv_obj_t *scr, int control, int x, int y, int w)
{
	lv_obj_t *b = ui_text_button(scr, "", click, (void *)(intptr_t)control);

	lv_obj_set_pos(b, x, y);
	lv_obj_set_size(b, w, 44);
	lv_obj_set_style_text_font(lv_obj_get_child(b, 0), app.font.s, 0);
	s->buttons[control] = b;
}

static lv_obj_t *quiz_label(lv_obj_t *scr, const lv_font_t *font)
{
	lv_obj_t *l = ui_label(scr, font, "");

	lv_obj_set_width(l, 264);
	lv_obj_set_x(l, 48);
	lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
	return l;
}

static lv_obj_t *create(void *arg)
{
	struct quiz_screen *s = calloc(1, sizeof(*s));
	lv_obj_t *scr;

	(void)arg;
	if (!s)
		return NULL;
	scr = ui_screen(tr("Golden Ears"), NULL);
	lv_obj_set_user_data(scr, s);
	s->heading = quiz_label(scr, app.font.m);
	s->detail = quiz_label(scr, app.font.s);
	ear_scores_load(disc_data_path(EAR_QUIZ_SCORE_FILE), &s->scores);
	for (int i = 0; i < EAR_MODES; i++)
		make_button(s, scr, MODE_EQ + i, 68, 110 + i * 48, 224);
	make_button(s, scr, LEVEL, 59, 258, 105);
	make_button(s, scr, START, 178, 258, 123);
	make_button(s, scr, PLAY_A, 77, 131, 80);
	make_button(s, scr, PLAY_B, 203, 131, 80);
	for (int i = 0; i < 6; i++)
		make_button(s, scr, ANSWER_0 + i, 48 + 90 * (i % 3), 185 + 48 * (i / 3), 84);
	make_button(s, scr, NEXT, 113, 227, 134);
	make_button(s, scr, EXIT, 133, 303, 94);
	s->timer = lv_timer_create(timeout, 250, s);
	app_listen(scr, EV_STATUS | EV_SONG | EV_SYS | EV_SETTINGS | EV_VOLUME, changed, s);
	lv_obj_add_event_cb(scr, unloaded, LV_EVENT_SCREEN_UNLOAD_START, s);
	lv_obj_add_event_cb(scr, deleted, LV_EVENT_DELETE, s);
	return scr;
}

static void shown(lv_obj_t *scr)
{
	visible = lv_obj_get_user_data(scr);
	render(visible);
}

const struct screen_ops scr_ear_quiz = { .name = "golden_ears", .create = create, .shown = shown };
