#include "cardio.h"

#include <disc/cardio.h>
#include <disc/paths.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

bool card_present(void)
{
	const char *root = disc_music_root(), *fake = getenv("DISC_MUSIC_ROOT");
	char line[512], dir[256];
	bool found = false;
	FILE *f;

	if (fake && *fake)
		return !access(root, R_OK);
	f = fopen("/proc/self/mounts", "r");
	while (f && !found && fgets(line, sizeof(line), f))
		found = sscanf(line, "%*s %255s", dir) == 1 && !strcmp(dir, root);
	if (f)
		fclose(f);
	return found;
}

bool card_writable(void)
{
	return disc_card_writable();
}

void card_restore(bool remounted)
{
	disc_card_restore(remounted);
}

const char *card_write_error(int err)
{
	if (err == ENOSPC || err == EDQUOT)
		return "SD card is full";
	if (err == EROFS || err == EACCES || err == EPERM)
		return "SD card is read-only";
	if (err == EBUSY || err == EAGAIN)
		return "SD card is busy; try again";
	return "Could not write to the SD card";
}
