#include <disc/fs.h>

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void disc_sync_dir(const char *dir)
{
	int fd = open(dir, O_RDONLY | O_DIRECTORY);

	if (fd >= 0) {
		(void)fsync(fd);
		close(fd);
	}
}

void disc_sync_parent(const char *path)
{
	const char *slash = strrchr(path, '/');
	char *dir;

	if (!slash) {
		disc_sync_dir(".");
		return;
	}
	dir = strndup(path, slash == path ? 1 : (size_t)(slash - path));
	if (dir) {
		disc_sync_dir(dir);
		free(dir);
	}
}

bool disc_finish_atomic(FILE *f, const char *tmp, const char *path, bool ok)
{
	if (fflush(f) || fsync(fileno(f)))
		ok = false;
	if (fclose(f))
		ok = false;
	if (!ok || rename(tmp, path)) {
		unlink(tmp);
		return false;
	}
	disc_sync_parent(path);
	return true;
}

bool disc_write_atomic(const char *path, const char *text)
{
	size_t n = strlen(path) + 5;
	char *tmp = malloc(n);
	FILE *f;
	bool ok;

	if (!tmp)
		return false;
	snprintf(tmp, n, "%s.new", path);
	f = fopen(tmp, "w");
	if (!f) {
		free(tmp);
		return false;
	}
	ok = disc_finish_atomic(f, tmp, path, fputs(text, f) >= 0);
	free(tmp);
	return ok;
}
