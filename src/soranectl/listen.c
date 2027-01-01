#include <disc/conn.h>
#include <disc/kv.h>
#include <disc/paths.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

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

static int64_t scrob_mono_ms(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
		return 0;
	return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static bool scrob_is_secret_key(const char *k)
{
	return !strcmp(k, "lb_token") ||
	       !strcmp(k, "lfm_api_key") ||
	       !strcmp(k, "lfm_api_secret") ||
	       !strcmp(k, "lfm_session_key");
}

static void scrob_json_str(const char *s)
{
	putchar('"');
	for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
		switch (*p) {
		case '"':  fputs("\\\"", stdout); break;
		case '\\': fputs("\\\\", stdout); break;
		case '\b': fputs("\\b", stdout); break;
		case '\f': fputs("\\f", stdout); break;
		case '\n': fputs("\\n", stdout); break;
		case '\r': fputs("\\r", stdout); break;
		case '\t': fputs("\\t", stdout); break;
		default:
			if (*p < 0x20u)
				printf("\\u%04x", *p);
			else
				putchar((int)*p);
			break;
		}
	}
	putchar('"');
}

static int scrob_send_all(int fd, const char *data, size_t len, int timeout_ms)
{
	size_t off = 0;
	int64_t deadline = scrob_mono_ms() + timeout_ms;

	while (off < len) {
		int64_t rem = deadline - scrob_mono_ms();
		struct pollfd pfd;
		ssize_t n;
		int pr;

		if (rem <= 0)
			return off == 0 ? 1 : 2;
		pfd.fd = fd;
		pfd.events = POLLOUT;
		pfd.revents = 0;
		pr = poll(&pfd, 1, (int)rem);
		if (pr < 0) {
			if (errno == EINTR)
				continue;
			return off == 0 ? 1 : 2;
		}
		if (pr == 0)
			return off == 0 ? 1 : 2;
		n = send(fd, data + off, len - off, MSG_NOSIGNAL);
		if (n < 0) {
			if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
				continue;
			return off == 0 ? 1 : 2;
		}
		if (n == 0)
			return off == 0 ? 1 : 2;
		off += (size_t)n;
	}
	return 0;
}

static int scrob_read_line(int fd, char *buf, size_t *len, size_t cap, char *out, size_t out_cap, int64_t deadline)
{
	for (;;) {
		char *nl = memchr(buf, '\n', *len);
		int64_t rem;
		struct pollfd pfd;
		ssize_t n;
		int pr;

		if (nl) {
			size_t line_len = (size_t)(nl - buf);
			size_t copy = line_len;
			if (copy > 0 && buf[copy - 1] == '\r')
				copy--;
			if (copy >= out_cap)
				copy = out_cap - 1;
			memcpy(out, buf, copy);
			out[copy] = '\0';
			memmove(buf, buf + line_len + 1, *len - (line_len + 1));
			*len -= line_len + 1;
			buf[*len] = '\0';
			return 1;
		}
		if (*len >= cap - 1)
			return -1;
		rem = deadline - scrob_mono_ms();
		if (rem <= 0)
			return 0;
		pfd.fd = fd;
		pfd.events = POLLIN;
		pfd.revents = 0;
		pr = poll(&pfd, 1, rem > 250 ? 250 : (int)rem);
		if (pr < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		if (pr == 0)
			continue;
		n = read(fd, buf + *len, cap - 1 - *len);
		if (n < 0) {
			if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
				continue;
			return -1;
		}
		if (n == 0)
			return -1;
		*len += (size_t)n;
		buf[*len] = '\0';
	}
}

static void scrob_print_kv_line(const char *line, bool as_json)
{
	const char *p = line;
	bool first = true;

	/* Skip leading '=' tag. */
	while (*p == ' ')
		p++;
	while (*p && *p != ' ')
		p++;

	if (as_json)
		fputs("{\"schema\":\"soranectl.scrobble.v1\",\"status\":{", stdout);
	while (*p) {
		const char *e, *eq;
		char key[64], val[256];
		size_t kl;

		while (*p == ' ')
			p++;
		if (!*p)
			break;
		e = p;
		while (*e && *e != ' ')
			e++;
		eq = memchr(p, '=', (size_t)(e - p));
		if (eq && eq > p) {
			kl = (size_t)(eq - p);
			if (kl >= sizeof(key))
				kl = sizeof(key) - 1;
			memcpy(key, p, kl);
			key[kl] = '\0';
			kv_decode(eq + 1, (size_t)(e - (eq + 1)), val, sizeof(val));
			if (scrob_is_secret_key(key) && val[0])
				snprintf(val, sizeof(val), "****");
			if (as_json) {
				if (!first)
					putchar(',');
				scrob_json_str(key);
				putchar(':');
				scrob_json_str(val);
				first = false;
			} else {
				printf("  %-18s %s\n", key, val);
			}
		}
		p = e;
	}
	if (as_json)
		fputs("}}\n", stdout);
}

int scrobble_command(int argc, char **argv, const char *default_sock, int default_timeout_ms)
{
	const char *verb = NULL;
	const char *sock = default_sock;
	int timeout_ms = default_timeout_ms;
	bool as_json = false;
	char req[64], rbuf[4096], line[4096], data_line[4096] = "", err_msg[256] = "";
	size_t rlen = 0;
	int fd, rc, rlen_req;
	int64_t deadline;
	bool got_ok = false;

	for (int i = 0; i < argc; i++) {
		if (!strcmp(argv[i], "--json")) {
			as_json = true;
		} else if (!strcmp(argv[i], "--sock") && i + 1 < argc) {
			sock = argv[++i];
		} else if (!strcmp(argv[i], "--timeout") && i + 1 < argc) {
			timeout_ms = atoi(argv[++i]);
			if (timeout_ms < 50)
				timeout_ms = 50;
		} else if (!verb && argv[i][0] != '-') {
			verb = argv[i];
		} else {
			fprintf(stderr, "usage: soranectl scrobble <status|flush|clear|reload> [--json] [--sock PATH] [--timeout MS]\n");
			return 1;
		}
	}
	if (!verb)
		verb = "status";
	if (strcmp(verb, "status") && strcmp(verb, "flush") &&
	    strcmp(verb, "clear") && strcmp(verb, "reload")) {
		fprintf(stderr, "usage: soranectl scrobble <status|flush|clear|reload> [--json] [--sock PATH] [--timeout MS]\n");
		return 1;
	}
	if (as_json && strcmp(verb, "status")) {
		fprintf(stderr, "soranectl scrobble: --json is supported only with 'status'\n");
		return 1;
	}

	rlen_req = snprintf(req, sizeof(req), "scrobble %s\n", verb);
	if (rlen_req <= 0 || (size_t)rlen_req >= sizeof(req))
		return 1;
	fd = unix_connect(sock, timeout_ms);
	if (fd < 0) {
		fprintf(stderr, "soranectl scrobble: connect %s: %s\n", sock, strerror(errno));
		return 1;
	}
	rc = scrob_send_all(fd, req, (size_t)rlen_req, timeout_ms);
	if (rc != 0) {
		fprintf(stderr, "soranectl scrobble: send failed: %s\n", strerror(errno));
		close(fd);
		return rc;
	}

	rbuf[0] = '\0';
	deadline = scrob_mono_ms() + timeout_ms;
	while (!got_ok) {
		int rr = scrob_read_line(fd, rbuf, &rlen, sizeof(rbuf), line, sizeof(line), deadline);
		if (rr == 0) {
			fprintf(stderr, "soranectl scrobble: timed out waiting for reply (UNKNOWN)\n");
			close(fd);
			return 2;
		}
		if (rr < 0) {
			fprintf(stderr, "soranectl scrobble: disconnected waiting for reply (UNKNOWN)\n");
			close(fd);
			return 2;
		}
		if (line[0] == '!')
			continue;
		if (line[0] == '=') {
			snprintf(data_line, sizeof(data_line), "%s", line);
			continue;
		}
		if (!strncmp(line, "err", 3)) {
			if (!kv_get(line, "msg", err_msg, sizeof(err_msg)))
				snprintf(err_msg, sizeof(err_msg), "%s", line);
			fprintf(stderr, "soranectl scrobble: %s\n", err_msg);
			close(fd);
			return 1;
		}
		if (!strcmp(line, "ok") || !strncmp(line, "ok ", 3)) {
			got_ok = true;
			break;
		}
	}
	close(fd);

	if (!strcmp(verb, "status")) {
		if (!data_line[0]) {
			fprintf(stderr, "soranectl scrobble: missing status payload\n");
			return 3;
		}
		if (!as_json)
			puts("scrobble:");
		scrob_print_kv_line(data_line, as_json);
	} else {
		printf("scrobble %s: ok\n", verb);
	}
	return 0;
}
