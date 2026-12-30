#include "cardio.h"
#include "ui.h"
#include "lang.h"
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
	errno = 0;
	remounted = card_writable();
	if (!remounted && errno) { err = errno; goto done; }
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
		struct stat st;
		if (!fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW)) {
			if (!S_ISREG(st.st_mode)) err = EINVAL;
			else if (!replace) err = EEXIST;
		} else if (errno != ENOENT) err = errno;
		if (!err && renameat(dir, tmp, dir, name)) err = errno;
	}
	if (err) unlinkat(dir, tmp, 0);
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
		snprintf(msg, sizeof(msg), tr("Replace %s?"), name);
		ui_confirm(msg, "Overwrite", export_confirm, NULL);
		return;
	}
	if (dir >= 0) close(dir);
	export_run(false);
}

#include <math.h>
#include <stdlib.h>
#include <strings.h>

static bool trailing(const char *s)
{
	while (*s == ' ' || *s == '\t' || *s == '\r') s++;
	return !*s;
}

static bool validate(char *text, const char **error)
{
	char *line, *save;
	int filters = 0, graphic = 0, bands = 0, pre = 0;
	if (!strncmp(text, "\xef\xbb\xbf", 3)) text += 3;
	for (line = strtok_r(text, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
		int idx, end = 0, n;
		char state[8], type[16];
		double fc, gain = 0, q, value;
		if (strlen(line) > 510) { *error = "EQ line is too long"; return false; }
		while (*line == ' ' || *line == '\t') line++;
		if (!*line || *line == '\r') continue;
		if (*line == '#') {
			if (!strcmp(line, "# discfw: graphic") || !strcmp(line, "# discfw: graphic\r")) {
				if (graphic) { *error = "Invalid graphic bands"; return false; }
				graphic = 1;
			}
			continue;
		}
		if (!strncasecmp(line, "Preamp:", 7)) {
			if (pre++ || sscanf(line, "Preamp: %lf dB %n", &value, &end) != 1 || !end || !trailing(line + end) ||
			    !isfinite(value) || value < EQ_PREAMP_MIN || value > EQ_PREAMP_MAX) {
				*error = "Invalid preamp"; return false;
			}
			continue;
		}
		n = sscanf(line, "Filter %9d: %7s %15s Fc %lf Hz Gain %lf dB Q %lf %n", &idx, state, type, &fc, &gain, &q, &end);
		if (n != 6 || !end || !trailing(line + end)) {
			end = 0;
			n = sscanf(line, "Filter %9d: %7s %15s Fc %lf Hz Q %lf %n", &idx, state, type, &fc, &q, &end);
			if (n != 5 || !end || !trailing(line + end) || (strcasecmp(type, "LPQ") && strcasecmp(type, "HPQ"))) {
				*error = "Unsupported or invalid filter"; return false;
			}
		} else if (strcasecmp(type, "PK") && strcasecmp(type, "LSC") && strcasecmp(type, "HSC")) {
			*error = "Unsupported filter type"; return false;
		}
		if (idx < 1 || (strcasecmp(state, "ON") && strcasecmp(state, "OFF")) || !isfinite(fc) || fc < 10 || fc > 22000 ||
		    !isfinite(gain) || gain < -24 || gain > 24 || !isfinite(q) || q < 0.1 || q > 10) {
			*error = "Filter value out of range"; return false;
		}
		if (graphic) {
			struct eq_filter band;
			if (bands >= EQ_BANDS) { *error = "Too many graphic bands"; return false; }
			eq_band_filter(bands++, gain, &band);
			if (strcasecmp(state, "ON") || strcasecmp(type, eq_type_names[band.type]) || fc != band.fc || q != band.q || fabs(gain) > EQ_BAND_DB) {
				*error = "Invalid graphic bands"; return false;
			}
		} else if (++filters > EQ_MAX_PARAM) { *error = "Too many filters"; return false; }
	}
	if (graphic && bands != EQ_BANDS) { *error = "Invalid graphic bands"; return false; }
	if (!pre && !filters && !bands) { *error = "No EQ settings found"; return false; }
	return true;
}

void eqcard_import(const char *id)
{
	char text[8193], copy[8193], name[EQ_NAME_MAX], newid[EQ_NAME_MAX + 4], path[512];
	const char *error = "Cannot read EQ file";
	struct eq_preset p;
	struct stat st;
	ssize_t used = 0, n;
	int dir, fd;
	if (!card_present()) { ui_toast("No SD card"); return; }
	if (strncmp(id, "sd:", 3) || strchr(id + 3, '/') || id[3] == '.') { ui_toast(error); return; }
	dir = eqdir(false);
	if (dir < 0) { ui_toast(error); return; }
	fd = openat(dir, id + 3, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
	close(dir);
	if (fd < 0) { ui_toast(error); return; }
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > 8192) { close(fd); ui_toast("EQ file is too large or invalid"); return; }
	while (used < 8193 && (n = read(fd, text + used, 8193 - used)) > 0) used += n;
	close(fd);
	if (used > 8192 || n < 0 || memchr(text, 0, used)) { ui_toast("EQ file is too large or invalid"); return; }
	for (ssize_t i = 0; i < used; i++)
		if ((unsigned char)text[i] < 32 && text[i] != '\n' && text[i] != '\r' && text[i] != '\t') {
			ui_toast("Invalid EQ text"); return;
		}
	text[used] = 0;
	memcpy(copy, text, used + 1);
	if (!validate(copy, &error)) { ui_toast(error); return; }
	eq_parse(text, &p);
	eq_id_name(id, name, sizeof(name));
	if (!eq_name_valid(name)) { ui_toast("Invalid preset name"); return; }
	eq_unique_name(name, name, sizeof(name));
	snprintf(newid, sizeof(newid), "my:%s", name);
	if (!eq_id_path(newid, path, sizeof(path)) || !access(path, F_OK)) { ui_toast("No available preset name"); return; }
	eq_open_new(newid, &p);
}
