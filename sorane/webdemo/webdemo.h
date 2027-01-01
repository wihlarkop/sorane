/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdbool.h>

void webdemo_prepare(void);
void webdemo_start(void);
_Noreturn void webdemo_reload(void);
void webdemo_save(void);
void webdemo_save_settings(void);
void webdemo_mpd_tick(void);
void webdemo_sys_tick(void);
void webdemo_power(void);
int webdemo_track_index(const char *uri);
int webdemo_key(int code);
