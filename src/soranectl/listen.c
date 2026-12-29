#include <disc/paths.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int date_ok(const char *s, int day)
{
	int y, m, d = 1, n = day ? 10 : 7;
	if ((int)strlen(s) != n || s[4] != '-' || (day && s[7] != '-')) return 0;
	for (int i = 0; i < n; i++)
		if (i != 4 && i != 7 && (s[i] < '0' || s[i] > '9')) return 0;
	y = atoi(s); m = atoi(s + 5); if (day) d = atoi(s + 8);
	if (!y || m < 1 || m > 12 || d < 1) return 0;
	int days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
	if (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) days[1]++;
	return d <= days[m - 1];
}

struct record { char line[8192], *field[7]; struct tm tm; unsigned long seconds; };
static int next(FILE *f, struct record *r)
{
	char *p, *end; long long stamp; time_t t;
	if (!fgets(r->line, sizeof(r->line), f)) return ferror(f) ? -1 : 0;
	if (!(p = strchr(r->line, '\n'))) return -1;
	*p = 0; p = r->line;
	for (int i = 0; i < 7; i++) {
		r->field[i] = p;
		if (i < 6) { p = strchr(p, '\t'); if (!p) return -1; *p++ = 0; }
	}
	if (strchr(p, '\t')) return -1;
	errno = 0; stamp = strtoll(r->field[0], &end, 10);
	if (errno || end == r->field[0] || *end || stamp < 0) return -1;
	t = (time_t)stamp; if ((long long)t != stamp || !localtime_r(&t, &r->tm)) return -1;
	errno = 0; r->seconds = strtoul(r->field[1], &end, 10);
	if (errno || end == r->field[1] || *end || r->field[1][0] == '-' || (strcmp(r->field[2], "0") && strcmp(r->field[2], "1"))) return -1;
	return 1;
}

int listen_command(int argc, char **argv)
{
	char dir[PATH_MAX], path[PATH_MAX], month[8]; FILE *f; int rc = 0;
	if (argc != 2 || (strcmp(argv[0], "month") && strcmp(argv[0], "day") && strcmp(argv[0], "clear")) ||
	    (!( !strcmp(argv[0], "clear") && !strcmp(argv[1], "all")) && !date_ok(argv[1], !strcmp(argv[0], "day")))) {
		fprintf(stderr, "usage: soranectl listen month YYYY-MM | day YYYY-MM-DD | clear YYYY-MM|all\n"); return 1;
	}
	if (snprintf(dir, sizeof(dir), "%s/.discfw/listening", disc_music_root()) >= (int)sizeof(dir)) return 1;
	if (!strcmp(argv[0], "clear") && !strcmp(argv[1], "all")) {
		DIR *d = opendir(dir); struct dirent *e;
		if (!d) { perror(dir); return 1; }
		while ((e = readdir(d))) {
			if (strlen(e->d_name) != 11 || strcmp(e->d_name + 7, ".tsv")) continue;
			memcpy(month, e->d_name, 7); month[7] = 0;
			if (!date_ok(month, 0)) continue;
			if (snprintf(path, sizeof(path), "%s/%s", dir, e->d_name) >= (int)sizeof(path) || unlink(path)) { perror(e->d_name); rc = 1; }
		}
		if (closedir(d)) rc = 1;
		return rc;
	}
	memcpy(month, argv[1], 7); month[7] = 0;
	if (snprintf(path, sizeof(path), "%s/%s.tsv", dir, month) >= (int)sizeof(path)) return 1;
	if (!strcmp(argv[0], "clear")) { if (unlink(path)) { perror(path); return 1; } return 0; }
	f = fopen(path, "r"); if (!f) { perror(path); return 1; }
	struct record r, other; int result; unsigned long long totals[32] = {0}, best[32] = {0}; char songs[32][8192] = {{0}};
	while ((result = next(f, &r)) > 0) {
		char date[16]; strftime(date, sizeof(date), "%Y-%m-%d", &r.tm);
		if (strncmp(date, month, 7)) continue;
		if (!strcmp(argv[0], "day")) {
			if (!strcmp(date, argv[1])) printf("%s\t%s\t%s\t%s\t%s\t%s\t%s\n", r.field[0], r.field[1], r.field[2], r.field[3], r.field[4], r.field[5], r.field[6]);
		} else {
			int d = r.tm.tm_mday; unsigned long long sum = 0; FILE *scan = fopen(path, "r"); int sr;
			if (!scan) { result = -1; break; }
			totals[d] += r.seconds;
			while ((sr = next(scan, &other)) > 0)
				if (other.tm.tm_year == r.tm.tm_year && other.tm.tm_mon == r.tm.tm_mon && other.tm.tm_mday == d && !strcmp(other.field[3], r.field[3])) sum += other.seconds;
			fclose(scan); if (sr < 0) { result = -1; break; }
			if (sum > best[d]) { best[d] = sum; snprintf(songs[d], sizeof(songs[d]), "%s - %s (%s)", r.field[4], r.field[6], r.field[3]); }
		}
	}
	if (fclose(f)) result = -1;
	if (result < 0) { fprintf(stderr, "soranectl listen: invalid or unreadable log\n"); return 1; }
	if (!strcmp(argv[0], "month")) for (int d = 1; d <= 31; d++) if (totals[d]) printf("%s-%02d\t%llu\t%s\n", month, d, totals[d], songs[d]);
	return 0;
}
