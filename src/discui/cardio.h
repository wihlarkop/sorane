#pragma once

#include <stdbool.h>

bool card_present(void);
bool card_writable(void);
void card_restore(bool remounted);
const char *card_write_error(int err);
