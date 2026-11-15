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

/* HUX feature screens. Contracts are compiled as inert stubs until their
 * independently reviewed feature PRs are merged and HUX-04 wires navigation. */
void sorane_home_create(lv_obj_t *page, const sorane_ui_context_t *context);
void sorane_home_refresh(lv_obj_t *page, const sorane_ui_context_t *context);

void sorane_artwork_focus_create(lv_obj_t *page,
                                 const sorane_ui_context_t *context);
void sorane_artwork_focus_refresh(lv_obj_t *page,
                                  const sorane_ui_context_t *context);

void sorane_library_extras_create(lv_obj_t *page,
                                  const sorane_ui_context_t *context);
void sorane_library_extras_refresh(lv_obj_t *page,
                                   const sorane_ui_context_t *context);

#endif
