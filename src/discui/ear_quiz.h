#pragma once

#include <stdbool.h>
#include <stdint.h>

#define EAR_QUIZ_ROUNDS 5
#define EAR_QUIZ_SCORE_FILE "golden_ears.tsv"

enum ear_mode { EAR_EQ, EAR_BALANCE, EAR_AB, EAR_MODES };
enum ear_level { EAR_EASY, EAR_MEDIUM, EAR_HARD, EAR_LEVELS };
enum ear_phase { EAR_SETUP, EAR_LISTEN, EAR_FEEDBACK, EAR_SUMMARY };

struct ear_quiz {
	uint32_t rng;
	enum ear_mode mode;
	enum ear_level level;
	enum ear_phase phase;
	unsigned round, answer, heard, correct, streak, longest;
};

struct ear_scores {
	unsigned best[EAR_MODES][EAR_LEVELS];
};

bool ear_quiz_start(struct ear_quiz *q, enum ear_mode mode, enum ear_level level, uint32_t seed);
void ear_quiz_heard(struct ear_quiz *q, unsigned side);
bool ear_quiz_answer(struct ear_quiz *q, unsigned answer);
bool ear_quiz_next(struct ear_quiz *q);
/* Magnitudes are in hundredths of a decibel. */
int ear_quiz_amount(const struct ear_quiz *q);
bool ear_scores_load(const char *path, struct ear_scores *scores);
bool ear_scores_save(const char *path, const struct ear_scores *scores);
bool ear_scores_record(struct ear_scores *scores, const struct ear_quiz *q);
