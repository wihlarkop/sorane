/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SORANE_FILE_SYNC_H
#define SORANE_FILE_SYNC_H

#if !defined(_WIN32)
#  include <fcntl.h>
#  include <stdlib.h>
#  include <string.h>
#  include <unistd.h>
#endif

static inline void sor_dir_sync_parent(const char *path)
{
#if !defined(_WIN32)
	const char *slash = strrchr(path, '/');
	size_t n;
	char *dir;
	int fd;

	if (slash) {
		n = slash == path ? 1u : (size_t)(slash - path);
		dir = (char *)malloc(n + 1u);
		if (!dir)
			return;
		memcpy(dir, path, n);
		dir[n] = '\0';
	} else {
		dir = (char *)malloc(2u);
		if (!dir)
			return;
		dir[0] = '.';
		dir[1] = '\0';
	}
	fd = open(dir, O_RDONLY | O_DIRECTORY);
	if (fd >= 0) {
		(void)fsync(fd);
		close(fd);
	}
	free(dir);
#else
	(void)path;
#endif
}

#endif
