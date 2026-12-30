#include <disc/fs.h>

#include <fcntl.h>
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
