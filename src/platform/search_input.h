#ifndef SORANE_PLATFORM_SEARCH_INPUT_H
#define SORANE_PLATFORM_SEARCH_INPUT_H

#include <stdbool.h>

/* Host-only controls for the Library Search surface. All callbacks run on
 * the SDL/LVGL thread. The table lives until platform teardown. */
typedef struct {
    bool (*visible)(void);
    bool (*editing)(void);
    void (*commit)(const char *text);
    void (*composition)(bool active);
    void (*wheel)(int x, int y, int steps);
} sorane_host_search_input_t;

void sorane_host_bind_search_input(const sorane_host_search_input_t *input);

#endif
