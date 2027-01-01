#pragma once

#include <stdbool.h>
#include <stddef.h>

#define RADIO_MAX_BYTES (64u * 1024)
#define RADIO_MAX_STATIONS 128
#define RADIO_URL_SIZE 1024
#define RADIO_NAME_SIZE 128
#define RADIO_CATEGORY_SIZE 64

enum radio_format { RADIO_M3U, RADIO_PLS };

struct radio_station {
	char url[RADIO_URL_SIZE];
	char name[RADIO_NAME_SIZE];
	char category[RADIO_CATEGORY_SIZE];
};

struct radio_list {
	size_t count;
	struct radio_station stations[RADIO_MAX_STATIONS];
};

bool radio_url_valid(const char *url);

/* buf holds len bytes plus a writable terminator. Parsing modifies buf and appends to list. */
void radio_parse(struct radio_list *list, enum radio_format format, char *buf,
		 size_t len, const char *category);
