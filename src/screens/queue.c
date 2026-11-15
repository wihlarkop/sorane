#include "screens.h"

#include <stdio.h>
#include <string.h>

#include "theme.h"

enum {
    QUEUE_LIST_X = 82,
    QUEUE_LIST_Y = 220,
    QUEUE_LIST_WIDTH = 196,
    QUEUE_LIST_HEIGHT = 80,
    QUEUE_ROW_HEIGHT = 48,
    QUEUE_ROW_GAP = 4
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
    size_t row_count;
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

static void on_back(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    queue_view_t *target = lv_event_get_user_data(event);
    if(target != NULL && target->context.navigate != NULL) {
        target->context.navigate(target->context.user_data,
                                 SORANE_DEST_NOW_PLAYING);
    }
}

static void on_escape(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_KEY) return;
    uint32_t key = lv_event_get_key(event);
    if(key != LV_KEY_ESC && key != LV_KEY_BACKSPACE) return;
    queue_view_t *target = lv_event_get_user_data(event);
    if(target != NULL && target->context.navigate != NULL) {
        target->context.navigate(target->context.user_data,
                                 SORANE_DEST_NOW_PLAYING);
    }
}

static lv_obj_t *create_row(lv_obj_t *list, size_t row_index)
{
    lv_obj_t *row = lv_obj_create(list);
    if(row == NULL) return NULL;
    lv_obj_set_pos(row, 0, (int)row_index * (QUEUE_ROW_HEIGHT + QUEUE_ROW_GAP));
    lv_obj_set_size(row, QUEUE_LIST_WIDTH - 4, QUEUE_ROW_HEIGHT);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(row, 9, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(SORANE_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(SORANE_COLOR_SURFACE_2), 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_t *title = sorane_theme_label(row, "", 8, 2,
        QUEUE_LIST_WIDTH - 20, 19, &lv_font_montserrat_14,
        SORANE_COLOR_TEXT, LV_TEXT_ALIGN_LEFT);
    lv_obj_t *artist = sorane_theme_label(row, "", 8, 24,
        QUEUE_LIST_WIDTH - 20, 17, &lv_font_montserrat_14,
        SORANE_COLOR_MUTED, LV_TEXT_ALIGN_LEFT);
    if(title == NULL || artist == NULL) {
        lv_obj_delete(row);
        return NULL;
    }
    return row;
}

static void resize_rows(queue_view_t *target, size_t desired_count)
{
    if(target == NULL || target->list == NULL) return;
    while(target->row_count > desired_count) {
        lv_obj_t *last = lv_obj_get_child(target->list,
                                          (int32_t)(target->row_count - 1u));
        if(last == NULL) break;
        lv_obj_delete(last);
        target->row_count--;
    }
    while(target->row_count < desired_count) {
        if(create_row(target->list, target->row_count) == NULL) break;
        target->row_count++;
    }
}

static void refresh_view(queue_view_t *target)
{
    if(target == NULL) return;

    sorane_player_snapshot_t snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    bool have_snapshot = sorane_player_snapshot(target->context.player, &snapshot);
    if(have_snapshot && snapshot.current_track_id[0] != '\0') {
        sorane_theme_set_label(target->current_title,
                               nonempty(snapshot.current_title, "Untitled track"),
                               &lv_font_montserrat_16);
        char context[160];
        const char *artist = nonempty(snapshot.current_artist, "Unknown artist");
        const char *album = snapshot.current_album;
        if(album[0] != '\0') {
            (void)snprintf(context, sizeof(context), "%s  /  %s", artist, album);
        }
        else {
            (void)snprintf(context, sizeof(context), "%s", artist);
        }
        sorane_theme_set_label(target->current_context, context,
                               &lv_font_montserrat_14);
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

    size_t count = have_snapshot ? snapshot.queue_count : 0u;
    size_t current_index = have_snapshot ? snapshot.current_index : 0u;
    size_t first_next = current_index < count ? current_index + 1u : count;
    size_t next_count = count - first_next;
    bool has_next = next_count > 0u &&
                    (snapshot.capabilities & SORANE_PLAYER_CAP_READ_ONLY_QUEUE) != 0u;

    set_visible(target->up_next_heading, has_next);
    set_visible(target->list, has_next);
    set_visible(target->empty_queue, !has_next);
    if(!has_next) {
        resize_rows(target, 0);
        sorane_theme_set_label(target->empty_queue,
                               have_snapshot ? "No tracks up next" : "Queue unavailable",
                               &lv_font_montserrat_14);
        return;
    }

    resize_rows(target, next_count);
    for(size_t row_index = 0; row_index < target->row_count; ++row_index) {
        size_t queue_index = first_next + row_index;
        sorane_player_track_info_t track = { 0 };
        bool available = sorane_player_queue_track(target->context.player,
                                                    queue_index, &track);
        lv_obj_t *row = lv_obj_get_child(target->list, (int32_t)row_index);
        if(row == NULL) continue;
        lv_obj_t *title = lv_obj_get_child(row, 0);
        lv_obj_t *artist = lv_obj_get_child(row, 1);
        sorane_theme_set_label(title,
            available ? nonempty(track.title, "Untitled track")
                      : "Track information unavailable",
            &lv_font_montserrat_14);
        sorane_theme_set_label(artist,
            available ? nonempty(track.artist, "Unknown artist")
                      : "Unknown artist",
            &lv_font_montserrat_14);
    }
}

void sorane_queue_create(lv_obj_t *page, const sorane_ui_context_t *context)
{
    if(page == NULL) return;
    sorane_theme_apply_page(page);
    memset(&view, 0, sizeof(view));
    view.page = page;
    if(context != NULL) view.context = *context;
    lv_obj_add_event_cb(page, on_escape, LV_EVENT_KEY, &view);

    (void)sorane_theme_icon_button(page, SORANE_ICON_BACK,
                                   90, 62, 48, 48, false, on_back, &view);
    (void)sorane_theme_label(page, "Queue", 146, 73, 138, 24,
                             &lv_font_montserrat_20, SORANE_COLOR_TEXT,
                             LV_TEXT_ALIGN_LEFT);
    (void)sorane_theme_label(page, "Now playing", 80, 122, 200, 18,
                             &lv_font_montserrat_14, SORANE_COLOR_MUTED,
                             LV_TEXT_ALIGN_LEFT);

    lv_obj_t *current_card = lv_obj_create(page);
    lv_obj_set_pos(current_card, 62, 142);
    lv_obj_set_size(current_card, 236, 58);
    lv_obj_clear_flag(current_card, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(current_card, 13, 0);
    lv_obj_set_style_bg_color(current_card, lv_color_hex(SORANE_COLOR_ACCENT_DK), 0);
    lv_obj_set_style_bg_opa(current_card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(current_card, lv_color_hex(SORANE_COLOR_ACCENT), 0);
    lv_obj_set_style_border_width(current_card, 1, 0);
    lv_obj_set_style_pad_all(current_card, 0, 0);

    view.current_title = sorane_theme_label(current_card, "", 12, 8, 212, 22,
        &lv_font_montserrat_16, SORANE_COLOR_TEXT, LV_TEXT_ALIGN_LEFT);
    view.current_context = sorane_theme_label(current_card, "", 12, 33, 212, 18,
        &lv_font_montserrat_14, SORANE_COLOR_MUTED, LV_TEXT_ALIGN_LEFT);
    view.empty_current = sorane_theme_label(current_card, "", 12, 17, 212, 24,
        &lv_font_montserrat_16, SORANE_COLOR_TEXT, LV_TEXT_ALIGN_LEFT);

    view.up_next_heading = sorane_theme_label(page, "UP NEXT", QUEUE_LIST_X,
        202, QUEUE_LIST_WIDTH, 18, &lv_font_montserrat_14,
        SORANE_COLOR_MUTED, LV_TEXT_ALIGN_LEFT);

    view.list = lv_obj_create(page);
    lv_obj_set_pos(view.list, QUEUE_LIST_X, QUEUE_LIST_Y);
    lv_obj_set_size(view.list, QUEUE_LIST_WIDTH, QUEUE_LIST_HEIGHT);
    lv_obj_add_flag(view.list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(view.list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(view.list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_opa(view.list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(view.list, 0, 0);
    lv_obj_set_style_pad_all(view.list, 0, 0);
    lv_obj_set_style_bg_color(view.list, lv_color_hex(SORANE_COLOR_ACCENT),
                              LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(view.list, LV_OPA_50, LV_PART_SCROLLBAR);
    lv_obj_set_style_width(view.list, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(view.list, LV_RADIUS_CIRCLE, LV_PART_SCROLLBAR);

    view.empty_queue = sorane_theme_label(page, "", QUEUE_LIST_X, 244,
        QUEUE_LIST_WIDTH, 20, &lv_font_montserrat_14,
        SORANE_COLOR_MUTED, LV_TEXT_ALIGN_LEFT);
    refresh_view(&view);
}

void sorane_queue_refresh(lv_obj_t *page, const sorane_ui_context_t *context)
{
    if(page == NULL || view.page != page) return;
    if(context != NULL) view.context = *context;
    refresh_view(&view);
}
