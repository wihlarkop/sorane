#ifndef SORANE_SCREENS_H
#define SORANE_SCREENS_H

#include "theme.h"
#include "ui_shared.h"

void sorane_now_playing_create(lv_obj_t *page, const sorane_ui_context_t *context);
void sorane_now_playing_refresh(lv_obj_t *page, const sorane_ui_context_t *context);

void sorane_library_create(lv_obj_t *page, const sorane_ui_context_t *context);
void sorane_library_refresh(lv_obj_t *page, const sorane_ui_context_t *context);

void sorane_queue_create(lv_obj_t *page, const sorane_ui_context_t *context);
void sorane_queue_refresh(lv_obj_t *page, const sorane_ui_context_t *context);

#endif
