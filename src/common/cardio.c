#include <disc/cardio.h>
#include <disc/paths.h>

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define GATE_WAIT_MS 2000
#define POLL_MS 5

struct mount_id {
	unsigned long id;
	unsigned long maj;
	unsigned long min;
	dev_t dev;
	bool has_id;
};

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int depth;
static int lease_fd = -1;
static char active_root[PATH_MAX];
static char active_gate[PATH_MAX];
static char active_lease[PATH_MAX];
static char active_marker[PATH_MAX];

static bool run_path(char *out, size_t sz, const char *name)
{
	const char *dir = getenv("DISC_RUN_DIR");
	int n = snprintf(out, sz, "%s/%s", dir && *dir ? dir : "/run", name);

	return n > 0 && (size_t)n < sz;
}

static long long now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

static void sleep_ms(long ms)
{
	struct timespec ts = { .tv_sec = ms / 1000, .tv_nsec = (ms % 1000) * 1000000L };

	while (nanosleep(&ts, &ts) < 0 && errno == EINTR)
		;
}

static bool mount_eq(const struct mount_id *a, const struct mount_id *b)
{
	if (a->has_id != b->has_id)
		return false;
	if (a->has_id)
		return a->id == b->id && a->maj == b->maj && a->min == b->min;
	return a->dev == b->dev;
}

static bool unescape_mount(char *out, size_t outsz, const char *in)
{
	size_t o = 0;

	while (*in && o + 1 < outsz) {
		if (in[0] == '\\' && in[1] >= '0' && in[1] <= '7' &&
		    in[2] >= '0' && in[2] <= '7' && in[3] >= '0' && in[3] <= '7') {
			out[o++] = (char)(((in[1] - '0') << 6) | ((in[2] - '0') << 3) | (in[3] - '0'));
			in += 4;
		} else {
			out[o++] = *in++;
		}
	}
	out[o] = 0;
	return !*in;
}

/* Returns 1 if path is a mountpoint (or /proc unavailable, using st_dev), 0 if not, -1 on error. */
static int read_mount(const char *canon, struct mount_id *out)
{
	FILE *f;
	char *line = NULL, mp[PATH_MAX];
	size_t cap = 0;
	int found = 0;

	memset(out, 0, sizeof(*out));
	f = fopen("/proc/self/mountinfo", "re");
	if (!f) {
		struct stat st;

		if (stat(canon, &st) < 0)
			return -1;
		out->dev = st.st_dev;
		out->has_id = false;
		return 1;
	}
	while (getline(&line, &cap, f) >= 0) {
		unsigned long id, maj, min;
		char *p, *end;

		id = strtoul(line, &p, 10);
		if (p == line || *p != ' ')
			continue;
		while (*p == ' ')
			p++;
		(void)strtoul(p, &p, 10);
		if (*p != ' ')
			continue;
		while (*p == ' ')
			p++;
		maj = strtoul(p, &p, 10);
		if (*p != ':')
			continue;
		min = strtoul(p + 1, &p, 10);
		if (*p != ' ')
			continue;
		while (*p == ' ')
			p++;
		p = strchr(p, ' ');
		if (!p)
			continue;
		while (*p == ' ')
			p++;
		end = p;
		while (*end && *end != ' ' && *end != '\n')
			end++;
		*end = 0;
		if (unescape_mount(mp, sizeof(mp), p) && !strcmp(mp, canon)) {
			out->id = id;
			out->maj = maj;
			out->min = min;
			out->has_id = true;
			found = 1;
		}
	}
	free(line);
	fclose(f);
	return found;
}

static int gate_lock(const char *path, int timeout_ms)
{
	int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
	long long deadline;

	if (fd < 0)
		return -1;
	deadline = now_ms() + timeout_ms;
	for (;;) {
		if (flock(fd, LOCK_EX | LOCK_NB) == 0)
			return fd;
		if (errno == EINTR)
			continue;
		if (errno != EWOULDBLOCK && errno != EAGAIN) {
			int err = errno;
			close(fd);
			errno = err;
			return -1;
		}
		if (now_ms() >= deadline) {
			close(fd);
			errno = EBUSY;
			return -1;
		}
		sleep_ms(POLL_MS);
	}
}

static int lease_open(const char *path, int mode)
{
	int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);

	if (fd < 0)
		return -1;
	while (flock(fd, mode | LOCK_NB) < 0) {
		if (errno == EINTR)
			continue;
		int err = errno;
		close(fd);
		errno = err;
		return -1;
	}
	return fd;
}

static int marker_read(const char *path, struct mount_id *out)
{
	char buf[64];
	int fd;
	ssize_t n;
	unsigned long long dev;

	memset(out, 0, sizeof(*out));
	fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return errno == ENOENT ? 0 : -1;
	do {
		n = read(fd, buf, sizeof(buf) - 1);
	} while (n < 0 && errno == EINTR);
	if (n < 0) {
		int err = errno;
		close(fd);
		errno = err;
		return -1;
	}
	close(fd);
	buf[n] = 0;
	if (sscanf(buf, "id %lu %lu:%lu", &out->id, &out->maj, &out->min) == 3) {
		out->has_id = true;
		return 1;
	}
	if (sscanf(buf, "dev %llu", &dev) == 1) {
		out->dev = (dev_t)dev;
		out->has_id = false;
		return 1;
	}
	return 0;
}

static int marker_write(const char *path, const struct mount_id *id)
{
	char tmp[PATH_MAX + 8], buf[64];
	int fd, n, err;
	ssize_t off = 0;

	if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp)) {
		errno = ENAMETOOLONG;
		return -1;
	}
	if (id->has_id)
		n = snprintf(buf, sizeof(buf), "id %lu %lu:%lu\n", id->id, id->maj, id->min);
	else
		n = snprintf(buf, sizeof(buf), "dev %llu\n", (unsigned long long)id->dev);
	if (n < 0 || n >= (int)sizeof(buf)) {
		errno = EOVERFLOW;
		return -1;
	}
	fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
	if (fd < 0)
		return -1;
	while (off < n) {
		ssize_t w = write(fd, buf + off, (size_t)(n - off));
		if (w < 0 && errno == EINTR)
			continue;
		if (w <= 0) {
			err = w < 0 ? errno : EIO;
			close(fd);
			unlink(tmp);
			errno = err;
			return -1;
		}
		off += w;
	}
	if (close(fd) < 0) {
		err = errno;
		unlink(tmp);
		errno = err;
		return -1;
	}
	if (rename(tmp, path) < 0) {
		err = errno;
		unlink(tmp);
		errno = err;
		return -1;
	}
	return 0;
}

static void sync_root(const char *root)
{
	int fd = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);

	if (fd >= 0) {
		int rc = -1;
#ifdef SYS_syncfs
		rc = (int)syscall(SYS_syncfs, fd);
#endif
		close(fd);
		if (!rc)
			return;
	}
	sync();
}

static void restore_ro(const char *root, const char *gate_path, const char *lease_path, const char *marker_path)
{
	static const long backoff_ms[] = { 0, 0, 10, 20, 40, 80, 100 };
	int err = 0;

	for (int attempt = 0; attempt < 7; attempt++) {
		struct mount_id cur, marked;
		struct statvfs v;
		int gate_fd, probe_fd, mr, mk;

		if (backoff_ms[attempt] > 0)
			sleep_ms(backoff_ms[attempt]);
		gate_fd = gate_lock(gate_path, GATE_WAIT_MS);
		if (gate_fd < 0) {
			perror("cardio: lock for restore");
			return;
		}
		probe_fd = lease_open(lease_path, LOCK_EX);
		if (probe_fd < 0) {
			close(gate_fd);
			return;
		}
		mk = marker_read(marker_path, &marked);
		if (mk <= 0) {
			close(probe_fd);
			close(gate_fd);
			return;
		}
		mr = read_mount(root, &cur);
		if (mr == 0 || (mr > 0 && !mount_eq(&cur, &marked))) {
			unlink(marker_path);
			close(probe_fd);
			close(gate_fd);
			return;
		}
		if (mr < 0) {
			if (errno == ENOENT || errno == ENODEV || errno == EIO)
				unlink(marker_path);
			close(probe_fd);
			close(gate_fd);
			return;
		}
		if (statvfs(root, &v) == 0 && (v.f_flag & ST_RDONLY)) {
			unlink(marker_path);
			close(probe_fd);
			close(gate_fd);
			return;
		}
		if (attempt == 0) {
			close(probe_fd);
			close(gate_fd);
			sync_root(root);
			continue;
		}
		if (mount(NULL, root, NULL, MS_REMOUNT | MS_RDONLY, NULL) == 0) {
			unlink(marker_path);
			close(probe_fd);
			close(gate_fd);
			return;
		}
		err = errno;
		if (err == EINVAL || err == ENOENT || err == ENODEV) {
			unlink(marker_path);
			close(probe_fd);
			close(gate_fd);
			return;
		}
		close(probe_fd);
		close(gate_fd);
		if (err != EBUSY)
			break;
		if (attempt == 1)
			sync_root(root);
	}
	if (err)
		fprintf(stderr, "remount read-only: %s\n", strerror(err));
}

bool disc_card_writable(void)
{
	char canon[PATH_MAX], gate_path[PATH_MAX], lease_path[PATH_MAX], marker_path[PATH_MAX];
	struct mount_id cur, marked;
	struct statvfs v;
	int gate_fd = -1, probe_fd = -1, fd = -1, mr, err = 0;

	if (!realpath(disc_music_root(), canon))
		return false;
	if (statvfs(canon, &v) < 0)
		return false;
	mr = read_mount(canon, &cur);
	if (mr < 0)
		return false;
	if (mr == 0 && !(v.f_flag & ST_RDONLY)) {
		errno = 0;
		return false;
	}
	if (mr == 0) {
		errno = ENODEV;
		return false;
	}

	pthread_mutex_lock(&mu);
	if (depth > 0) {
		if (!strcmp(canon, active_root)) {
			depth++;
			pthread_mutex_unlock(&mu);
			errno = 0;
			return true;
		}
		pthread_mutex_unlock(&mu);
		errno = EBUSY;
		return false;
	}
	if (!run_path(gate_path, sizeof(gate_path), "sdcard.gate") ||
	    !run_path(lease_path, sizeof(lease_path), "sdcard.lock") ||
	    !run_path(marker_path, sizeof(marker_path), "sdcard.rw")) {
		pthread_mutex_unlock(&mu);
		errno = ENAMETOOLONG;
		return false;
	}

	gate_fd = gate_lock(gate_path, GATE_WAIT_MS);
	if (gate_fd < 0) {
		err = errno;
		pthread_mutex_unlock(&mu);
		errno = err;
		return false;
	}
	if (statvfs(canon, &v) < 0) {
		err = errno;
		goto fail;
	}
	mr = read_mount(canon, &cur);
	if (mr < 0) {
		err = errno;
		goto fail;
	}
	probe_fd = lease_open(lease_path, LOCK_EX);
	if (probe_fd < 0 && errno != EWOULDBLOCK && errno != EAGAIN) {
		err = errno;
		goto fail;
	}
	if (v.f_flag & ST_RDONLY) {
		if (mr == 0) {
			err = ENODEV;
			goto fail;
		}
		if (marker_write(marker_path, &cur) < 0) {
			err = errno;
			goto fail;
		}
		if (mount(NULL, canon, NULL, MS_REMOUNT, NULL) < 0) {
			err = errno;
			if (probe_fd >= 0)
				unlink(marker_path);
			goto fail;
		}
	} else {
		int mk = marker_read(marker_path, &marked);

		if (mk < 0) {
			err = errno;
			goto fail;
		}
		if (mr == 0 || mk == 0 || !mount_eq(&cur, &marked)) {
			if (probe_fd >= 0 && mk > 0)
				unlink(marker_path);
			if (probe_fd >= 0)
				close(probe_fd);
			close(gate_fd);
			pthread_mutex_unlock(&mu);
			errno = 0;
			return false;
		}
	}
	if (probe_fd >= 0) {
		close(probe_fd);
		probe_fd = -1;
	}
	fd = lease_open(lease_path, LOCK_SH);
	if (fd < 0) {
		err = errno;
		if (v.f_flag & ST_RDONLY) {
			int p = lease_open(lease_path, LOCK_EX);

			if (p >= 0) {
				if (mount(NULL, canon, NULL, MS_REMOUNT | MS_RDONLY, NULL) == 0)
					unlink(marker_path);
				close(p);
			}
		}
		goto fail;
	}
	lease_fd = fd;
	depth = 1;
	snprintf(active_root, sizeof(active_root), "%s", canon);
	snprintf(active_gate, sizeof(active_gate), "%s", gate_path);
	snprintf(active_lease, sizeof(active_lease), "%s", lease_path);
	snprintf(active_marker, sizeof(active_marker), "%s", marker_path);
	close(gate_fd);
	pthread_mutex_unlock(&mu);
	errno = 0;
	return true;

fail:
	if (probe_fd >= 0)
		close(probe_fd);
	if (gate_fd >= 0)
		close(gate_fd);
	pthread_mutex_unlock(&mu);
	errno = err;
	return false;
}

void disc_card_restore(bool remounted)
{
	char root[PATH_MAX], gate_path[PATH_MAX], lease_path[PATH_MAX], marker_path[PATH_MAX];
	int fd, gate_fd, probe_fd;

	if (!remounted)
		return;
	pthread_mutex_lock(&mu);
	if (depth <= 0) {
		pthread_mutex_unlock(&mu);
		return;
	}
	if (--depth > 0) {
		pthread_mutex_unlock(&mu);
		return;
	}
	fd = lease_fd;
	lease_fd = -1;
	snprintf(root, sizeof(root), "%s", active_root);
	snprintf(gate_path, sizeof(gate_path), "%s", active_gate);
	snprintf(lease_path, sizeof(lease_path), "%s", active_lease);
	snprintf(marker_path, sizeof(marker_path), "%s", active_marker);
	active_root[0] = 0;
	pthread_mutex_unlock(&mu);

	gate_fd = gate_lock(gate_path, GATE_WAIT_MS);
	if (fd >= 0)
		close(fd);
	if (gate_fd < 0) {
		perror("cardio: lock for release");
		return;
	}
	probe_fd = lease_open(lease_path, LOCK_EX);
	if (probe_fd < 0) {
		close(gate_fd);
		return;
	}
	close(probe_fd);
	close(gate_fd);
	restore_ro(root, gate_path, lease_path, marker_path);
}
