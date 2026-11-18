#include "screens.h"

#include <stdio.h>
#include <string.h>

#include "theme.h"

enum {
    QUEUE_LIST_X = 84,
    QUEUE_LIST_Y = 152,
    QUEUE_LIST_WIDTH = 192,
    QUEUE_ROW_HEIGHT = 48,
    QUEUE_VISIBLE_ROWS = 3,
    QUEUE_LIST_HEIGHT = QUEUE_VISIBLE_ROWS * QUEUE_ROW_HEIGHT,
    MAX_QUEUE_ROWS = 64
};

typedef struct {
    lv_obj_t *page;
    sorane_ui_context_t context;
    lv_obj_t *current_title;
    lv_obj_t *current_context;
    lv_obj_t *empty_current;
    lv_obj_t *up_next_heading;
    lv_obj_t *empty_queue;
    lv_obj_t *list;
    lv_obj_t *rows[MAX_QUEUE_ROWS];
    size_t row_count;
    int scroll_y;
} queue_view_t;

static queue_view_t view;

static void set_visible(lv_obj_t *object, bool visible)
{
    if(object == NULL) return;
    if(visible) lv_obj_clear_flag(object, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
}

static const char *nonempty(const char *value, const char *fallback)
{
    return value != NULL && value[0] != '\0' ? value : fallback;
}

static void format_duration(uint32_t milliseconds, char *out, size_t capacity)
{
    uint32_t seconds = milliseconds / 1000u;
    (void)snprintf(out, capacity, "%u:%02u",
                   (unsigned)(seconds / 60u), (unsigned)(seconds % 60u));
}

static void update_scroll(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_SCROLL) return;
    queue_view_t *target = lv_event_get_user_data(event);
    if(target != NULL && target->list != NULL) {
        target->scroll_y = lv_obj_get_scroll_y(target->list);
    }
}

static void clear_rows(queue_view_t *target)
{
    if(target == NULL || target->list == NULL) return;
    lv_obj_clean(target->list);
    memset(target->rows, 0, sizeof(target->rows));
    target->row_count = 0;
}

static void update_current(queue_view_t *target,
                           const sorane_player_snapshot_t *snapshot,
                           bool have_snapshot)
{
    if(have_snapshot && snapshot->current_track_id[0] != '\0') {
        sorane_theme_set_label(target->current_title,
            nonempty(snapshot->current_title, "Untitled track"),
            &lv_font_montserrat_16);
        char context[160];
        const char *artist = nonempty(snapshot->current_artist, "Unknown artist");
        const char *album = snapshot->current_album;
        const char *play_state = snapshot->playing ? "PLAYING" : "PAUSED";
        if(album[0] != '\0') {
            (void)snprintf(context, sizeof(context), "%s  /  %s  /  %s",
                           play_state, artist, album);
        }
        else {
            (void)snprintf(context, sizeof(context), "%s  /  %s",
                           play_state, artist);
        }
        sorane_theme_set_label(target->current_context, context,
                               &lv_font_montserrat_12);
        set_visible(target->current_title, true);
        set_visible(target->current_context, true);
        set_visible(target->empty_current, false);
    }
    else {
        set_visible(target->current_title, false);
        set_visible(target->current_context, false);
        sorane_theme_set_label(target->empty_current,
            have_snapshot ? "Nothing playing" : "Player unavailable",
            &lv_font_montserrat_16);
        set_visible(target->empty_current, true);
    }
}

static void refresh_view(queue_view_t *target)
{
    if(target == NULL || target->list == NULL) return;

    sorane_player_snapshot_t snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    bool have_snapshot = sorane_player_snapshot(target->context.player, &snapshot);
    update_current(target, &snapshot, have_snapshot);

    size_t count = have_snapshot ? snapshot.queue_count : 0u;
    size_t current_index = have_snapshot ? snapshot.current_index : 0u;
    size_t first_next = current_index < count ? current_index + 1u : count;
    size_t next_count = count - first_next;
    if(next_count > MAX_QUEUE_ROWS) next_count = MAX_QUEUE_ROWS;
    bool queue_supported = have_snapshot &&
        (snapshot.capabilities & SORANE_PLAYER_CAP_READ_ONLY_QUEUE) != 0u;
    bool has_next = next_count > 0u && queue_supported;

    set_visible(target->up_next_heading, queue_supported);
    set_visible(target->list, has_next);
    set_visible(target->empty_queue, !has_next);
    if(!queue_supported) {
        clear_rows(target);
        sorane_theme_set_label(target->empty_queue,
            have_snapshot ? "Queue unavailable" : "Player unavailable",
            &lv_font_montserrat_14);
        return;
    }
    if(!has_next) {
        clear_rows(target);
        sorane_theme_set_label(target->empty_queue, "No tracks up next",
                               &lv_font_montserrat_14);
        return;
    }

    char heading[48];
    if(next_count > QUEUE_VISIBLE_ROWS) {
        (void)snprintf(heading, sizeof(heading), "UP NEXT  /  %u  /  SCROLL",
                       (unsigned)next_count);
    }
    else {
        (void)snprintf(heading, sizeof(heading), "UP NEXT  /  %u",
                       (unsigned)next_count);
    }
    sorane_theme_set_label(target->up_next_heading, heading,
                           &lv_font_montserrat_12);

    int previous_scroll = target->scroll_y;
    clear_rows(target);
    for(size_t row_index = 0; row_index < next_count; ++row_index) {
        size_t queue_index = first_next + row_index;
        sorane_player_track_info_t track = {0};
        bool available = sorane_player_queue_track(target->context.player,
                                                    queue_index, &track);
        char duration[12] = "";
        if(available && track.duration_ms > 0u) {
            format_duration(track.duration_ms, duration, sizeof(duration));
        }
        lv_obj_t *row = sorane_theme_flat_row(
            target->list, 0, (int)row_index * QUEUE_ROW_HEIGHT,
            QUEUE_LIST_WIDTH, QUEUE_ROW_HEIGHT,
            available ? nonempty(track.title, "Untitled track")
                      : "Track information unavailable",
            available ? nonempty(track.artist, "Unknown artist") : "Unknown artist",
            duration, available ? SORANE_ROW_DEFAULT : SORANE_ROW_DISABLED,
            false, NULL, NULL);
        if(row != NULL) {
            target->rows[target->row_count++] = row;
        }
    }

    int max_scroll = (int)(next_count > QUEUE_VISIBLE_ROWS
        ? (next_count - QUEUE_VISIBLE_ROWS) * QUEUE_ROW_HEIGHT : 0u);
    if(previous_scroll < 0) previous_scroll = 0;
    if(previous_scroll > max_scroll) previous_scroll = max_scroll;
    lv_obj_update_layout(target->list);
    lv_obj_scroll_to_y(target->list, previous_scroll, LV_ANIM_OFF);
    target->scroll_y = lv_obj_get_scroll_y(target->list);
}

void sorane_queue_create(lv_obj_t *page, const sorane_ui_context_t *context)
{
    if(page == NULL) return;
    sorane_theme_apply_page(page);
    memset(&view, 0, sizeof(view));
    view.page = page;
    if(context != NULL) view.context = *context;
    (void)sorane_theme_label(page, "QUEUE", 120, 42, 120, 18,
        &lv_font_montserrat_12, SORANE_COLOR_ACCENT_DK, LV_TEXT_ALIGN_CENTER);
    (void)sorane_theme_label(page, "Current Track", 90, 61, 180, 25,
        &lv_font_montserrat_20, SORANE_COLOR_TEXT, LV_TEXT_ALIGN_CENTER);
    view.current_title = sorane_theme_label(page, "", 90, 88, 180, 21,
        &lv_font_montserrat_16, SORANE_COLOR_TEXT, LV_TEXT_ALIGN_CENTER);
    view.current_context = sorane_theme_label(page, "", 64, 109, 232, 18,
        &lv_font_montserrat_12, SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    view.empty_current = sorane_theme_label(page, "", 90, 103, 180, 24,
        &lv_font_montserrat_16, SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    lv_obj_t *rule = lv_obj_create(page);
    if(rule != NULL) {
        lv_obj_set_pos(rule, 96, 129);
        lv_obj_set_size(rule, 168, 1);
        lv_obj_clear_flag(rule, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(rule, lv_color_hex(SORANE_COLOR_RULE), 0);
        lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(rule, 0, 0);
    }
    view.up_next_heading = sorane_theme_label(page, "UP NEXT", 96, 134,
        168, 17, &lv_font_montserrat_12, SORANE_COLOR_MUTED,
        LV_TEXT_ALIGN_LEFT);

    view.list = lv_obj_create(page);
    lv_obj_set_pos(view.list, QUEUE_LIST_X, QUEUE_LIST_Y);
    lv_obj_set_size(view.list, QUEUE_LIST_WIDTH, QUEUE_LIST_HEIGHT);
    lv_obj_add_flag(view.list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(view.list, LV_DIR_VER);
    lv_obj_set_scroll_snap_y(view.list, LV_SCROLL_SNAP_START);
    lv_obj_set_scrollbar_mode(view.list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_opa(view.list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(view.list, 0, 0);
    lv_obj_set_style_pad_all(view.list, 0, 0);
    lv_obj_set_style_bg_color(view.list, lv_color_hex(SORANE_COLOR_ACCENT),
                              LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(view.list, LV_OPA_50, LV_PART_SCROLLBAR);
    lv_obj_set_style_width(view.list, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(view.list, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(view.list, LV_RADIUS_CIRCLE, LV_PART_SCROLLBAR);
    lv_obj_add_event_cb(view.list, update_scroll, LV_EVENT_SCROLL, &view);
    view.empty_queue = sorane_theme_label(page, "", QUEUE_LIST_X, 192,
        QUEUE_LIST_WIDTH, 24, &lv_font_montserrat_14,
        SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    refresh_view(&view);
}

void sorane_queue_refresh(lv_obj_t *page, const sorane_ui_context_t *context)
{
    if(page == NULL || view.page != page) return;
    if(context != NULL) view.context = *context;
    refresh_view(&view);
}
