#include "ear_quiz.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

int main(void)
{
	struct ear_quiz q = { 0 }, again = { 0 };
	struct ear_scores scores, loaded;
	char dir[] = "/tmp/golden-ears.XXXXXX", path[128];
	struct stat st;

	assert(!ear_quiz_start(&q, EAR_MODES, EAR_EASY, 1));
	assert(!ear_quiz_start(&q, EAR_EQ, EAR_LEVELS, 1));
	assert(ear_quiz_start(&q, EAR_EQ, EAR_MEDIUM, 0));
	assert(ear_quiz_start(&again, EAR_EQ, EAR_MEDIUM, 0));
	assert(q.answer == again.answer);
	assert(ear_quiz_amount(&q) == 300);
	for (unsigned i = 1; i <= EAR_QUIZ_ROUNDS; i++) {
		assert(q.phase == EAR_LISTEN && q.round == i && q.answer < 6);
		assert(!ear_quiz_next(&q));
		assert(!ear_quiz_answer(&q, q.answer));
		ear_quiz_heard(&q, 0);
		ear_quiz_heard(&q, 2);
		assert(!ear_quiz_answer(&q, q.answer));
		ear_quiz_heard(&q, 1);
		assert(!ear_quiz_answer(&q, 6));
		assert(ear_quiz_answer(&q, i == 3 ? (q.answer + 1) % 6 : q.answer));
		assert(!ear_quiz_answer(&q, q.answer));
		assert(ear_quiz_next(&q));
	}
	assert(q.phase == EAR_SUMMARY && q.correct == 4 && q.streak == 2 && q.longest == 2);
	assert(!ear_quiz_next(&q));

	assert(mkdtemp(dir));
	snprintf(path, sizeof(path), "%s/%s", dir, EAR_QUIZ_SCORE_FILE);
	assert(ear_scores_load(path, &scores));
	assert(scores.best[EAR_EQ][EAR_MEDIUM] == 0);
	assert(ear_scores_record(&scores, &q));
	assert(!ear_scores_record(&scores, &q));
	assert(ear_scores_save(path, &scores));
	assert(!stat(path, &st) && st.st_size > 0 && st.st_size <= 4096);
	assert(ear_scores_load(path, &loaded));
	assert(loaded.best[EAR_EQ][EAR_MEDIUM] == 4 && loaded.best[EAR_AB][EAR_EASY] == 0);
	scores.best[EAR_EQ][EAR_MEDIUM] = EAR_QUIZ_ROUNDS + 1;
	assert(!ear_scores_save(path, &scores));
	assert(ear_scores_load(path, &loaded) && loaded.best[EAR_EQ][EAR_MEDIUM] == 4);

	FILE *f = fopen(path, "w");
	assert(f);
	for (int i = 0; i < 4097; i++)
		assert(fputc('0', f) != EOF);
	assert(!fclose(f));
	assert(!ear_scores_load(path, &loaded) && loaded.best[EAR_EQ][EAR_MEDIUM] == 0);
	assert(!unlink(path));
	assert(!rmdir(dir));

	assert(ear_quiz_start(&q, EAR_BALANCE, EAR_HARD, 1));
	assert(q.answer < 2 && ear_quiz_amount(&q) == 75);
	assert(ear_quiz_start(&q, EAR_AB, EAR_HARD, 1));
	assert(q.answer < 2 && q.level == EAR_EASY && ear_quiz_amount(&q) == 0);
	return 0;
}
