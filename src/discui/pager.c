#include "pager.h"

#include <stdlib.h>
#include <string.h>

#define PAGE 100
#define MAX_PAGES 8

enum { P_EMPTY, P_LOADED, P_FAILED };

static void evict_one(struct pager *p)
{
	int victim = -1;

	for (int i = 0; i < p->n_pages; i++)
		if (p->state[i] == P_LOADED && (victim < 0 || p->used[i] < p->used[victim]))
			victim = i;
	if (victim < 0)
		return;
	items_free(&p->pages[victim]);
	p->state[victim] = P_EMPTY;
	p->used[victim] = 0;
	p->cached--;
}

void pager_free(struct pager *p)
{
	if (p->pages)
		for (int i = 0; i < p->n_pages; i++)
			items_free(&p->pages[i]);
	free(p->pages);
	free(p->state);
	free(p->used);
	free(p->playlist);
	memset(p, 0, sizeof(*p));
}

void pager_open(struct pager *p, const char *playlist)
{
	char *name = NULL;

	if (playlist) {
		name = strdup(playlist);
		if (!name) {
			pager_free(p);
			return;
		}
	}
	pager_free(p);
	p->playlist = name;
	p->n = mpdc_list_len(name);
	if (p->n < 0)
		p->n = 0;
	p->n_pages = (p->n + PAGE - 1) / PAGE;
	p->pages = calloc((size_t)p->n_pages + 1, sizeof(*p->pages));
	p->state = calloc((size_t)p->n_pages + 1, 1);
	p->used = calloc((size_t)p->n_pages + 1, sizeof(*p->used));
	if (!p->pages || !p->state || !p->used)
		pager_free(p);
}

const struct item *pager_at(struct pager *p, int i)
{
	int k = i / PAGE, start = k * PAGE;

	if (i < 0 || i >= p->n || !p->pages || !p->state || !p->used)
		return NULL;
	if (p->state[k] == P_EMPTY) {
		int end = start + PAGE < p->n ? start + PAGE : p->n;
		while (p->cached >= MAX_PAGES)
			evict_one(p);
		if (mpdc_list_range(p->playlist, start, end, &p->pages[k]) < 0) {
			p->state[k] = P_FAILED;
		} else {
			p->state[k] = P_LOADED;
			p->cached++;
		}
	}
	if (p->state[k] == P_LOADED)
		p->used[k] = ++p->clock;
	return i - start < p->pages[k].n ? &p->pages[k].v[i - start] : NULL;
}
