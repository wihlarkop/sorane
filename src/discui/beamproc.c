#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "beamproc.h"
#include "core_types.h"
#include "ui.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

struct beamproc {
	pid_t pid;
	int out, in, len;
	bool stopped, dropping, reading;
	int64_t deadline;
	lv_timer_t *timer;
	struct beamproc_ops ops;
	void *ctx;
	char buf[512];
	char *pending;
	size_t pending_len;
};

static void reap(lv_timer_t *t)
{
	struct beamproc *p = lv_timer_get_user_data(t);
	pid_t r = waitpid(p->pid, NULL, WNOHANG);
	if (r == p->pid || (r < 0 && errno == ECHILD)) {
		lv_timer_delete(t);
		p->timer = NULL;
		if (!p->reading) free(p);
	} else if (mono_ms() >= p->deadline) {
		kill(p->pid, SIGKILL);
	}
}

static void shutdown_proc(struct beamproc *p)
{
	if (p->stopped) return;
	p->stopped = true;
	if (p->out >= 0) { loop_unwatch(p->out); close(p->out); p->out = -1; }
	if (p->in >= 0) { if (p->pending_len) loop_unwatch(p->in); close(p->in); p->in = -1; }
	free(p->pending); p->pending = NULL; p->pending_len = 0;
	kill(p->pid, SIGTERM);
	p->deadline = mono_ms() + 3000;
	lv_timer_resume(p->timer);
}

void beamproc_stop(struct beamproc *p)
{
	if (p) shutdown_proc(p);
}

static void output(int fd, short events, void *ctx)
{
	struct beamproc *p = ctx;
	char data[512];
	ssize_t n;
	(void)events;
	p->reading = true;
	for (;;) {
		n = read(fd, data, sizeof(data));
		if (n < 0 && errno == EINTR) continue;
		if (n <= 0) break;
		for (ssize_t i = 0; i < n; i++) {
			char c = data[i];
			if (c == '\n') {
				if (!p->dropping) {
					char *fields[5], *s;
					int count = 0;
					p->buf[p->len] = 0;
					s = p->buf;
					while ((s = strchr(s, '\t'))) {
						*s++ = 0;
						if (count < 5) fields[count++] = s;
					}
					if (p->ops.line) p->ops.line(p->ctx, p->buf, fields, count);
					if (p->stopped) goto done;
				}
				p->len = 0; p->dropping = false;
			} else if (!p->dropping) {
				if (p->len == 511) p->dropping = true;
				else p->buf[p->len++] = c;
			}
		}
	}
	if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
		shutdown_proc(p);
		if (p->ops.closed) p->ops.closed(p->ctx);
	}
done:
	p->reading = false;
	if (p->stopped && !p->timer) free(p);
}

struct beamproc *beamproc_start(char *const argv[], bool commands, const struct beamproc_ops *ops, void *ctx)
{
	int out[2] = {-1, -1}, in[2] = {-1, -1}, nullfd = -1;
	struct beamproc *p = calloc(1, sizeof(*p));
	const char *path = getenv("DISC_BEAM");
	char **args;
	size_t argc = 1;
	pid_t pid;
	if (!p || !argv) { free(p); return NULL; }
	while (argv[argc]) argc++;
	args = calloc(argc + 2, sizeof(*args));
	if (!args) { free(p); return NULL; }
	if (!path) path = "/usr/bin/discbeam";
	args[0] = (char *)path;
	for (size_t i = 1; i < argc; i++) args[i] = argv[i];
	p->timer = lv_timer_create(reap, 100, p);
	if (!p->timer) goto fail;
	lv_timer_pause(p->timer);
	if (pipe2(out, O_CLOEXEC) || (commands && pipe2(in, O_CLOEXEC)) ||
	    (!commands && (nullfd = open("/dev/null", O_RDONLY | O_CLOEXEC)) < 0) ||
	    fcntl(out[0], F_SETFL, O_NONBLOCK) < 0 ||
	    (commands && fcntl(in[1], F_SETFL, O_NONBLOCK) < 0)) goto fail;
	pid = fork();
	if (pid < 0) goto fail;
	if (!pid) {
		sigset_t mask;
		signal(SIGPIPE, SIG_DFL); signal(SIGTERM, SIG_DFL); signal(SIGINT, SIG_DFL);
		sigemptyset(&mask); sigprocmask(SIG_SETMASK, &mask, NULL);
		if (dup2(out[1], STDOUT_FILENO) < 0 || dup2(commands ? in[0] : nullfd, STDIN_FILENO) < 0) _exit(127);
		execv(path, args);
		_exit(127);
	}
	free(args);
	close(out[1]); if (commands) close(in[0]); else close(nullfd);
	p->pid = pid; p->out = out[0]; p->in = commands ? in[1] : -1;
	if (ops) p->ops = *ops;
	p->ctx = ctx;
	loop_watch(p->out, POLLIN | POLLHUP, output, p);
	return p;
fail:
	for (int i = 0; i < 2; i++) { if (out[i] >= 0) close(out[i]); if (in[i] >= 0) close(in[i]); }
	if (nullfd >= 0) close(nullfd);
	if (p->timer) lv_timer_delete(p->timer);
	free(args); free(p);
	return NULL;
}

static void flush_input(int fd, short events, void *ctx)
{
	struct beamproc *p = ctx;
	sigset_t mask, old, pending;
	struct timespec zero = {0, 0};
	ssize_t n;
	int err;
	bool was_pending;
	(void)events;
	sigemptyset(&mask); sigaddset(&mask, SIGPIPE);
	if (pthread_sigmask(SIG_BLOCK, &mask, &old)) return;
	sigpending(&pending); was_pending = sigismember(&pending, SIGPIPE);
	do { n = write(fd, p->pending, p->pending_len); } while (n < 0 && errno == EINTR);
	err = errno;
	if (n < 0 && errno == EPIPE && !was_pending) sigtimedwait(&mask, NULL, &zero);
	pthread_sigmask(SIG_SETMASK, &old, NULL);
	if (n > 0) {
		p->pending_len -= n;
		memmove(p->pending, p->pending + n, p->pending_len);
	} else if (n < 0 && err != EAGAIN && err != EWOULDBLOCK) {
		p->pending_len = 0;
		loop_unwatch(fd); close(fd); p->in = -1;
	}
	if (!p->pending_len) {
		if (p->in >= 0) loop_unwatch(fd);
		free(p->pending); p->pending = NULL;
	}
}

void beamproc_send(struct beamproc *p, const char *cmd)
{
	char *buf;
	size_t n;
	bool watching;
	if (!p || p->stopped || p->in < 0 || !cmd) return;
	watching = p->pending_len != 0;
	n = strlen(cmd);
	if (n > SIZE_MAX - p->pending_len - 1) return;
	buf = realloc(p->pending, p->pending_len + n + 1);
	if (!buf) return;
	p->pending = buf;
	memcpy(buf + p->pending_len, cmd, n);
	p->pending_len += n;
	buf[p->pending_len++] = '\n';
	if (!watching) loop_watch(p->in, POLLOUT, flush_input, p);
}
