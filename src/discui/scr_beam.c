#include "ui.h"

static lv_obj_t *create(void *arg)
{
	(void)arg;
	return ui_screen("Beam", NULL);
}

const struct screen_ops scr_beam = { .name = "beam", .create = create };
