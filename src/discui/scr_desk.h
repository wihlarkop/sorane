/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include "ui.h"

#include <stdbool.h>

void desk_clock_open(bool auto_entered);
void desk_clock_close(void);
bool desk_clock_active(void);
void desk_clock_on_power(bool initial);
int desk_clock_rotation(void);
