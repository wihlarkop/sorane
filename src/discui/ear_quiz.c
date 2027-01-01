#include "ear_quiz.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SCORE_HEADER "golden_ears\t1\n"

static void new_question(struct ear_quiz *q)
{
	unsigned choices = q->mode == EAR_EQ ? 6 : 2;
	uint32_t r = q->rng;

	r ^= r << 13;
	r ^= r >> 17;
	r ^= r << 5;
	q->rng = r;
	q->answer = r % choices;
	q->heard = 0;
	q->round++;
	q->phase = EAR_LISTEN;
}

bool ear_quiz_start(struct ear_quiz *q, enum ear_mode mode, enum ear_level level, uint32_t seed)
{
	if ((unsigned)mode >= EAR_MODES || (unsigned)level >= EAR_LEVELS)
		return false;
	*q = (struct ear_quiz){ .mode = mode, .level = mode == EAR_AB ? EAR_EASY : level,
				.rng = seed ? seed : UINT32_C(0x9e3779b9) };
	new_question(q);
	return true;
}

void ear_quiz_heard(struct ear_quiz *q, unsigned side)
{
	if (q->phase == EAR_LISTEN && side < 2)
		q->heard |= 1u << side;
}

bool ear_quiz_answer(struct ear_quiz *q, unsigned answer)
{
	if (q->phase != EAR_LISTEN || q->heard != 3 || answer >= (q->mode == EAR_EQ ? 6u : 2u))
		return false;
	if (answer == q->answer) {
		q->correct++;
		if (++q->streak > q->longest)
			q->longest = q->streak;
	} else {
		q->streak = 0;
	}
	q->phase = EAR_FEEDBACK;
	return true;
}

bool ear_quiz_next(struct ear_quiz *q)
{
	if (q->phase != EAR_FEEDBACK)
		return false;
	if (q->round == EAR_QUIZ_ROUNDS)
		q->phase = EAR_SUMMARY;
	else
		new_question(q);
	return true;
}

int ear_quiz_amount(const struct ear_quiz *q)
{
	static const int gains[] = { 600, 300, 150 };

	if ((unsigned)q->level >= EAR_LEVELS || q->mode == EAR_AB)
		return 0;
	return q->mode == EAR_BALANCE ? gains[q->level] / 2 : gains[q->level];
}

bool ear_scores_record(struct ear_scores *scores, const struct ear_quiz *q)
{
	if ((q->phase != EAR_SUMMARY && q->phase != EAR_FEEDBACK) || q->round != EAR_QUIZ_ROUNDS ||
	    (unsigned)q->mode >= EAR_MODES ||
	    (unsigned)q->level >= EAR_LEVELS || q->correct > EAR_QUIZ_ROUNDS)
		return false;
	unsigned *best = &scores->best[q->mode][q->level];

	if (q->correct <= *best)
		return false;
	*best = q->correct;
	return true;
}

bool ear_scores_load(const char *path, struct ear_scores *scores)
{
	struct ear_scores parsed = { 0 };
	char line[32];
	struct stat st;
	int fd = open(path, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
	FILE *f;
	bool ok = false;

	*scores = parsed;
	if (fd < 0)
		return errno == ENOENT;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > 4096 || !(f = fdopen(fd, "r"))) {
		close(fd);
		return false;
	}
	if (!fgets(line, sizeof(line), f) || strcmp(line, SCORE_HEADER))
		goto done;
	for (unsigned mode = 0; mode < EAR_MODES; mode++) {
		for (unsigned level = 0; level < EAR_LEVELS; level++) {
			if (!fgets(line, sizeof(line), f) || strlen(line) != 6 || line[0] != '0' + (int)mode ||
			    line[1] != '\t' || line[2] != '0' + (int)level || line[3] != '\t' ||
			    line[4] < '0' || line[4] > '0' + EAR_QUIZ_ROUNDS || line[5] != '\n')
				goto done;
			parsed.best[mode][level] = (unsigned)(line[4] - '0');
		}
	}
	ok = fgetc(f) == EOF && !ferror(f);
done:
	fclose(f);
	if (ok)
		*scores = parsed;
	return ok;
}

bool ear_scores_save(const char *path, const struct ear_scores *scores)
{
	char tmp[PATH_MAX], *slash;
	int len = snprintf(tmp, sizeof(tmp), "%s.XXXXXX", path);
	int fd;
	FILE *f;
	bool ok;

	if (len < 0 || (size_t)len >= sizeof(tmp) || (fd = mkstemp(tmp)) < 0)
		return false;
	if (!(f = fdopen(fd, "w"))) {
		close(fd);
		unlink(tmp);
		return false;
	}
	ok = fputs(SCORE_HEADER, f) >= 0;
	for (unsigned mode = 0; mode < EAR_MODES && ok; mode++) {
		for (unsigned level = 0; level < EAR_LEVELS && ok; level++) {
			unsigned value = scores->best[mode][level];

			ok = value <= EAR_QUIZ_ROUNDS && fprintf(f, "%u\t%u\t%u\n", mode, level, value) >= 0;
		}
	}
	ok = ok && !fflush(f) && !fsync(fd);
	if (fclose(f))
		ok = false;
	if (!ok || rename(tmp, path)) {
		unlink(tmp);
		return false;
	}
	slash = strrchr(tmp, '/');
	if (slash)
		slash[slash == tmp] = '\0';
	fd = open(slash ? tmp : ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (fd < 0)
		return false;
	ok = fsync(fd) == 0;
	close(fd);
	return ok;
}
