/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "booklet.h"

#include <disc/charset.h>
#include <disc/paths.h>
#include <disc/text.h>

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_CANDIDATES 64

static bool has_dotdot_segment(const char *path)
{
	const char *p = path;

	if (!path)
		return true;
	while (*p) {
		const char *slash = strchr(p, '/');
		size_t len = slash ? (size_t)(slash - p) : strlen(p);

		if (len == 2 && p[0] == '.' && p[1] == '.')
			return true;
		if (!slash)
			break;
		p = slash + 1;
	}
	return false;
}

static bool path_within_root(const char *real_root, const char *real_dir)
{
	size_t rlen = strlen(real_root);

	if (rlen == 1 && real_root[0] == '/')
		return real_dir[0] == '/';
	return strncmp(real_dir, real_root, rlen) == 0 &&
	       (real_dir[rlen] == '/' || real_dir[rlen] == '\0');
}

static bool resolve_confined_dir(const char *root, const char *dir,
				 char *real_dir, size_t cap)
{
	char real_root[PATH_MAX], tmp_dir[PATH_MAX];

	if (!root || !*root || !dir || !*dir)
		return false;
	if (has_dotdot_segment(dir))
		return false;
	if (!realpath(root, real_root))
		return false;
	if (!realpath(dir, tmp_dir))
		return false;
	if (!path_within_root(real_root, tmp_dir))
		return false;
	if (strlen(tmp_dir) >= cap)
		return false;
	strcpy(real_dir, tmp_dir);
	return true;
}

static int file_priority(const char *name, bool *is_md)
{
	static const char *const preferred[] = {
		"booklet", "liner", "notes", "info", "readme", "cover"
	};
	const char *dot = strrchr(name, '.');
	size_t stem_len;

	if (!dot || dot == name)
		return -1;
	if (strcasecmp(dot, ".md") == 0)
		*is_md = true;
	else if (strcasecmp(dot, ".txt") == 0)
		*is_md = false;
	else
		return -1;

	stem_len = (size_t)(dot - name);
	for (size_t i = 0; i < sizeof(preferred) / sizeof(preferred[0]); i++) {
		if (strlen(preferred[i]) == stem_len &&
		    strncasecmp(name, preferred[i], stem_len) == 0)
			return (int)i;
	}
	return (int)(sizeof(preferred) / sizeof(preferred[0]));
}

static int cmp_entry(const void *a, const void *b)
{
	const struct booklet_entry *ea = a, *eb = b;

	if (ea->priority != eb->priority)
		return ea->priority - eb->priority;
	if (ea->is_markdown != eb->is_markdown)
		return ea->is_markdown ? -1 : 1;
	return strcasecmp(ea->name, eb->name);
}

int booklet_scan_in(const char *root, const char *track_path, struct booklet_list *out)
{
	const char *eff_root = (root && *root) ? root : disc_music_root();
	const char *slash;
	char parent[BOOKLET_PATH_MAX], real_dir[BOOKLET_PATH_MAX];
	size_t dlen;
	int dir_fd;
	DIR *d;
	struct dirent *ent;
	struct booklet_entry cands[MAX_CANDIDATES];
	int n_cands = 0;

	if (!out)
		return 0;
	memset(out, 0, sizeof(*out));
	if (!track_path || !*track_path || has_dotdot_segment(track_path))
		return 0;

	slash = strrchr(track_path, '/');
	if (!slash || slash == track_path)
		return 0;
	dlen = (size_t)(slash - track_path);
	if (dlen >= sizeof(parent))
		return 0;
	memcpy(parent, track_path, dlen);
	parent[dlen] = '\0';

	if (!resolve_confined_dir(eff_root, parent, real_dir, sizeof(real_dir)))
		return 0;

	dir_fd = open(real_dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
	if (dir_fd < 0)
		return 0;
	d = fdopendir(dir_fd);
	if (!d) {
		close(dir_fd);
		return 0;
	}

	while ((ent = readdir(d)) != NULL && n_cands < MAX_CANDIDATES) {
		const char *name = ent->d_name;
		struct stat st;
		bool is_md = false;
		int prio;

		if (name[0] == '.' || strchr(name, '/') || strlen(name) >= BOOKLET_NAME_MAX)
			continue;
		if (has_suffix_ci(name, ".lrc"))
			continue;
		prio = file_priority(name, &is_md);
		if (prio < 0)
			continue;
		if (fstatat(dir_fd, name, &st, AT_SYMLINK_NOFOLLOW) != 0)
			continue;
		if (!S_ISREG(st.st_mode) || st.st_size <= 0)
			continue;

		struct booklet_entry *e = &cands[n_cands++];
		memset(e, 0, sizeof(*e));
		snprintf(e->dir, sizeof(e->dir), "%s", real_dir);
		snprintf(e->name, sizeof(e->name), "%s", name);
		e->size = (size_t)st.st_size;
		e->priority = prio;
		e->is_markdown = is_md;
	}
	closedir(d);

	if (n_cands > 1)
		qsort(cands, (size_t)n_cands, sizeof(cands[0]), cmp_entry);
	out->count = n_cands > BOOKLET_MAX_FILES ? BOOKLET_MAX_FILES : n_cands;
	for (int i = 0; i < out->count; i++)
		out->entries[i] = cands[i];
	return out->count;
}

int booklet_scan(const char *track_path, struct booklet_list *out)
{
	return booklet_scan_in(NULL, track_path, out);
}

static bool looks_utf16_nuls(const unsigned char *b, size_t n)
{
	size_t even_nul = 0, odd_nul = 0, check = n < 64 ? n : 64;

	for (size_t i = 0; i + 1 < check; i += 2) {
		if (b[i] == 0)
			even_nul++;
		if (b[i + 1] == 0)
			odd_nul++;
	}
	return even_nul > check / 8 || odd_nul > check / 8;
}

static void strip_non_utf16_nuls(unsigned char *b, size_t *len)
{
	size_t skip = 0;
	int bom = cs_bom(b, *len, &skip);
	size_t w = 0;

	if (bom == CS_UTF16LE || bom == CS_UTF16BE ||
	    bom == CS_UTF32LE || bom == CS_UTF32BE ||
	    (bom == CS_NONE && looks_utf16_nuls(b, *len)))
		return;
	for (size_t i = 0; i < *len; i++) {
		if (b[i] != '\0')
			b[w++] = b[i];
	}
	*len = w;
}

static char *sanitize_utf8(const char *src)
{
	size_t cap = strlen(src) * 2 + 16;
	char *out = malloc(cap);
	const char *p = src;
	size_t o = 0;
	int newlines = 0;

	if (!out)
		return NULL;
	while (*p) {
		uint32_t cp;

		if (*p == '\r') {
			p += (p[1] == '\n') ? 2 : 1;
			cp = '\n';
		} else {
			cp = utf8_next(&p);
		}
		if (cp == 0 || cp == 0xFEFF)
			continue;
		if (cp == '\t') {
			if (o + 2 < cap) {
				out[o++] = ' ';
				out[o++] = ' ';
			}
			newlines = 0;
			continue;
		}
		if (cp == '\n') {
			while (o > 0 && out[o - 1] == ' ')
				o--;
			if (newlines < 2 && o + 1 < cap) {
				out[o++] = '\n';
				newlines++;
			}
			continue;
		}
		if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp <= 0x9F))
			continue;
		if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
			cp = 0xFFFD;
		if (o + 4 >= cap) {
			size_t ncap = cap * 2;
			char *nout = realloc(out, ncap);
			if (!nout) {
				free(out);
				return NULL;
			}
			out = nout;
			cap = ncap;
		}
		o += (size_t)utf8_put(out + o, cp);
		newlines = 0;
	}
	while (o > 0 && (out[o - 1] == '\n' || out[o - 1] == ' '))
		o--;
	out[o] = '\0';
	return out;
}

static char *trim_span(char *s)
{
	char *e;

	while (*s == ' ')
		s++;
	e = s + strlen(s);
	while (e > s && e[-1] == ' ')
		*--e = '\0';
	return s;
}

static char *clean_md_inline(const char *s)
{
	size_t len = strlen(s);
	char *out = malloc(len + 1);
	size_t w = 0;

	if (!out)
		return NULL;
	for (size_t i = 0; s[i];) {
		if (s[i] == '`') {
			i++;
			continue;
		}
		if ((s[i] == '*' && s[i + 1] == '*') || (s[i] == '_' && s[i + 1] == '_')) {
			i += 2;
			continue;
		}
		if (s[i] == '[') {
			const char *rb = strchr(s + i + 1, ']');
			if (rb && rb[1] == '(') {
				const char *rp = strchr(rb + 2, ')');
				if (rp) {
					size_t l = (size_t)(rb - (s + i + 1));
					memcpy(out + w, s + i + 1, l);
					w += l;
					i = (size_t)(rp + 1 - s);
					continue;
				}
			}
		}
		out[w++] = s[i++];
	}
	out[w] = '\0';
	return out;
}

static bool push_block(struct booklet_doc *doc, enum booklet_block_kind kind,
		       int level, const char *text)
{
	struct booklet_block *nb = realloc(doc->blocks,
					   (size_t)(doc->n_blocks + 1) * sizeof(*nb));
	char *dup;

	if (!nb)
		return false;
	doc->blocks = nb;
	dup = strdup(text ? text : "");
	if (!dup)
		return false;
	doc->blocks[doc->n_blocks++] = (struct booklet_block){
		.kind = kind,
		.level = level,
		.text = dup,
	};
	return true;
}

static bool append_block_text(struct booklet_block *b, const char *more, char sep)
{
	size_t a = strlen(b->text), m = strlen(more);
	char *nb = realloc(b->text, a + m + 2);

	if (!nb)
		return false;
	b->text = nb;
	b->text[a] = sep;
	memcpy(b->text + a + 1, more, m + 1);
	return true;
}

static bool is_md_rule(const char *s)
{
	char ch = s[0];
	int count = 0;

	if (ch != '-' && ch != '*' && ch != '_')
		return false;
	for (; *s; s++) {
		if (*s == ch)
			count++;
		else if (*s != ' ')
			return false;
	}
	return count >= 3;
}

static bool parse_markdown(char *text, struct booklet_doc *doc)
{
	char *p = text;
	bool joins = false;

	while (*p) {
		char *nl = strchr(p, '\n');
		char *line = p;
		char *s;
		int level;
		bool item;

		if (nl) {
			*nl = '\0';
			p = nl + 1;
		} else {
			p += strlen(p);
		}
		s = trim_span(line);
		if (!*s) {
			joins = false;
			continue;
		}
		if (is_md_rule(s)) {
			if (!push_block(doc, BOOKLET_RULE, 0, ""))
				return false;
			joins = false;
			continue;
		}
		level = (int)strspn(s, "#");
		item = (s[0] == '-' || s[0] == '*' || s[0] == '+') && s[1] == ' ';
		if (level > 0 && level <= 6 && (s[level] == ' ' || s[level] == '\0')) {
			char *clean = clean_md_inline(trim_span(s + level));
			bool ok = clean && push_block(doc, BOOKLET_HEADING, level, clean);
			free(clean);
			if (!ok)
				return false;
			joins = false;
			continue;
		}
		if (!item && joins && doc->n_blocks > 0 &&
		    (doc->blocks[doc->n_blocks - 1].kind == BOOKLET_PARA ||
		     doc->blocks[doc->n_blocks - 1].kind == BOOKLET_ITEM)) {
			char *clean = clean_md_inline(s);
			bool ok = clean && append_block_text(&doc->blocks[doc->n_blocks - 1], clean, ' ');
			free(clean);
			if (!ok)
				return false;
			continue;
		}
		if (item)
			s = trim_span(s + 2);
		char *clean = clean_md_inline(s);
		bool ok = clean && push_block(doc, item ? BOOKLET_ITEM : BOOKLET_PARA, 0, clean);
		free(clean);
		if (!ok)
			return false;
		joins = true;
	}
	return true;
}

static bool parse_plain_paragraphs(const char *text, struct booklet_doc *doc)
{
	const char *p = text;

	while (*p) {
		const char *sep = strstr(p, "\n\n");
		size_t len = sep ? (size_t)(sep - p) : strlen(p);
		char *para = malloc(len + 1);
		bool ok;

		if (!para)
			return false;
		memcpy(para, p, len);
		para[len] = '\0';
		ok = push_block(doc, BOOKLET_PARA, 0, trim_span(para));
		free(para);
		if (!ok)
			return false;
		if (!sep)
			break;
		p = sep + 2;
		while (*p == '\n')
			p++;
	}
	return true;
}

bool booklet_load_in(const char *root, const struct booklet_entry *entry,
		     const char *prior_hint, struct booklet_doc *out)
{
	const char *eff_root = (root && *root) ? root : disc_music_root();
	char real_dir[BOOKLET_PATH_MAX];
	int dir_fd, fd;
	struct stat st;
	unsigned char *raw;
	size_t total = 0;
	char extra;
	char *decoded, *clean;
	bool ok;

	if (!out)
		return false;
	memset(out, 0, sizeof(*out));
	if (!entry || !entry->dir[0] || !entry->name[0])
		return false;
	if (entry->name[0] == '.' || strchr(entry->name, '/') || strcmp(entry->name, "..") == 0)
		return false;
	if (has_suffix_ci(entry->name, ".lrc"))
		return false;
	if (!resolve_confined_dir(eff_root, entry->dir, real_dir, sizeof(real_dir)))
		return false;

	dir_fd = open(real_dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
	if (dir_fd < 0)
		return false;
	fd = openat(dir_fd, entry->name, O_RDONLY | O_NOFOLLOW);
	close(dir_fd);
	if (fd < 0)
		return false;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
		close(fd);
		return false;
	}

	raw = malloc(BOOKLET_MAX_BYTES + 1);
	if (!raw) {
		close(fd);
		return false;
	}
	while (total < BOOKLET_MAX_BYTES) {
		ssize_t r = read(fd, raw + total, BOOKLET_MAX_BYTES - total);
		if (r < 0) {
			if (errno == EINTR)
				continue;
			free(raw);
			close(fd);
			return false;
		}
		if (r == 0)
			break;
		total += (size_t)r;
	}
	if (total == BOOKLET_MAX_BYTES) {
		ssize_t r;
		do {
			r = read(fd, &extra, 1);
		} while (r < 0 && errno == EINTR);
		if (r > 0)
			out->truncated = true;
	}
	close(fd);
	if (total == 0) {
		free(raw);
		return false;
	}
	raw[total] = '\0';

	strip_non_utf16_nuls(raw, &total);
	if (total == 0) {
		free(raw);
		return false;
	}
	decoded = cs_decode(raw, total, CS_NONE, cs_prior(prior_hint), NULL);
	free(raw);
	if (!decoded)
		return false;

	clean = sanitize_utf8(decoded);
	free(decoded);
	if (!clean)
		return false;

	out->is_markdown = entry->is_markdown;
	ok = entry->is_markdown ? parse_markdown(clean, out) : parse_plain_paragraphs(clean, out);
	free(clean);
	if (!ok) {
		booklet_doc_free(out);
		return false;
	}
	return true;
}

bool booklet_load(const struct booklet_entry *entry, const char *prior_hint,
		  struct booklet_doc *out)
{
	return booklet_load_in(NULL, entry, prior_hint, out);
}

void booklet_doc_free(struct booklet_doc *doc)
{
	if (!doc)
		return;
	for (int i = 0; i < doc->n_blocks; i++)
		free(doc->blocks[i].text);
	free(doc->blocks);
	memset(doc, 0, sizeof(*doc));
}
