/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 diskOS contributors */
#ifndef DISKOS_HOME_H
#define DISKOS_HOME_H

/* Sorane Home carousel controls, called by the existing hardware/host input bridge. */
void home_move_selection(int delta);
void home_activate_selection(void);

#endif
