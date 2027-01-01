/*
 * soranectl - headless diagnostic and inspection CLI for Sorane / discfw.
 *
 * CRITICAL SAFETY INVARIANT:
 *   When speaking to discsys on DISCSYS_SOCK (/run/discsys.sock), this tool
 *   MUST send plain "hello" and NEVER "hello ui".
 *   Sending "hello ui" hijacks the active UI slot in discsys/server.c, clears
 *   cl->ui on the real UI client, calls screen_ui_started(), and subscribes
 *   this process to server_ping_ui()'s SIGKILL watchdog (~20 s: PING_S=5,
 *   UI_MISSES=3).
 *
 * This CLI is read-only by default: it does not modify settings, state files,
 * playlists, or playback state.
 *
 * Exit codes (matching Report C sections 4.4 / 4.5):
 *   0 = DONE    (all requested operations/checks confirmed)
 *   1 = FAILED  (usage error, connect refused, service error reply)
 *   2 = UNKNOWN (timeout or disconnect after sending a request; do not retry blindly)
 *   3 = PARTIAL (connected/succeeded partially, missing fields, or diagnostic warnings)
 */

#include <disc/conn.h>
#include <disc/kv.h>
#include <disc/paths.h>

#include <errno.h>
#include <limits.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#ifdef DISCFW_SYS_SOCK
#define DEFAULT_SYS_SOCK DISCFW_SYS_SOCK
#else
#define DEFAULT_SYS_SOCK DISCSYS_SOCK
#endif

#define EXIT_DONE    0
#define EXIT_FAILED  1
#define EXIT_UNKNOWN 2
#define EXIT_PARTIAL 3
int listen_command(int argc, char **argv);
int scrobble_command(int argc, char **argv, const char *default_sock, int default_timeout_ms);

#define DEFAULT_TIMEOUT_MS     3000
#define LINE_BUF_CAP           8192
#define MAX_KV_PAIRS           128
/* Aligned with src/sorane/include/sorane/membudget.h (no libsorane link dep):
 *   SOR_MEM_DEFAULT_PAGE_BYTES    = 4096 B
 *   SOR_MEM_DEFAULT_RESERVE_BYTES = 12 MiB worst-case floor
 *   SOR_MEM_DEFAULT_BUDGET_BYTES  = 16 MiB cover-decode peak / HighAtomic ceiling
 *   Idle target                   = 25 MiB usable RAM (MemAvailable - HighAtomic)
 */
#define MEM_PAGE_BYTES_DEFAULT 4096UL
#define HIGH_ATOMIC_WARN_KB    (8UL * 1024UL)  /* half of 16 MiB worst-case trap */
#define MEM_WARN_KB            (25UL * 1024UL) /* 25 MiB idle target */
#define MEM_CRIT_KB            (12UL * 1024UL) /* 12 MiB worst-case reserve floor */

static volatile sig_atomic_t g_stop = 0;

static void on_sig(int sig)
{
	(void)sig;
	g_stop = 1;
}

static int64_t mono_ms(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
		return 0;
	return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void mono_timespec(struct timespec *ts)
{
	if (clock_gettime(CLOCK_MONOTONIC, ts) != 0) {
		ts->tv_sec = 0;
		ts->tv_nsec = 0;
	}
}

/* Guardrail: refuse to ever transmit "hello ui" over a discsys socket. */
static bool is_forbidden_hello_ui(const char *cmd)
{
	const char *p = cmd;

	while (*p == ' ' || *p == '\t')
		p++;
	if (strncmp(p, "hello", 5) != 0)
		return false;
	p += 5;
	if (*p != ' ' && *p != '\t')
		return false;
	while (*p == ' ' || *p == '\t')
		p++;
	return strncmp(p, "ui", 2) == 0 &&
	       (p[2] == '\0' || p[2] == '\n' || p[2] == '\r' || p[2] == ' ' || p[2] == '\t');
}

/* Send all bytes with deadline. Returns: 0 ok, 1 failed before send, 2 unknown mid-send. */
static int send_all(int fd, const char *data, size_t len, int timeout_ms)
{
	size_t off = 0;
	int64_t deadline = mono_ms() + timeout_ms;

	if (is_forbidden_hello_ui(data)) {
		fprintf(stderr, "soranectl: internal safety block: refusing to send 'hello ui'\n");
		return EXIT_FAILED;
	}
	while (off < len) {
		int64_t rem = deadline - mono_ms();
		if (rem <= 0)
			return off == 0 ? EXIT_FAILED : EXIT_UNKNOWN;
		struct pollfd pfd = { .fd = fd, .events = POLLOUT };
		int pr = poll(&pfd, 1, (int)rem);
		if (pr < 0) {
			if (errno == EINTR)
				continue;
			return off == 0 ? EXIT_FAILED : EXIT_UNKNOWN;
		}
		if (pr == 0)
			return off == 0 ? EXIT_FAILED : EXIT_UNKNOWN;
		ssize_t n = send(fd, data + off, len - off, MSG_NOSIGNAL);
		if (n < 0) {
			if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
				continue;
			return off == 0 ? EXIT_FAILED : EXIT_UNKNOWN;
		}
		if (n == 0)
			return off == 0 ? EXIT_FAILED : EXIT_UNKNOWN;
		off += (size_t)n;
	}
	return EXIT_DONE;
}

struct line_reader {
	int fd;
	char buf[LINE_BUF_CAP];
	size_t len;
	bool eof;
};

static void lr_init(struct line_reader *lr, int fd)
{
	lr->fd = fd;
	lr->len = 0;
	lr->eof = false;
	lr->buf[0] = '\0';
}

/*
 * Read one '\n'-terminated line (without trailing '\r'/'\n') before deadline_ms.
 * Returns:
 *   1  line available in *out (points into lr->buf until next lr_readline call)
 *   0  timeout (or interrupted by g_stop)
 *  -1  EOF or read error
 */
static int lr_readline(struct line_reader *lr, char *out, size_t out_cap, int64_t deadline_ms)
{
	for (;;) {
		char *nl = memchr(lr->buf, '\n', lr->len);
		if (nl) {
			size_t line_len = (size_t)(nl - lr->buf);
			size_t copy = line_len;
			if (copy > 0 && lr->buf[copy - 1] == '\r')
				copy--;
			if (copy >= out_cap)
				copy = out_cap - 1;
			memcpy(out, lr->buf, copy);
			out[copy] = '\0';
			size_t consume = line_len + 1;
			memmove(lr->buf, lr->buf + consume, lr->len - consume);
			lr->len -= consume;
			lr->buf[lr->len] = '\0';
			return 1;
		}
		if (lr->eof)
			return -1;
		if (lr->len >= sizeof(lr->buf) - 1) {
			/* Line longer than buffer: emit truncated chunk and continue. */
			size_t copy = lr->len < out_cap - 1 ? lr->len : out_cap - 1;
			memcpy(out, lr->buf, copy);
			out[copy] = '\0';
			lr->len = 0;
			lr->buf[0] = '\0';
			return 1;
		}
		int wait_ms;
		if (deadline_ms <= 0) {
			wait_ms = 250;
		} else {
			int64_t rem = deadline_ms - mono_ms();
			if (rem <= 0)
				return 0;
			wait_ms = rem > 250 ? 250 : (int)rem;
		}
		struct pollfd pfd = { .fd = lr->fd, .events = POLLIN };
		int pr = poll(&pfd, 1, wait_ms);
		if (g_stop)
			return 0;
		if (pr < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		if (pr == 0) {
			if (deadline_ms > 0 && mono_ms() >= deadline_ms)
				return 0;
			continue;
		}
		ssize_t n = read(lr->fd, lr->buf + lr->len, sizeof(lr->buf) - 1 - lr->len);
		if (n < 0) {
			if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
				continue;
			return -1;
		}
		if (n == 0) {
			lr->eof = true;
			if (lr->len == 0)
				return -1;
			continue;
		}
		lr->len += (size_t)n;
		lr->buf[lr->len] = '\0';
	}
}

/* JSON string printer (RFC 8259). */
static void json_str(const char *s)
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
			if (*p < 0x20)
				printf("\\u%04x", *p);
			else
				putchar((int)*p);
			break;
		}
	}
	putchar('"');
}

struct kv_pair {
	char key[64];
	char val[256];
};

static int parse_kv_line(const char *line, struct kv_pair *pairs, int max_pairs)
{
	const char *p = line;
	int count = 0;

	/* Skip leading protocol tag ("!state", "=", "ok", etc.). */
	while (*p == ' ')
		p++;
	while (*p && *p != ' ')
		p++;

	while (*p && count < max_pairs) {
		while (*p == ' ')
			p++;
		if (!*p)
			break;
		const char *e = p;
		while (*e && *e != ' ')
			e++;
		const char *eq = memchr(p, '=', (size_t)(e - p));
		if (eq && eq > p) {
			size_t kl = (size_t)(eq - p);
			if (kl >= sizeof(pairs[count].key))
				kl = sizeof(pairs[count].key) - 1;
			memcpy(pairs[count].key, p, kl);
			pairs[count].key[kl] = '\0';
			kv_decode(eq + 1, (size_t)(e - (eq + 1)),
				  pairs[count].val, sizeof(pairs[count].val));
			count++;
		}
		p = e;
	}
	return count;
}

static const char *kv_find(const struct kv_pair *pairs, int count, const char *key, const char *def)
{
	for (int i = 0; i < count; i++) {
		if (strcmp(pairs[i].key, key) == 0)
			return pairs[i].val;
	}
	return def;
}

/* Check whether a feature token is absent from the space-separated missing list. */
static bool feature_available(const char *missing, const char *feature)
{
	const char *p = missing ? missing : "";
	size_t n = strlen(feature);

	while (*p) {
		while (*p == ' ')
			p++;
		if (!*p)
			break;
		size_t tok = strcspn(p, " ");
		if (tok == n && strncmp(p, feature, n) == 0)
			return false;
		p += tok;
	}
	return true;
}

/* Socket reachability probe (connect + close; sends no protocol bytes). */
struct sock_probe {
	const char *name;
	char path[256];
	bool exists;
	bool reachable;
	int err;
};

static void probe_unix(struct sock_probe *sp, const char *name, const char *path)
{
	struct stat st;

	sp->name = name;
	snprintf(sp->path, sizeof(sp->path), "%s", path ? path : "");
	sp->exists = (path && stat(path, &st) == 0);
	sp->reachable = false;
	sp->err = 0;
	if (!sp->exists) {
		sp->err = errno;
		return;
	}
	int fd = unix_connect(path, 500);
	if (fd >= 0) {
		sp->reachable = true;
		close(fd);
	} else {
		sp->err = errno;
	}
}

static void probe_mpd(struct sock_probe *sp)
{
	const char *host = getenv("MPD_HOST");
	const char *port = getenv("MPD_PORT");

	if (host && *host) {
		/* Strip optional password@ prefix without printing secrets. */
		const char *at = strchr(host, '@');
		const char *target = at ? at + 1 : host;
		if (target[0] == '/') {
			probe_unix(sp, "mpd", target);
			return;
		}
		sp->name = "mpd";
		snprintf(sp->path, sizeof(sp->path), "%s:%s", target, port && *port ? port : "6600");
		sp->exists = true;
		sp->reachable = false;
		sp->err = 0;
		struct addrinfo hints;
		struct addrinfo *res = NULL;
		memset(&hints, 0, sizeof(hints));
		hints.ai_socktype = SOCK_STREAM;
		if (getaddrinfo(target, port && *port ? port : "6600", &hints, &res) != 0) {
			sp->exists = false;
			sp->err = EHOSTUNREACH;
			return;
		}
		for (struct addrinfo *rp = res; rp; rp = rp->ai_next) {
			int fd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
			if (fd < 0)
				continue;
			if (connect(fd, rp->ai_addr, rp->ai_addrlen) == 0) {
				sp->reachable = true;
				close(fd);
				break;
			}
			sp->err = errno;
			close(fd);
		}
		freeaddrinfo(res);
		return;
	}
	probe_unix(sp, "mpd", MPD_SOCK);
}

/* Memory info from /proc/meminfo and HighAtomic reservation from /proc/pagetypeinfo. */
struct mem_info {
	bool available;
	bool has_mem_available;
	unsigned long total_kb;
	unsigned long free_kb;
	unsigned long mem_avail_kb;
	unsigned long buffers_kb;
	unsigned long cached_kb;
	unsigned long swap_total_kb;
	bool pagetype_available;
	unsigned long high_atomic_kb;
	bool high_atomic_warn;
	unsigned long usable_kb;
	unsigned long usable_est_kb;
};

static bool mem_is_delim(char c)
{
	return c == ' ' || c == '\t' || c == ',' || c == '\r' || c == '\n' || c == '\0';
}

/* Locate standalone "HighAtomic" token (matching membudget.c boundary rules). */
static const char *find_high_atomic_token(const char *line)
{
	static const char tok[] = "HighAtomic";
	const size_t tlen = sizeof(tok) - 1U;
	const char *p = line;

	while ((p = strstr(p, tok)) != NULL) {
		bool left_ok = (p == line) || mem_is_delim(p[-1]);
		bool right_ok = mem_is_delim(p[tlen]);
		if (left_ok && right_ok)
			return p + tlen;
		p += 1;
	}
	return NULL;
}

static uint64_t sat_add_u64(uint64_t a, uint64_t b)
{
	return (b > UINT64_MAX - a) ? UINT64_MAX : (a + b);
}

static uint64_t sat_mul_u64(uint64_t a, uint64_t b)
{
	if (a != 0 && b > UINT64_MAX / a)
		return UINT64_MAX;
	return a * b;
}

static const char *mem_budget_verdict(const struct mem_info *mi)
{
	if (!mi || !mi->available)
		return "unknown";
	if (mi->usable_kb < MEM_CRIT_KB)
		return "critical";
	if (mi->usable_kb < MEM_WARN_KB || mi->high_atomic_warn)
		return "warn";
	return "ok";
}

static void read_mem_info(struct mem_info *mi)
{
	memset(mi, 0, sizeof(*mi));

	FILE *f = fopen("/proc/meminfo", "r");
	if (f) {
		char line[256];
		mi->available = true;
		while (fgets(line, sizeof(line), f)) {
			unsigned long v = 0;
			if (sscanf(line, "MemTotal: %lu kB", &v) == 1) {
				mi->total_kb = v;
			} else if (sscanf(line, "MemFree: %lu kB", &v) == 1) {
				mi->free_kb = v;
			} else if (sscanf(line, "MemAvailable: %lu kB", &v) == 1) {
				mi->mem_avail_kb = v;
				mi->has_mem_available = true;
			} else if (sscanf(line, "Buffers: %lu kB", &v) == 1) {
				mi->buffers_kb = v;
			} else if (sscanf(line, "Cached: %lu kB", &v) == 1) {
				mi->cached_kb = v;
			} else if (sscanf(line, "SwapTotal: %lu kB", &v) == 1) {
				mi->swap_total_kb = v;
			}
		}
		fclose(f);
	}

	/* Parse Linux /proc/pagetypeinfo for HighAtomic pageblock counts. */
	f = fopen("/proc/pagetypeinfo", "r");
	if (f) {
		char line[512];
		long page_sz = sysconf(_SC_PAGESIZE);
		uint64_t page_bytes = (page_sz > 0) ? (uint64_t)page_sz : (uint64_t)MEM_PAGE_BYTES_DEFAULT;
		uint64_t total_pages = 0;
		bool saw_high_atomic = false;

		while (fgets(line, sizeof(line), f)) {
			const char *p = find_high_atomic_token(line);
			if (!p)
				continue;
			saw_high_atomic = true;
			unsigned order = 0;
			while (*p && order < 20U) {
				while (*p == ' ' || *p == '\t')
					p++;
				if (*p == '\n' || *p == '\r' || *p == '\0')
					break;
				char *end = NULL;
				errno = 0;
				unsigned long cnt = strtoul(p, &end, 10);
				if (end == p)
					break;
				if (errno == ERANGE) {
					total_pages = UINT64_MAX;
				} else if (cnt > 0) {
					total_pages = sat_add_u64(total_pages,
								  sat_mul_u64((uint64_t)cnt, 1ULL << order));
				}
				order++;
				p = end;
			}
		}
		fclose(f);
		if (saw_high_atomic) {
			uint64_t ha_kb = sat_mul_u64(total_pages, page_bytes) / 1024ULL;
			mi->pagetype_available = true;
			mi->high_atomic_kb = (ha_kb > (uint64_t)ULONG_MAX) ? ULONG_MAX : (unsigned long)ha_kb;
			mi->high_atomic_warn = (mi->high_atomic_kb >= HIGH_ATOMIC_WARN_KB);
		}
	}

	if (mi->available) {
		uint64_t base = mi->has_mem_available
			? (uint64_t)mi->mem_avail_kb
			: sat_add_u64(sat_add_u64((uint64_t)mi->free_kb, (uint64_t)mi->buffers_kb),
				      (uint64_t)mi->cached_kb);
		uint64_t usable = base > (uint64_t)mi->high_atomic_kb
			? base - (uint64_t)mi->high_atomic_kb
			: 0ULL;
		mi->usable_kb = (usable > (uint64_t)ULONG_MAX) ? ULONG_MAX : (unsigned long)usable;
		mi->usable_est_kb = mi->usable_kb;
	}
}

/*
 * Open discsys socket, send plain "hello\n" (NEVER "hello ui\n"), and read the
 * "ok" reply followed by the "!state ..." snapshot line.
 *
 * Returns EXIT_DONE, EXIT_FAILED, EXIT_UNKNOWN, or EXIT_PARTIAL.
 * On EXIT_DONE / EXIT_PARTIAL, *out_fd is left open if keep_fd is true.
 */
static int discsys_hello_snapshot(const char *sock, int timeout_ms, bool keep_fd,
				  int *out_fd, struct line_reader *out_lr,
				  char *state_line, size_t state_cap,
				  char *err_msg, size_t err_cap)
{
	int fd = unix_connect(sock, timeout_ms);
	if (fd < 0) {
		if (err_msg)
			snprintf(err_msg, err_cap, "connect %s: %s", sock, strerror(errno));
		return EXIT_FAILED;
	}

	int sr = send_all(fd, "hello\n", 6, timeout_ms);
	if (sr != EXIT_DONE) {
		if (err_msg)
			snprintf(err_msg, err_cap, "send hello: %s", strerror(errno));
		close(fd);
		return sr;
	}

	struct line_reader lr;
	lr_init(&lr, fd);
	int64_t deadline = mono_ms() + timeout_ms;
	char line[LINE_BUF_CAP];
	bool got_ok = false;
	bool got_state = false;
	if (state_line && state_cap)
		state_line[0] = '\0';

	while (!got_state) {
		int rr = lr_readline(&lr, line, sizeof(line), deadline);
		if (rr == 0) {
			if (err_msg)
				snprintf(err_msg, err_cap,
					 got_ok ? "timed out waiting for !state snapshot" : "timed out waiting for hello reply");
			close(fd);
			return got_ok ? EXIT_PARTIAL : EXIT_UNKNOWN;
		}
		if (rr < 0) {
			if (err_msg)
				snprintf(err_msg, err_cap, "connection closed after sending hello");
			close(fd);
			return got_ok ? EXIT_PARTIAL : EXIT_UNKNOWN;
		}
		if (!strncmp(line, "err", 3)) {
			if (err_msg) {
				if (!kv_get(line, "msg", err_msg, err_cap))
					snprintf(err_msg, err_cap, "%s", line);
			}
			close(fd);
			return EXIT_FAILED;
		}
		if (!strcmp(line, "ok") || !strncmp(line, "ok ", 3)) {
			got_ok = true;
			continue;
		}
		if (!strncmp(line, "!state ", 7) || !strcmp(line, "!state")) {
			if (state_line && state_cap)
				snprintf(state_line, state_cap, "%s", line);
			got_state = true;
			break;
		}
		/* Ignore any other asynchronous '!' event lines. */
	}

	if (!got_ok) {
		close(fd);
		if (err_msg)
			snprintf(err_msg, err_cap, "received !state without ok");
		return EXIT_PARTIAL;
	}

	if (keep_fd && out_fd && out_lr) {
		*out_fd = fd;
		*out_lr = lr;
	} else {
		close(fd);
	}
	return EXIT_DONE;
}

static const char *status_name(int code)
{
	switch (code) {
	case EXIT_DONE:    return "DONE";
	case EXIT_FAILED:  return "FAILED";
	case EXIT_UNKNOWN: return "UNKNOWN";
	case EXIT_PARTIAL: return "PARTIAL";
	default:           return "FAILED";
	}
}

static const char *env_or_def(const char *name, const char *def)
{
	const char *v = getenv(name);
	return (v && *v) ? v : def;
}

static int cmd_status(const char *sock, int timeout_ms, bool as_json)
{
	char state_line[LINE_BUF_CAP] = "";
	char err_msg[256] = "";
	struct kv_pair pairs[MAX_KV_PAIRS];
	int npairs = 0;
	struct mem_info mi;
	struct sock_probe probes[5];

	int rc = discsys_hello_snapshot(sock, timeout_ms, false, NULL, NULL,
					state_line, sizeof(state_line),
					err_msg, sizeof(err_msg));
	if (state_line[0])
		npairs = parse_kv_line(state_line, pairs, MAX_KV_PAIRS);

	read_mem_info(&mi);
	probe_unix(&probes[0], "discsys", sock);
	probe_unix(&probes[1], "discd", DISCD_SOCK);
	probe_unix(&probes[2], "discui", DISCUI_SOCK);
	probe_unix(&probes[3], "discrtp", DISCRTP_SOCK);
	probe_mpd(&probes[4]);

	if (as_json) {
		fputs("{\"schema\":\"soranectl.status.v1\",\"exit_status\":", stdout);
		json_str(status_name(rc));
		fputs(",\"exit_code\":", stdout);
		printf("%d", rc);
		fputs(",\"hello_mode\":\"plain\"", stdout);

		fputs(",\"discsys\":{\"connected\":", stdout);
		fputs((rc == EXIT_DONE || rc == EXIT_PARTIAL) ? "true" : "false", stdout);
		fputs(",\"sock\":", stdout);
		json_str(sock);
		if (err_msg[0]) {
			fputs(",\"error\":", stdout);
			json_str(err_msg);
		}
		fputs(",\"state\":{", stdout);
		for (int i = 0; i < npairs; i++) {
			if (i > 0)
				putchar(',');
			json_str(pairs[i].key);
			putchar(':');
			json_str(pairs[i].val);
		}
		fputs("}}", stdout);

		fputs(",\"sockets\":{", stdout);
		for (int i = 0; i < 5; i++) {
			if (i > 0)
				putchar(',');
			json_str(probes[i].name);
			fputs(":{\"path\":", stdout);
			json_str(probes[i].path);
			printf(",\"exists\":%s,\"reachable\":%s}",
			       probes[i].exists ? "true" : "false",
			       probes[i].reachable ? "true" : "false");
		}
		putchar('}');

		fputs(",\"memory\":{\"available\":", stdout);
		fputs(mi.available ? "true" : "false", stdout);
		fputs(",\"budget\":", stdout);
		json_str(mem_budget_verdict(&mi));
		if (mi.available) {
			printf(",\"mem_total_kb\":%lu,\"mem_free_kb\":%lu,"
			       "\"mem_available_kb\":%lu,\"buffers_kb\":%lu,"
			       "\"cached_kb\":%lu,\"swap_total_kb\":%lu,"
			       "\"pagetype_available\":%s,\"high_atomic_kb\":%lu,"
			       "\"high_atomic_warn_kb\":%lu,\"high_atomic_warning\":%s,"
			       "\"usable_kb\":%lu,\"usable_est_kb\":%lu,"
			       "\"reserve_min_kb\":%lu,\"idle_target_kb\":%lu",
			       mi.total_kb, mi.free_kb, mi.mem_avail_kb,
			       mi.buffers_kb, mi.cached_kb, mi.swap_total_kb,
			       mi.pagetype_available ? "true" : "false",
			       mi.high_atomic_kb,
			       HIGH_ATOMIC_WARN_KB,
			       mi.high_atomic_warn ? "true" : "false",
			       mi.usable_kb, mi.usable_est_kb,
			       MEM_CRIT_KB, MEM_WARN_KB);
		}
		putchar('}');

		fputs(",\"paths\":{\"run_dir\":", stdout);
		json_str(env_or_def("DISC_RUN_DIR", "/run"));
		fputs(",\"data_dir\":", stdout);
		json_str(env_or_def("DISC_DATA_DIR", "/usr/data/discfw"));
		fputs(",\"share_dir\":", stdout);
		json_str(env_or_def("DISC_SHARE_DIR", "/usr/share/discfw"));
		fputs(",\"libexec_dir\":", stdout);
		json_str(env_or_def("DISC_LIBEXEC_DIR", "/usr/libexec/discfw"));
		fputs(",\"music_root\":", stdout);
		json_str(disc_music_root());
		fputs(",\"boot_mode\":", stdout);
		json_str(disc_boot_mode());
		fputs(",\"missing\":", stdout);
		json_str(kv_find(pairs, npairs, "missing", disc_missing()));
		fputs("}}\n", stdout);
		return rc;
	}

	printf("status: %s (%d)\n", status_name(rc), rc);
	printf("hello_mode: plain (safe, non-UI)\n");
	if (err_msg[0])
		printf("discsys_error: %s\n", err_msg);
	if (npairs > 0) {
		printf("discsys: connected (%s)\n", sock);
		printf("  mode=%s screen=%s locked=%s vol=%s out=%s jack=%s mpd=%s sleep=%s\n",
		       kv_find(pairs, npairs, "mode", "?"),
		       kv_find(pairs, npairs, "screen", "?"),
		       kv_find(pairs, npairs, "locked", "?"),
		       kv_find(pairs, npairs, "vol", "?"),
		       kv_find(pairs, npairs, "out", "?"),
		       kv_find(pairs, npairs, "jack", "?"),
		       kv_find(pairs, npairs, "mpd", "?"),
		       kv_find(pairs, npairs, "sleep", "?"));
		const char *miss = kv_find(pairs, npairs, "missing", "");
		if (*miss)
			printf("  missing=%s\n", miss);
	}
	puts("sockets:");
	for (int i = 0; i < 5; i++) {
		printf("  %-8s %-30s %s\n", probes[i].name, probes[i].path,
		       probes[i].reachable ? "reachable" : (probes[i].exists ? "refused/error" : "absent"));
	}
	if (mi.available) {
		printf("memory: total=%lu KiB avail=%lu KiB free=%lu KiB cached=%lu KiB swap=%lu KiB budget=%s\n",
		       mi.total_kb, mi.mem_avail_kb, mi.free_kb, mi.cached_kb, mi.swap_total_kb,
		       mem_budget_verdict(&mi));
		if (mi.pagetype_available)
			printf("  HighAtomic=%lu KiB usable_kb=%lu KiB%s\n",
			       mi.high_atomic_kb, mi.usable_kb,
			       mi.high_atomic_warn ? " [WARN]" : "");
	} else {
		puts("memory: unavailable (/proc/meminfo not readable) budget=unknown");
	}
	return rc;
}

static void print_env_row(const char *name, const char *def)
{
	const char *v = getenv(name);

	if (v && *v)
		printf("  %-18s = %s (override; default %s)\n", name, v, def);
	else
		printf("  %-18s = %s (default)\n", name, def);
}

static int cmd_doctor(const char *sock, int timeout_ms)
{
	struct sock_probe probes[5];
	struct mem_info mi;
	int warnings = 0;
	int failures = 0;

	puts("== soranectl doctor ==");
	puts("env overrides:");
	print_env_row("DISC_RUN_DIR", "/run");
	print_env_row("DISC_DATA_DIR", "/usr/data/discfw");
	print_env_row("DISC_SHARE_DIR", "/usr/share/discfw");
	print_env_row("DISC_LIBEXEC_DIR", "/usr/libexec/discfw");
	print_env_row("DISC_MUSIC_ROOT", "/media/sd");
	print_env_row("DISC_FAKE_HW", "0");
	print_env_row("MPD_HOST", "(unix MPD_SOCK)");
	print_env_row("MPD_PORT", "6600");

	puts("sockets:");
	probe_unix(&probes[0], "discsys", sock);
	probe_unix(&probes[1], "discd", DISCD_SOCK);
	probe_unix(&probes[2], "discui", DISCUI_SOCK);
	probe_unix(&probes[3], "discrtp", DISCRTP_SOCK);
	probe_mpd(&probes[4]);
	for (int i = 0; i < 5; i++) {
		const char *tag = probes[i].reachable ? "OK" : (probes[i].exists ? "FAIL" : "MISSING");
		printf("  %-8s %-30s [%s]", probes[i].name, probes[i].path, tag);
		if (!probes[i].reachable && probes[i].err)
			printf(" (%s)", strerror(probes[i].err));
		putchar('\n');
	}
	if (!probes[0].reachable)
		failures++;
	if (!probes[1].reachable)
		warnings++; /* discd is absent under --fake-hw */
	if (!probes[4].reachable)
		warnings++;

	puts("discsys handshake (plain hello):");
	char state_line[LINE_BUF_CAP] = "";
	char err_msg[256] = "";
	int hrc = discsys_hello_snapshot(sock, timeout_ms, false, NULL, NULL,
					 state_line, sizeof(state_line),
					 err_msg, sizeof(err_msg));
	if (hrc == EXIT_DONE) {
		struct kv_pair pairs[MAX_KV_PAIRS];
		int npairs = parse_kv_line(state_line, pairs, MAX_KV_PAIRS);
		printf("  OK mode=%s mpd=%s missing=%s\n",
		       kv_find(pairs, npairs, "mode", "?"),
		       kv_find(pairs, npairs, "mpd", "?"),
		       kv_find(pairs, npairs, "missing", "(none)"));
		if (strcmp(kv_find(pairs, npairs, "mpd", "0"), "1") != 0)
			warnings++;
	} else if (hrc == EXIT_UNKNOWN) {
		printf("  UNKNOWN (%s)\n", err_msg);
		return EXIT_UNKNOWN;
	} else if (hrc == EXIT_PARTIAL) {
		printf("  PARTIAL (%s)\n", err_msg);
		warnings++;
	} else {
		printf("  FAIL (%s)\n", err_msg);
		failures++;
	}

	puts("paths:");
	const char *data_dir = env_or_def("DISC_DATA_DIR", "/usr/data/discfw");
	if (access(data_dir, R_OK) == 0) {
		printf("  data_dir  %-26s [OK readable]\n", data_dir);
	} else {
		printf("  data_dir  %-26s [FAIL %s]\n", data_dir, strerror(errno));
		failures++;
	}
	const char *music_root = disc_music_root();
	if (access(music_root, R_OK) == 0) {
		struct statvfs sv;
		if (statvfs(music_root, &sv) == 0) {
			unsigned long long free_mb =
				((unsigned long long)sv.f_bavail * (unsigned long long)sv.f_frsize) / (1024ULL * 1024ULL);
			printf("  music_dir %-26s [OK readable, %llu MiB free]\n", music_root, free_mb);
		} else {
			printf("  music_dir %-26s [OK readable]\n", music_root);
		}
	} else {
		printf("  music_dir %-26s [WARN %s]\n", music_root, strerror(errno));
		warnings++;
	}

	puts("memory:");
	read_mem_info(&mi);
	const char *budget = mem_budget_verdict(&mi);
	if (!mi.available) {
		printf("  /proc/meminfo unavailable (non-Linux host?) budget=%s\n", budget);
		warnings++;
	} else {
		printf("  MemTotal=%lu KiB MemAvailable=%lu KiB SwapTotal=%lu KiB budget=%s\n",
		       mi.total_kb, mi.mem_avail_kb, mi.swap_total_kb, budget);
		if (mi.pagetype_available) {
			printf("  HighAtomic=%lu KiB usable_kb=%lu KiB\n",
			       mi.high_atomic_kb, mi.usable_kb);
			if (mi.high_atomic_warn) {
				printf("  WARN: HighAtomic reservation is %lu KiB (>= %lu KiB); kernel may hold memory unavailable to userspace\n",
				       mi.high_atomic_kb, HIGH_ATOMIC_WARN_KB);
				warnings++;
			}
		} else {
			puts("  /proc/pagetypeinfo unavailable or no HighAtomic line");
		}
		if (mi.usable_kb < MEM_CRIT_KB) {
			printf("  CRITICAL: usable memory %lu KiB < %lu KiB reserve floor (membudget.h)\n",
			       mi.usable_kb, MEM_CRIT_KB);
			warnings++;
		} else if (mi.usable_kb < MEM_WARN_KB) {
			printf("  WARN: usable memory %lu KiB < %lu KiB idle target\n",
			       mi.usable_kb, MEM_WARN_KB);
			warnings++;
		} else {
			printf("  OK: usable memory %lu KiB >= %lu KiB idle target\n",
			       mi.usable_kb, MEM_WARN_KB);
		}
	}

	int rc = failures ? EXIT_FAILED : (warnings ? EXIT_PARTIAL : EXIT_DONE);
	printf("result: %s (%d) failures=%d warnings=%d\n", status_name(rc), rc, failures, warnings);
	return rc;
}

static int cmd_watch(const char *sock, int timeout_ms)
{
	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_sig;
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);

	int fd = unix_connect(sock, timeout_ms);
	if (fd < 0) {
		fprintf(stderr, "soranectl watch: connect %s: %s\n", sock, strerror(errno));
		return EXIT_FAILED;
	}

	int sr = send_all(fd, "hello\n", 6, timeout_ms);
	if (sr != EXIT_DONE) {
		fprintf(stderr, "soranectl watch: send hello failed: %s\n", strerror(errno));
		close(fd);
		return sr;
	}

	struct line_reader lr;
	lr_init(&lr, fd);
	char line[LINE_BUF_CAP];
	bool saw_ok = false;

	while (!g_stop) {
		int rr = lr_readline(&lr, line, sizeof(line), 0);
		if (g_stop)
			break;
		if (rr == 0)
			continue;
		if (rr < 0) {
			close(fd);
			fprintf(stderr, "soranectl watch: disconnected\n");
			return saw_ok ? EXIT_UNKNOWN : EXIT_FAILED;
		}
		if (!strcmp(line, "ok") || !strncmp(line, "ok ", 3)) {
			saw_ok = true;
			continue;
		}
		if (!strncmp(line, "err", 3)) {
			fprintf(stderr, "soranectl watch: %s\n", line);
			close(fd);
			return EXIT_FAILED;
		}
		if (line[0] == '!') {
			struct timespec ts;
			mono_timespec(&ts);
			printf("[%ld.%03ld] %s\n", (long)ts.tv_sec, ts.tv_nsec / 1000000L, line);
			fflush(stdout);
		}
	}

	close(fd);
	return EXIT_DONE;
}

struct schema_summary {
	int total;
	int n_bool;
	int n_int;
	int n_enum;
	int n_str;
	int n_needs;
	char needs_keys[64][64];
	char needs_expr[64][64];
};

static int cmd_caps(const char *sock, int timeout_ms, bool as_json)
{
	static const char *const modes[] = { "player", "storage", "usbdac", "btrx", "airplay", "rtp" };
	int fd = -1;
	struct line_reader lr;
	char state_line[LINE_BUF_CAP] = "";
	char err_msg[256] = "";
	struct kv_pair pairs[MAX_KV_PAIRS];
	int npairs = 0;

	int rc = discsys_hello_snapshot(sock, timeout_ms, true, &fd, &lr,
					state_line, sizeof(state_line),
					err_msg, sizeof(err_msg));
	if (rc == EXIT_FAILED || rc == EXIT_UNKNOWN) {
		if (as_json) {
			fputs("{\"schema\":\"soranectl.caps.v1\",\"exit_status\":", stdout);
			json_str(status_name(rc));
			printf(",\"exit_code\":%d,\"error\":", rc);
			json_str(err_msg);
			puts("}");
		} else {
			fprintf(stderr, "soranectl caps: %s (%s)\n", status_name(rc), err_msg);
		}
		return rc;
	}

	if (state_line[0])
		npairs = parse_kv_line(state_line, pairs, MAX_KV_PAIRS);

	const char *mode = kv_find(pairs, npairs, "mode", disc_boot_mode());
	const char *missing = kv_find(pairs, npairs, "missing", disc_missing());
	bool mpd_up = strcmp(kv_find(pairs, npairs, "mpd", "0"), "1") == 0;

	struct schema_summary sum;
	memset(&sum, 0, sizeof(sum));
	if (fd < 0) {
		rc = EXIT_PARTIAL;
	} else {
		int sr = send_all(fd, "schema\n", 7, timeout_ms);
		if (sr != EXIT_DONE) {
			close(fd);
			rc = EXIT_PARTIAL;
		} else {
			int64_t deadline = mono_ms() + timeout_ms;
			char line[LINE_BUF_CAP];
			bool done = false;
			while (!done) {
				int rr = lr_readline(&lr, line, sizeof(line), deadline);
				if (rr <= 0) {
					rc = EXIT_PARTIAL;
					break;
				}
				if (line[0] == '!')
					continue;
				if (!strcmp(line, "ok") || !strncmp(line, "ok ", 3)) {
					done = true;
					break;
				}
				if (!strncmp(line, "err", 3)) {
					rc = EXIT_PARTIAL;
					break;
				}
				if (line[0] == '=') {
					char type[16] = "", key[64] = "", needs[64] = "";
					kv_get(line, "type", type, sizeof(type));
					kv_get(line, "key", key, sizeof(key));
					kv_get(line, "needs", needs, sizeof(needs));
					sum.total++;
					if (!strcmp(type, "bool")) sum.n_bool++;
					else if (!strcmp(type, "int")) sum.n_int++;
					else if (!strcmp(type, "enum")) sum.n_enum++;
					else if (!strcmp(type, "str")) sum.n_str++;
					if (needs[0] && sum.n_needs < 64) {
						snprintf(sum.needs_keys[sum.n_needs], sizeof(sum.needs_keys[0]), "%s", key);
						snprintf(sum.needs_expr[sum.n_needs], sizeof(sum.needs_expr[0]), "%s", needs);
						sum.n_needs++;
					}
				}
			}
			close(fd);
		}
	}

	if (as_json) {
		fputs("{\"schema\":\"soranectl.caps.v1\",\"exit_status\":", stdout);
		json_str(status_name(rc));
		printf(",\"exit_code\":%d,\"mode\":", rc);
		json_str(mode);
		fputs(",\"missing\":", stdout);
		json_str(missing);
		printf(",\"mpd_connected\":%s,\"modes\":{", mpd_up ? "true" : "false");
		for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
			if (i > 0)
				putchar(',');
			json_str(modes[i]);
			printf(":%s", feature_available(missing, modes[i]) ? "true" : "false");
		}
		printf("},\"settings_schema\":{\"total\":%d,\"bool\":%d,\"int\":%d,\"enum\":%d,\"str\":%d,\"conditional\":%d}}\n",
		       sum.total, sum.n_bool, sum.n_int, sum.n_enum, sum.n_str, sum.n_needs);
		return rc;
	}

	printf("mode: %s\n", mode);
	printf("missing: %s\n", *missing ? missing : "(none)");
	printf("mpd_connected: %s\n", mpd_up ? "yes" : "no");
	puts("modes:");
	for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
		bool avail = feature_available(missing, modes[i]);
		printf("  %-10s %s%s\n", modes[i],
		       avail ? "available" : "unavailable (in missing list)",
		       !strcmp(modes[i], mode) ? " [active]" : "");
	}
	printf("settings_schema: total=%d (bool=%d int=%d enum=%d str=%d conditional=%d)\n",
	       sum.total, sum.n_bool, sum.n_int, sum.n_enum, sum.n_str, sum.n_needs);
	for (int i = 0; i < sum.n_needs; i++)
		printf("  conditional: %-28s needs=%s\n", sum.needs_keys[i], sum.needs_expr[i]);
	return rc;
}

static int cmd_backup(const char *sock, int timeout_ms, bool as_json,
		      const char *verb, const char *arg)
{
	int fd = -1;
	struct line_reader lr;
	char err_msg[256] = "";
	char req[256];
	int rc;

	if (!verb || !*verb) {
		fprintf(stderr, "usage: soranectl backup <create|list|verify <ts>|restore <ts>|export> [--json]\n");
		return EXIT_FAILED;
	}
	if ((!strcmp(verb, "verify") || !strcmp(verb, "restore")) && (!arg || !*arg)) {
		fprintf(stderr, "soranectl backup %s: missing timestamp\n", verb);
		return EXIT_FAILED;
	}

	rc = discsys_hello_snapshot(sock, timeout_ms, true, &fd, &lr,
				    NULL, 0, err_msg, sizeof(err_msg));
	if (rc != EXIT_DONE && rc != EXIT_PARTIAL) {
		if (as_json) {
			fputs("{\"schema\":\"soranectl.backup.v1\",\"status\":", stdout);
			json_str(rc == EXIT_UNKNOWN ? "UNKNOWN" : "UNAVAILABLE");
			printf(",\"exit_code\":%d,\"error\":", rc);
			json_str(err_msg);
			puts("}");
		} else {
			fprintf(stderr, "soranectl backup: %s (%s)\n", status_name(rc), err_msg);
		}
		return rc;
	}

	if (arg && *arg)
		snprintf(req, sizeof(req), "backup %s %s\n", verb, arg);
	else
		snprintf(req, sizeof(req), "backup %s\n", verb);

	int sr = send_all(fd, req, strlen(req), timeout_ms);
	if (sr != EXIT_DONE) {
		close(fd);
		if (as_json) {
			fputs("{\"schema\":\"soranectl.backup.v1\",\"status\":\"UNKNOWN\",\"exit_code\":2}\n", stdout);
		} else {
			fprintf(stderr, "soranectl backup: send failed\n");
		}
		return EXIT_UNKNOWN;
	}

	int64_t deadline = mono_ms() + timeout_ms;
	char line[LINE_BUF_CAP];
	char rows[64][LINE_BUF_CAP];
	int n_rows = 0;
	char outcome[32] = "UNKNOWN";
	char reply_msg[256] = "";
	int exit_rc = EXIT_UNKNOWN;

	for (;;) {
		int rr = lr_readline(&lr, line, sizeof(line), deadline);
		if (rr <= 0) {
			exit_rc = EXIT_UNKNOWN;
			snprintf(outcome, sizeof(outcome), "UNKNOWN");
			snprintf(reply_msg, sizeof(reply_msg), "timeout or disconnect");
			break;
		}
		if (line[0] == '!')
			continue;
		if (line[0] == '=') {
			if (n_rows < 64)
				snprintf(rows[n_rows++], sizeof(rows[0]), "%s", line);
			continue;
		}
		if (!strcmp(line, "ok") || !strncmp(line, "ok ", 3)) {
			struct kv_pair pairs[MAX_KV_PAIRS];
			int np = parse_kv_line(line, pairs, MAX_KV_PAIRS);
			snprintf(outcome, sizeof(outcome), "%s", kv_find(pairs, np, "status", "DONE"));
			exit_rc = !strcmp(outcome, "PARTIAL") ? EXIT_PARTIAL : EXIT_DONE;
			break;
		}
		if (!strncmp(line, "err", 3)) {
			struct kv_pair pairs[MAX_KV_PAIRS];
			int np = parse_kv_line(line, pairs, MAX_KV_PAIRS);
			snprintf(outcome, sizeof(outcome), "%s", kv_find(pairs, np, "status", "FAILED"));
			snprintf(reply_msg, sizeof(reply_msg), "%s", kv_find(pairs, np, "msg", line));
			exit_rc = EXIT_FAILED;
			break;
		}
	}
	close(fd);

	if (as_json) {
		fputs("{\"schema\":\"soranectl.backup.v1\",\"command\":", stdout);
		json_str(verb);
		fputs(",\"status\":", stdout);
		json_str(outcome);
		printf(",\"exit_code\":%d", exit_rc);
		if (reply_msg[0]) {
			fputs(",\"error\":", stdout);
			json_str(reply_msg);
		}
		fputs(",\"items\":[", stdout);
		for (int i = 0; i < n_rows; i++) {
			struct kv_pair pairs[MAX_KV_PAIRS];
			int np = parse_kv_line(rows[i], pairs, MAX_KV_PAIRS);
			if (i > 0)
				putchar(',');
			putchar('{');
			for (int j = 0; j < np; j++) {
				if (j > 0)
					putchar(',');
				json_str(pairs[j].key);
				putchar(':');
				json_str(pairs[j].val);
			}
			putchar('}');
		}
		puts("]}");
		return exit_rc;
	}

	for (int i = 0; i < n_rows; i++)
		puts(rows[i] + (rows[i][1] == ' ' ? 2 : 1));
	if (exit_rc != EXIT_DONE && reply_msg[0])
		fprintf(stderr, "soranectl backup %s: %s (%s)\n", verb, outcome, reply_msg);
	else if (!n_rows)
		printf("%s\n", outcome);
	return exit_rc;
}


static int outcome_to_exit(const char *outcome)
{
	if (!outcome || !*outcome)
		return EXIT_DONE;
	if (!strcmp(outcome, "DONE"))
		return EXIT_DONE;
	if (!strcmp(outcome, "PARTIAL"))
		return EXIT_PARTIAL;
	return EXIT_FAILED;
}

static int cmd_diag(const char *sock, int timeout_ms, bool as_json, bool do_export)
{
	int fd = -1;
	struct line_reader lr;
	char state_line[LINE_BUF_CAP] = "";
	char err_msg[256] = "";
	const char *req = do_export ? "diag export\n" : "diag\n";
	size_t req_len = strlen(req);

	int rc = discsys_hello_snapshot(sock, timeout_ms, true, &fd, &lr,
					state_line, sizeof(state_line),
					err_msg, sizeof(err_msg));
	if (rc == EXIT_FAILED || rc == EXIT_UNKNOWN || fd < 0) {
		if (fd >= 0)
			close(fd);
		if (as_json) {
			fputs("{\"schema\":\"soranectl.diag.v1\",\"exit_status\":", stdout);
			json_str(status_name(rc));
			printf(",\"exit_code\":%d,\"error\":", rc);
			json_str(err_msg[0] ? err_msg : "discsys unavailable");
			puts("}");
		} else {
			fprintf(stderr, "soranectl diag: %s (%s)\n",
				status_name(rc), err_msg[0] ? err_msg : "discsys unavailable");
		}
		return rc == EXIT_UNKNOWN ? EXIT_UNKNOWN : EXIT_FAILED;
	}

	int sr = send_all(fd, req, req_len, timeout_ms);
	if (sr != EXIT_DONE) {
		close(fd);
		if (as_json) {
			fputs("{\"schema\":\"soranectl.diag.v1\",\"exit_status\":", stdout);
			json_str(status_name(sr));
			printf(",\"exit_code\":%d,\"error\":\"send diag failed\"}\n", sr);
		} else {
			fprintf(stderr, "soranectl diag: send failed\n");
		}
		return sr;
	}

	struct kv_pair fw[MAX_KV_PAIRS], mem[MAX_KV_PAIRS], rss[MAX_KV_PAIRS];
	struct kv_pair storage[MAX_KV_PAIRS], bat[MAX_KV_PAIRS], svc[MAX_KV_PAIRS];
	struct kv_pair exp_pairs[MAX_KV_PAIRS];
	int n_fw = 0, n_mem = 0, n_rss = 0, n_storage = 0, n_bat = 0, n_svc = 0, n_exp = 0;
	char warns[24][256];
	int n_warns = 0;
	char outcome[24] = "DONE";
	char line[LINE_BUF_CAP];
	int64_t deadline = mono_ms() + timeout_ms;
	int out_rc = EXIT_DONE;

	for (;;) {
		int rr = lr_readline(&lr, line, sizeof(line), deadline);
		if (rr == 0) {
			out_rc = EXIT_UNKNOWN;
			snprintf(err_msg, sizeof(err_msg), "timed out waiting for diag reply");
			break;
		}
		if (rr < 0) {
			out_rc = EXIT_UNKNOWN;
			snprintf(err_msg, sizeof(err_msg), "connection closed during diag");
			break;
		}
		if (line[0] == '!')
			continue;
		if (!strcmp(line, "ok") || !strncmp(line, "ok ", 3)) {
			if (!kv_get(line, "outcome", outcome, sizeof(outcome)))
				snprintf(outcome, sizeof(outcome), "DONE");
			out_rc = outcome_to_exit(outcome);
			break;
		}
		if (!strncmp(line, "err", 3)) {
			if (!kv_get(line, "outcome", outcome, sizeof(outcome)))
				snprintf(outcome, sizeof(outcome), "FAILED");
			if (!kv_get(line, "msg", err_msg, sizeof(err_msg)))
				snprintf(err_msg, sizeof(err_msg), "%s", line);
			out_rc = outcome_to_exit(outcome);
			break;
		}
		if (!strncmp(line, "= fw ", 5))
			n_fw = parse_kv_line(line + 2, fw, MAX_KV_PAIRS);
		else if (!strncmp(line, "= mem ", 6))
			n_mem = parse_kv_line(line + 2, mem, MAX_KV_PAIRS);
		else if (!strncmp(line, "= rss ", 6))
			n_rss = parse_kv_line(line + 2, rss, MAX_KV_PAIRS);
		else if (!strncmp(line, "= storage ", 10))
			n_storage = parse_kv_line(line + 2, storage, MAX_KV_PAIRS);
		else if (!strncmp(line, "= bat ", 6))
			n_bat = parse_kv_line(line + 2, bat, MAX_KV_PAIRS);
		else if (!strncmp(line, "= svc ", 6))
			n_svc = parse_kv_line(line + 2, svc, MAX_KV_PAIRS);
		else if (!strncmp(line, "= export ", 9))
			n_exp = parse_kv_line(line + 2, exp_pairs, MAX_KV_PAIRS);
		else if (!strncmp(line, "= warn_line ", 12) && n_warns < 24) {
			if (!kv_get(line, "text", warns[n_warns], sizeof(warns[0])))
				warns[n_warns][0] = '\0';
			n_warns++;
		}
	}
	close(fd);

	if (as_json) {
		fputs("{\"schema\":\"soranectl.diag.v1\",\"exit_status\":", stdout);
		json_str(status_name(out_rc));
		printf(",\"exit_code\":%d,\"outcome\":", out_rc);
		json_str(outcome);
		if (err_msg[0]) {
			fputs(",\"error\":", stdout);
			json_str(err_msg);
		}
		if (do_export) {
			fputs(",\"export\":{", stdout);
			for (int i = 0; i < n_exp; i++) {
				if (i > 0)
					putchar(',');
				json_str(exp_pairs[i].key);
				putchar(':');
				json_str(exp_pairs[i].val);
			}
			putchar('}');
		} else {
			struct { const char *name; struct kv_pair *p; int n; } secs[] = {
				{ "fw", fw, n_fw }, { "mem", mem, n_mem }, { "rss", rss, n_rss },
				{ "storage", storage, n_storage }, { "bat", bat, n_bat }, { "svc", svc, n_svc }
			};
			for (size_t s = 0; s < sizeof(secs) / sizeof(secs[0]); s++) {
				printf(",\"%s\":{", secs[s].name);
				for (int i = 0; i < secs[s].n; i++) {
					if (i > 0)
						putchar(',');
					json_str(secs[s].p[i].key);
					putchar(':');
					json_str(secs[s].p[i].val);
				}
				putchar('}');
			}
			fputs(",\"warnings\":[", stdout);
			for (int i = 0; i < n_warns; i++) {
				if (i > 0)
					putchar(',');
				json_str(warns[i]);
			}
			putchar(']');
		}
		puts("}");
		return out_rc;
	}

	if (out_rc == EXIT_FAILED || out_rc == EXIT_UNKNOWN) {
		fprintf(stderr, "soranectl diag: %s (%s)\n", outcome, err_msg[0] ? err_msg : "error");
		return out_rc;
	}
	if (do_export) {
		printf("export: %s (%s, %s bytes)\n",
		       kv_find(exp_pairs, n_exp, "path", "?"),
		       outcome,
		       kv_find(exp_pairs, n_exp, "bytes", "0"));
		return out_rc;
	}

	printf("outcome: %s\n", outcome);
	printf("fw: version=%s kernel=%s mode=%s uptime=%ss\n",
	       kv_find(fw, n_fw, "version", "?"),
	       kv_find(fw, n_fw, "kernel", "?"),
	       kv_find(fw, n_fw, "mode", "?"),
	       kv_find(fw, n_fw, "uptime_s", "0"));
	printf("battery: valid=%s cap=%s%% mv=%s ma=%s temp_01c=%s state=%s vbus=%s\n",
	       kv_find(bat, n_bat, "valid", "0"),
	       kv_find(bat, n_bat, "cap", "?"),
	       kv_find(bat, n_bat, "mv", "0"),
	       kv_find(bat, n_bat, "ma", "0"),
	       kv_find(bat, n_bat, "temp", "0"),
	       kv_find(bat, n_bat, "state", "?"),
	       kv_find(bat, n_bat, "vbus", "?"));
	printf("memory: total=%s KiB avail=%s KiB usable=%s KiB high_atomic=%s KiB\n",
	       kv_find(mem, n_mem, "total_kb", "0"),
	       kv_find(mem, n_mem, "avail_kb", "0"),
	       kv_find(mem, n_mem, "usable_kb", "0"),
	       kv_find(mem, n_mem, "high_atomic_kb", "0"));
	printf("rss_kb: mpd=%s discd=%s discsys=%s discui=%s\n",
	       kv_find(rss, n_rss, "mpd_kb", "-1"),
	       kv_find(rss, n_rss, "discd_kb", "-1"),
	       kv_find(rss, n_rss, "discsys_kb", "-1"),
	       kv_find(rss, n_rss, "discui_kb", "-1"));
	printf("storage: data=%s/%s KiB free/total  sd_mounted=%s sd=%s/%s KiB free/total\n",
	       kv_find(storage, n_storage, "data_free_kb", "0"),
	       kv_find(storage, n_storage, "data_total_kb", "0"),
	       kv_find(storage, n_storage, "sd_mounted", "0"),
	       kv_find(storage, n_storage, "sd_free_kb", "0"),
	       kv_find(storage, n_storage, "sd_total_kb", "0"));
	printf("services: mpd=%s discd=%s discsys=%s discui=%s wifi=%s bt_on=%s bt_conn=%s\n",
	       kv_find(svc, n_svc, "mpd", "0"),
	       kv_find(svc, n_svc, "discd", "0"),
	       kv_find(svc, n_svc, "discsys", "0"),
	       kv_find(svc, n_svc, "discui", "0"),
	       kv_find(svc, n_svc, "wifi", "0"),
	       kv_find(svc, n_svc, "bt_enabled", "0"),
	       kv_find(svc, n_svc, "bt_connected", "0"));
	printf("warnings: %d\n", n_warns);
	for (int i = 0; i < n_warns; i++)
		printf("  - %s\n", warns[i]);
	return out_rc;
}

static void usage(void)
{
	fputs("usage: soranectl <status|doctor|watch|caps|backup|diag> [options]\n"
	      "\n"
	      "Diagnostic and backup CLI for Sorane / discfw (always sends plain 'hello',\n"
	      "never 'hello ui', so it cannot hijack the UI role or watchdog).\n"
	      "\n"
	      "Commands:\n"
	      "  status [--json]   Show discsys snapshot, socket reachability, and memory\n"
	      "  doctor            Check sockets, DISC_* overrides, paths, and memory headroom\n"
	      "  watch             Stream '!' events from discsys with monotonic timestamps\n"
	      "  caps [--json]     Print mode/feature capabilities and settings schema summary\n"
	      "  backup <create|list|verify <ts>|restore <ts>|export> [--json]\n"
	      "  diag [--json] [--export]  Show secret-free telemetry or export bug report to SD\n"
	      "  listen month YYYY-MM | day YYYY-MM-DD | clear YYYY-MM|all\n"
	      "  scrobble <status|flush|clear|reload> [--json]\n"
	      "\n"
	      "Options:\n"
	      "  --sock PATH       Override discsys socket path (default: $DISC_RUN_DIR/discsys.sock)\n"
	      "  --timeout MS      Request timeout in milliseconds (default: 3000)\n"
	      "  --json            Emit JSON output (status, caps, backup, diag)\n"
	      "  --export          Export secret-free bug report to SD card (diag)\n"
	      "\n"
	      "Exit codes: 0=DONE  1=FAILED  2=UNKNOWN  3=PARTIAL\n",
	      stderr);
}

int main(int argc, char **argv)
{
	const char *cmd = NULL;
	const char *sock = DEFAULT_SYS_SOCK;
	int timeout_ms = DEFAULT_TIMEOUT_MS;
	bool as_json = false;
	const char *pos[4] = { NULL, NULL, NULL, NULL };
	int n_pos = 0;
	bool do_export = false;

	if (argc < 2) {
		usage();
		return EXIT_FAILED;
	}
	cmd = argv[1];
	if (!strcmp(cmd, "listen"))
		return listen_command(argc - 2, argv + 2);
	if (!strcmp(cmd, "scrobble"))
		return scrobble_command(argc - 2, argv + 2, sock, timeout_ms);
	if (!strcmp(cmd, "-h") || !strcmp(cmd, "--help") || !strcmp(cmd, "help")) {
		usage();
		return EXIT_DONE;
	}

	for (int i = 2; i < argc; i++) {
		if (!strcmp(argv[i], "--json")) {
			as_json = true;
		} else if (!strcmp(argv[i], "--export")) {
			do_export = true;
		} else if (!strcmp(argv[i], "--sock") && i + 1 < argc) {
			sock = argv[++i];
		} else if (!strcmp(argv[i], "--timeout") && i + 1 < argc) {
			timeout_ms = atoi(argv[++i]);
			if (timeout_ms < 50)
				timeout_ms = 50;
		} else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
			usage();
			return EXIT_DONE;
		} else if (!strcmp(cmd, "backup") && argv[i][0] != '-' && n_pos < 4) {
			pos[n_pos++] = argv[i];
		} else {
			fprintf(stderr, "soranectl: unknown option '%s'\n", argv[i]);
			usage();
			return EXIT_FAILED;
		}
	}

	if (!strcmp(cmd, "status"))
		return cmd_status(sock, timeout_ms, as_json);
	if (!strcmp(cmd, "doctor"))
		return cmd_doctor(sock, timeout_ms);
	if (!strcmp(cmd, "watch"))
		return cmd_watch(sock, timeout_ms);
	if (!strcmp(cmd, "caps"))
		return cmd_caps(sock, timeout_ms, as_json);
	if (!strcmp(cmd, "backup"))
		return cmd_backup(sock, timeout_ms, as_json, pos[0], pos[1]);
	if (!strcmp(cmd, "diag"))
		return cmd_diag(sock, timeout_ms, as_json, do_export);

	fprintf(stderr, "soranectl: unknown command '%s'\n", cmd);
	usage();
	return EXIT_FAILED;
}
