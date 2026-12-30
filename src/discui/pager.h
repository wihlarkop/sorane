#pragma once
#include "mpdc.h"

#include <stdint.h>

struct pager {
	char *playlist;
	int n, n_pages, cached;
	struct items *pages;
	unsigned char *state;
	uint64_t *used, clock;
};

void pager_open(struct pager *p, const char *playlist);
const struct item *pager_at(struct pager *p, int i);
void pager_free(struct pager *p);
