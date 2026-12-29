#include "lang.h"

#include <disc/paths.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct entry { char *en, *text; };
static char *storage;
static struct entry *entries;
static size_t n_entries;

static int cmp(const void *a, const void *b)
{
	return strcmp(((const struct entry *)a)->en, ((const struct entry *)b)->en);
}

static int conversions(const char *s, char *out, size_t cap)
{
	size_t n = 0;
	while (*s) {
		if (*s++ != '%')
			continue;
		if (*s == '%') { s++; continue; }
		while (*s && strchr("-+ #0'", *s)) s++;
		while (isdigit((unsigned char)*s)) s++;
		if (*s == '.') { s++; while (isdigit((unsigned char)*s)) s++; }
		if (*s && strchr("hlzjtL", *s)) {
			char mod = *s++;
			if (n + 1 >= cap) return -1;
			out[n++] = mod;
			if ((mod == 'h' || mod == 'l') && *s == mod) {
				if (n + 1 >= cap) return -1;
				out[n++] = *s++;
			}
		}
		if (!*s || !strchr("diuoxXfFeEgGaAcsp", *s) || n + 1 >= cap)
			return -1;
		out[n++] = *s++;
	}
	out[n] = 0;
	return 0;
}

const char *tr(const char *en)
{
	struct entry key = { .en = (char *)en };
	struct entry *e;
	if (!en || !n_entries || !(e = bsearch(&key, entries, n_entries, sizeof(*entries), cmp)))
		return en ? en : "";
	return e->text;
}

void lang_load(const char *code)
{
	char path[256], *line, *save;
	FILE *f;
	long size;
	free(entries); free(storage);
	entries = NULL; storage = NULL; n_entries = 0;
	if (!code || !*code || !strcmp(code, "en")) return;
	if (snprintf(path, sizeof(path), "lang/%s.tsv", code) >= (int)sizeof(path)) return;
	f = fopen(disc_share_path(path), "rb");
	if (!f || fseek(f, 0, SEEK_END) || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) { if (f) fclose(f); return; }
	storage = malloc((size_t)size + 1);
	if (!storage || fread(storage, 1, (size_t)size, f) != (size_t)size) { fclose(f); free(storage); storage = NULL; return; }
	fclose(f); storage[size] = 0;
	for (line = strtok_r(storage, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
		char *tab, *p;
		char fmt_en[32], fmt_text[32];
		size_t w = 0;
		if (*line == '#' || !(tab = strchr(line, '\t'))) continue;
		*tab++ = 0;
		for (p = tab; *p; p++) {
			if (*p == '\\' && (p[1] == 'n' || p[1] == 't')) { *tab++ = p[1] == 'n' ? '\n' : '\t'; p++; }
			else *tab++ = *p;
			w++;
		}
		*tab = 0;
		if (conversions(line, fmt_en, sizeof(fmt_en)) || conversions(tab - w, fmt_text, sizeof(fmt_text)) || strcmp(fmt_en, fmt_text)) continue;
		entries = realloc(entries, (n_entries + 1) * sizeof(*entries));
		if (!entries) { n_entries = 0; return; }
		entries[n_entries++] = (struct entry){ line, tab - w };
	}
	qsort(entries, n_entries, sizeof(*entries), cmp);
}
