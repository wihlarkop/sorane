#pragma once
#include <stdbool.h>

struct beamproc;
struct beamproc_ops {
	void (*line)(void *ctx, char *kind, char **field, int nfields);
	void (*closed)(void *ctx);
};
struct beamproc *beamproc_start(char *const argv[], bool commands, const struct beamproc_ops *ops, void *ctx);
void beamproc_send(struct beamproc *p, const char *cmd);
void beamproc_stop(struct beamproc *p);
