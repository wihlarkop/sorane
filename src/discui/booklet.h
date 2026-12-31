/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define BOOKLET_MAX_BYTES (64 * 1024)
#define BOOKLET_MAX_FILES 16
#define BOOKLET_NAME_MAX  256
#define BOOKLET_PATH_MAX  2048

struct booklet_entry {
	char dir[BOOKLET_PATH_MAX];
	char name[BOOKLET_NAME_MAX];
	size_t size;
	int priority;
	bool is_markdown;
};

struct booklet_list {
	struct booklet_entry entries[BOOKLET_MAX_FILES];
	int count;
};

enum booklet_block_kind {
	BOOKLET_HEADING = 0,
	BOOKLET_ITEM,
	BOOKLET_PARA,
	BOOKLET_RULE,
};

struct booklet_block {
	enum booklet_block_kind kind;
	int level;
	char *text;
};

struct booklet_doc {
	struct booklet_block *blocks;
	int n_blocks;
	bool truncated;
	bool is_markdown;
};

/*
 * Scan the album folder containing `track_path`, strictly confined inside `root`
 * (or `disc_music_root()` when `root` is NULL). Rejects `..` traversal,
 * symlinks, non-regular files, `.lrc` files, and non-text extensions.
 */
int booklet_scan_in(const char *root, const char *track_path, struct booklet_list *out);
int booklet_scan(const char *track_path, struct booklet_list *out);

/*
 * Safely open and read `entry` (re-verifying confinement inside `root` and
 * `O_NOFOLLOW` + `S_ISREG`), capped at BOOKLET_MAX_BYTES, decoded to valid
 * sanitized UTF-8 blocks. `prior_hint` may be album/artist UTF-8 metadata to
 * assist legacy codepage detection (or NULL).
 */
bool booklet_load_in(const char *root, const struct booklet_entry *entry,
		     const char *prior_hint, struct booklet_doc *out);
bool booklet_load(const struct booklet_entry *entry, const char *prior_hint,
		  struct booklet_doc *out);

void booklet_doc_free(struct booklet_doc *doc);
