#include "cardio.h"
#include "ui.h"
#include <disc/eq.h>
#include <disc/paths.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char selected[EQ_ID_MAX];

static int eqdir(bool create)
{
	int root = open(disc_music_root(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), dir;
	if (root < 0)
		return -1;
	if (create && mkdirat(root, "EQ", 0755) && errno != EEXIST) {
		close(root);
		return -1;
	}
	dir = openat(root, "EQ", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	close(root);
	return dir;
}

static bool filename(char *out, size_t len)
{
	const char *name = selected + 3;
	if (!eq_name_valid(name) || strpbrk(name, ":*?\"<>|") || name[strlen(name) - 1] == '.')
		return false;
	return snprintf(out, len, "%s.txt", name) < (int)len;
}

static void export_run(bool replace)
{
	struct eq_preset p;
	char name[EQ_NAME_MAX + 8], text[4096], tmp[64];
	int dir = -1, fd = -1, err = 0, n;
	bool remounted;
	if (!card_present()) { ui_toast("No SD card"); return; }
	if (!filename(name, sizeof(name))) { ui_toast("Name cannot be used on the card"); return; }
	if (eq_store_load(selected, &p) || (n = eq_format(&p, text, sizeof(text))) < 0) {
		ui_toast("Cannot read the preset"); return;
	}
	remounted = card_writable();
	dir = eqdir(true);
	if (dir < 0) { err = errno; goto done; }
	for (int i = 0; i < 100; i++) {
		snprintf(tmp, sizeof(tmp), ".sorane-eq-%ld-%d.tmp", (long)getpid(), i);
		fd = openat(dir, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
		if (fd >= 0 || errno != EEXIST) break;
	}
	if (fd < 0) { err = errno; goto done; }
	for (int off = 0; off < n;) {
		ssize_t written = write(fd, text + off, n - off);
		if (written < 0 && errno == EINTR) continue;
		if (written <= 0) { err = written ? errno : EIO; break; }
		off += written;
	}
	if (!err && fsync(fd)) err = errno;
	if (close(fd) && !err) err = errno;
	fd = -1;
	if (!err) {
		if (replace) {
			struct stat st;
			if (!fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) && !S_ISREG(st.st_mode)) err = EINVAL;
			else if (renameat(dir, tmp, dir, name)) err = errno;
		} else if (linkat(dir, tmp, dir, name, 0)) err = errno;
	}
	unlinkat(dir, tmp, 0);
 done:
	if (dir >= 0) close(dir);
	card_restore(remounted);
	if (err == EEXIST) ui_toast("File already exists; try again");
	else if (err) ui_toast(card_write_error(err));
	else ui_toast("Exported to SD card");
}

static void export_confirm(void *ctx)
{
	(void)ctx;
	export_run(true);
}

void eqcard_export(const char *id)
{
	char name[EQ_NAME_MAX + 8], msg[128];
	struct stat st;
	int dir;
	snprintf(selected, sizeof(selected), "%s", id);
	if (!card_present()) { ui_toast("No SD card"); return; }
	if (!filename(name, sizeof(name))) { ui_toast("Name cannot be used on the card"); return; }
	dir = eqdir(false);
	if (dir >= 0 && !fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW)) {
		close(dir);
		if (!S_ISREG(st.st_mode)) { ui_toast("Cannot replace this card entry"); return; }
		snprintf(msg, sizeof(msg), "Replace %s?", name);
		ui_confirm(msg, "Overwrite", export_confirm, NULL);
		return;
	}
	if (dir >= 0) close(dir);
	export_run(false);
}
