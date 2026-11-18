#ifndef SORANE_SCREENS_H
#define SORANE_SCREENS_H

#include <stdbool.h>

bool sorane_library_search_visible(void);
bool sorane_library_search_query_focused(void);
void sorane_library_search_commit_text(const char *text);
void sorane_library_search_set_composing(bool composing);
void sorane_library_search_wheel(int x, int y, int steps);

#include "theme.h"
#include "ui_shared.h"

void sorane_now_playing_create(lv_obj_t *page, const sorane_ui_context_t *context);
void sorane_now_playing_refresh(lv_obj_t *page, const sorane_ui_context_t *context);

void sorane_library_create(lv_obj_t *page, const sorane_ui_context_t *context);
void sorane_library_refresh(lv_obj_t *page, const sorane_ui_context_t *context);

void sorane_queue_create(lv_obj_t *page, const sorane_ui_context_t *context);
void sorane_queue_refresh(lv_obj_t *page, const sorane_ui_context_t *context);

/* Each screen module owns its visual state. The shell owns page lifetime,
 * route history, shared player state, and right-edge return arbitration. */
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
