#pragma once

#include <stdbool.h>
#include <stdio.h>

void disc_sync_dir(const char *dir);
void disc_sync_parent(const char *path);
bool disc_finish_atomic(FILE *f, const char *tmp, const char *path, bool ok);
bool disc_write_atomic(const char *path, const char *text);
