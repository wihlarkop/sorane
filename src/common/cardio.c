#include <disc/cardio.h>
#include <disc/paths.h>

#include <stdio.h>
#include <sys/mount.h>
#include <sys/statvfs.h>
#include <unistd.h>

bool disc_card_writable(void)
{
	struct statvfs v;

	if (statvfs(disc_music_root(), &v) || !(v.f_flag & ST_RDONLY))
		return false;
	return !mount(NULL, disc_music_root(), NULL, MS_REMOUNT, NULL);
}

void disc_card_restore(bool remounted)
{
	if (!remounted)
		return;
	sync();
	if (mount(NULL, disc_music_root(), NULL, MS_REMOUNT | MS_RDONLY, NULL))
		perror("remount read-only");
}
