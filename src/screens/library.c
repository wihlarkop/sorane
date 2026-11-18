#include "screens.h"

#include <stdio.h>
#include <string.h>

#include "demo_library.h"
#include "library/demo_search.h"

enum {
    LIBRARY_LIST_X = 74,
    LIBRARY_LIST_Y = 150,
    LIBRARY_LIST_WIDTH = 212,
    LIBRARY_LIST_HEIGHT = 144,
    LIBRARY_DETAIL_LIST_X = 70,
    LIBRARY_DETAIL_LIST_WIDTH = 220,
    LIBRARY_ROW_HEIGHT = 48,
    MAX_ITEMS = 64,
    ALPHABET_BUCKETS = 28,
    MAX_NAV_DEPTH = 2,
    HOLD_MS = 450,
    HOLD_SLOP = 10,
    SEARCH_ROW_HEIGHT = 48,
    SEARCH_LIST_HEIGHT = 3 * SEARCH_ROW_HEIGHT
};

typedef enum {
    LIBRARY_ROOT = 0,
    LIBRARY_ALBUM_DETAIL,
    LIBRARY_ARTIST_DETAIL
} library_mode_t;

typedef struct {
    library_mode_t mode;
    const char *detail_id;
    int scroll_y;
    size_t selected;
} library_history_entry_t;

typedef enum {
    ITEM_ALBUM = 0,
    ITEM_ARTIST,
    ITEM_TRACK
} library_item_kind_t;

typedef struct {
    const char *id;
    const char *title;
    const char *subtitle;
    char bucket;
    library_item_kind_t kind;
} library_item_t;

typedef struct {
    lv_obj_t *page;
    sorane_ui_context_t context;
    lv_obj_t *title;
    lv_obj_t *category_label;
    lv_obj_t *hint;
    lv_obj_t *detail_title;
    lv_obj_t *detail_context;
    lv_obj_t *az_popup;
    lv_obj_t *az_hint;
    lv_obj_t *scrub_row;
    lv_obj_t *az_letter;
    lv_obj_t *list;
    lv_obj_t *search_ring;
    lv_obj_t *search_launcher;
    lv_obj_t *search_panel;
    lv_obj_t *search_query;
    lv_obj_t *search_list;
    lv_obj_t *search_message;
    lv_obj_t *search_help;
    lv_obj_t *search_count;
    lv_obj_t *search_rows[SORANE_LIBRARY_SEARCH_MAX_RESULTS];
    lv_obj_t *search_focus;
    sorane_demo_search_catalog_t search_catalog;
    sorane_library_search_result_t search_results;
    bool searching;
    bool search_composing;
    lv_timer_t *feedback_timer;
    sorane_demo_kind_t category;
    library_mode_t mode;
    const char *detail_id;
    int root_scroll_y;
    size_t root_selected;
    int detail_scroll_y;
    size_t detail_selected;
    library_history_entry_t history[MAX_NAV_DEPTH];
    size_t history_depth;
    library_item_t items[MAX_ITEMS];
    size_t item_count;
    lv_obj_t *row_buttons[MAX_ITEMS];
    lv_obj_t *selection_marks[MAX_ITEMS];
    bool rendering;
    bool press_active;
    bool scrub_active;
    lv_obj_t *ignore_next_click;
    lv_indev_t *press_indev;
    lv_timer_t *hold_timer;
    lv_point_t press_origin;
    lv_point_t mode_press_origin;
    bool mode_press_active;
    bool mode_swiping;
    lv_obj_t *mode_press_row;
    sorane_demo_kind_t pending_category;
    bool edge_press_active;
    char scrub_bucket;
    char shown_bucket;
} library_view_t;

typedef struct {
    library_view_t *target;
    library_mode_t mode;
    const char *detail_id;
} pending_detail_t;

static library_view_t view;
static const char *const category_labels[] = { "Albums", "Artists", "Tracks" };
static const char bucket_labels[ALPHABET_BUCKETS + 1] = "#ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const char library_hint[] = "Hold a row for A-Z";

static void set_mode(library_view_t *target, library_mode_t mode, const char *detail_id);
static void on_row_clicked(lv_event_t *event);
static void on_az_input(lv_event_t *event);
static void cancel_scrub(library_view_t *target);
static void arm_scrub(lv_timer_t *timer);
static void show_search(library_view_t *target);
static void close_search(library_view_t *target);

static void apply_pending_detail(void *user_data)
{
    pending_detail_t *pending = user_data;
    if(pending == NULL) return;
    set_mode(pending->target, pending->mode, pending->detail_id);
    lv_free(pending);
}

static void defer_detail(library_view_t *target, library_mode_t mode,
                         const char *detail_id)
{
    pending_detail_t *pending = lv_malloc(sizeof(*pending));
    if(pending == NULL) return;
    pending->target = target;
    pending->mode = mode;
    pending->detail_id = detail_id;
    (void)lv_async_call(apply_pending_detail, pending);
}

static sorane_demo_kind_t category_for_index(size_t index)
{
    if(index > SORANE_DEMO_TRACKS) return SORANE_DEMO_ALBUMS;
    return (sorane_demo_kind_t)index;
}

static char bucket_for_title(const char *title)
{
    if(title == NULL || title[0] == '\0') return '\0';
    unsigned char first = (unsigned char)title[0];
    if(first >= 0x80u) return '\0';
    if(first >= 'a' && first <= 'z') return (char)(first - 'a' + 'A');
    if(first >= 'A' && first <= 'Z') return (char)first;
    return '#';
}

static void append_item(library_view_t *target, const char *id,
                        const char *title, const char *subtitle,
                        char bucket, library_item_kind_t kind)
{
    if(target->item_count >= MAX_ITEMS || id == NULL || id[0] == '\0') return;
    if(bucket != '\0' && bucket != '#' && (bucket < 'A' || bucket > 'Z')) {
        bucket = bucket_for_title(title);
    }
    library_item_t *item = &target->items[target->item_count++];
    item->id = id;
    item->title = title;
    item->subtitle = subtitle;
    item->bucket = bucket;
    item->kind = kind;
}

static void populate_items(library_view_t *target)
{
    target->item_count = 0;
    if(target->mode == LIBRARY_ROOT) {
        size_t count = sorane_demo_count(target->category);
        for(size_t i = 0; i < count && i < MAX_ITEMS; ++i) {
            const sorane_demo_row_t *row = sorane_demo_row(target->category, i);
            if(row == NULL) continue;
            library_item_kind_t kind = target->category == SORANE_DEMO_ALBUMS
                ? ITEM_ALBUM : target->category == SORANE_DEMO_ARTISTS
                    ? ITEM_ARTIST : ITEM_TRACK;
            char bucket = row->bucket;
            if(bucket != '\0' && bucket != '#' && (bucket < 'A' || bucket > 'Z')) {
                bucket = bucket_for_title(row->title);
            }
            append_item(target, row->id, row->title, row->subtitle, bucket, kind);
        }
        return;
    }

    if(target->mode == LIBRARY_ALBUM_DETAIL) {
        const sorane_demo_album_t *album = sorane_demo_album(target->detail_id);
        if(album == NULL) return;
        size_t count = sorane_demo_album_track_count(target->detail_id);
        for(size_t i = 0; i < count && i < MAX_ITEMS; ++i) {
            const sorane_demo_track_t *track = sorane_demo_album_track(target->detail_id, i);
            if(track != NULL) {
                append_item(target, track->id, track->title, track->artist,
                            bucket_for_title(track->title), ITEM_TRACK);
            }
        }
        return;
    }

    const sorane_demo_artist_t *artist = sorane_demo_artist(target->detail_id);
    if(artist == NULL) return;
    size_t album_count = sorane_demo_artist_album_count(target->detail_id);
    for(size_t i = 0; i < album_count && i < MAX_ITEMS; ++i) {
        const sorane_demo_album_t *album = sorane_demo_artist_album(target->detail_id, i);
        if(album != NULL) {
            append_item(target, album->id, album->title, "ALBUM",
                        bucket_for_title(album->title), ITEM_ALBUM);
        }
    }
    size_t track_count = sorane_demo_artist_track_count(target->detail_id);
    for(size_t i = 0; i < track_count && i < MAX_ITEMS; ++i) {
        const sorane_demo_track_t *track = sorane_demo_artist_track(target->detail_id, i);
        if(track != NULL) {
            append_item(target, track->id, track->title, "TRACK",
                        bucket_for_title(track->title), ITEM_TRACK);
        }
    }
}

static size_t current_selection(const library_view_t *target)
{
    return target->mode == LIBRARY_ROOT ? target->root_selected : target->detail_selected;
}

static void style_row_selection(library_view_t *target, size_t index, bool selected)
{
    if(index >= MAX_ITEMS || target->row_buttons[index] == NULL) return;
    lv_obj_t *button = target->row_buttons[index];
    lv_obj_set_style_bg_color(button,
                              lv_color_hex(selected ? SORANE_COLOR_SURFACE
                                                    : SORANE_COLOR_BACKGROUND), 0);
    if(target->selection_marks[index] != NULL) {
        if(selected) lv_obj_clear_flag(target->selection_marks[index], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(target->selection_marks[index], LV_OBJ_FLAG_HIDDEN);
    }
}

static void set_current_selection(library_view_t *target, size_t selected)
{
    size_t previous = current_selection(target);
    if(target->mode == LIBRARY_ROOT) target->root_selected = selected;
    else target->detail_selected = selected;

    if(previous != selected) style_row_selection(target, previous, false);
    style_row_selection(target, selected, true);
}

static int current_scroll(const library_view_t *target)
{
    return target->list != NULL ? lv_obj_get_scroll_y(target->list) : 0;
}

static void remember_current(library_view_t *target)
{
    if(target->history_depth >= MAX_NAV_DEPTH) return;
    library_history_entry_t *entry = &target->history[target->history_depth++];
    entry->mode = target->mode;
    entry->detail_id = target->detail_id;
    entry->scroll_y = current_scroll(target);
    entry->selected = current_selection(target);
}

static void restore_history_entry(library_view_t *target,
                                  const library_history_entry_t *entry)
{
    if(entry->mode == LIBRARY_ROOT) {
        target->root_selected = entry->selected;
        target->root_scroll_y = entry->scroll_y;
    }
    else {
        target->detail_selected = entry->selected;
        target->detail_scroll_y = entry->scroll_y;
    }
}

static void render_list(library_view_t *target, int restore_scroll)
{
    if(target->list == NULL) return;
    if(target->press_active || target->feedback_timer != NULL) {
        cancel_scrub(target);
    }
    target->rendering = true;
    lv_obj_clean(target->list);
    bool root = target->mode == LIBRARY_ROOT;
    int list_x = root ? LIBRARY_LIST_X : LIBRARY_DETAIL_LIST_X;
    int list_width = root ? LIBRARY_LIST_WIDTH : LIBRARY_DETAIL_LIST_WIDTH;
    lv_obj_set_x(target->list, list_x);
    lv_obj_set_y(target->list, root ? LIBRARY_LIST_Y : 124);
    lv_obj_set_width(target->list, list_width);
    memset(target->row_buttons, 0, sizeof(target->row_buttons));
    memset(target->selection_marks, 0, sizeof(target->selection_marks));
    populate_items(target);
    for(size_t i = 0; i < target->item_count; ++i) {
        const library_item_t *item = &target->items[i];
        int y = (int)i * LIBRARY_ROW_HEIGHT;
        const char *title = item->title != NULL && item->title[0] != '\0'
            ? item->title : "Untitled";
        const bool selected = i == current_selection(target);
        char value[24] = "";
        const char *trailing = NULL;
        const char *metadata = item->subtitle;
        if(item->kind == ITEM_TRACK) {
            const sorane_demo_track_t *track = sorane_demo_track(item->id);
            if(track != NULL) {
                unsigned total_seconds = track->duration_ms / 1000u;
                (void)snprintf(value, sizeof(value), "%u:%02u",
                               total_seconds / 60u, total_seconds % 60u);
                trailing = value;
            }
        }
        if(root && item->kind == ITEM_ALBUM) {
            const sorane_demo_album_t *album = sorane_demo_album(item->id);
            if(album != NULL) metadata = album->artist;
            size_t tracks = sorane_demo_album_track_count(item->id);
            (void)snprintf(value, sizeof(value), "%zu %s", tracks,
                           tracks == 1u ? "track" : "tracks");
            trailing = value;
        }
        lv_obj_t *button = root
            ? sorane_theme_catalog_row(target->list, y, title, metadata,
                                       trailing, on_row_clicked, target)
            : sorane_theme_flat_row(target->list,
            0, y, list_width, LIBRARY_ROW_HEIGHT,
            title, metadata, trailing, SORANE_ROW_DEFAULT, false,
            on_row_clicked, target);
        if(button == NULL) continue;
        target->row_buttons[i] = button;
        if(selected)
            lv_obj_set_style_bg_color(button, lv_color_hex(SORANE_COLOR_SURFACE), 0);
        lv_obj_t *mark = lv_obj_create(button);
        if(mark != NULL) {
            target->selection_marks[i] = mark;
            lv_obj_set_pos(mark, 0, 10);
            lv_obj_set_size(mark, 3, 28);
            lv_obj_clear_flag(mark, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_style_radius(mark, 1, 0);
            lv_obj_set_style_bg_color(mark, lv_color_hex(SORANE_COLOR_ACCENT), 0);
            lv_obj_set_style_bg_opa(mark, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(mark, 0, 0);
            if(!selected) lv_obj_add_flag(mark, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if(target->item_count == 0u) {
        const char *empty_text = target->mode == LIBRARY_ALBUM_DETAIL
            ? "No tracks in this album"
            : target->mode == LIBRARY_ARTIST_DETAIL
                ? "No albums or tracks for this artist"
                : "Nothing here yet";
        (void)sorane_theme_label(target->list, empty_text, 8, 14,
                                 list_width - 16, 24,
                                 &lv_font_montserrat_16,
                                 SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    }
    lv_obj_scroll_to_y(target->list, restore_scroll, LV_ANIM_OFF);
    target->rendering = false;
    int actual_scroll = lv_obj_get_scroll_y(target->list);
    if(target->mode == LIBRARY_ROOT) target->root_scroll_y = actual_scroll;
    else target->detail_scroll_y = actual_scroll;
}

static void update_title(library_view_t *target)
{
    if(target->mode == LIBRARY_ROOT) {
        sorane_theme_set_label(target->title, "Library",
                               &lv_font_montserrat_20);
        lv_obj_set_pos(target->title, 80, 52);
        lv_obj_set_size(target->title, 200, 28);
        sorane_theme_set_label(target->category_label, category_labels[target->category],
                               &lv_font_montserrat_14);
        lv_obj_clear_flag(target->title, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(target->category_label, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(target->hint, LV_OBJ_FLAG_HIDDEN);
        if(target->search_launcher != NULL)
            lv_obj_clear_flag(target->search_launcher, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(target->search_ring, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(target->detail_title, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(target->detail_context, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    if(target->search_launcher != NULL)
        lv_obj_add_flag(target->search_launcher, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(target->search_ring, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(target->category_label, LV_OBJ_FLAG_HIDDEN);

    const char *detail_name = "Untitled";
    char context_text[128];
    const char *heading = target->mode == LIBRARY_ALBUM_DETAIL
        ? "ALBUM DETAIL" : "ARTIST DETAIL";
    if(target->mode == LIBRARY_ALBUM_DETAIL) {
        const sorane_demo_album_t *album = sorane_demo_album(target->detail_id);
        if(album != NULL && album->title != NULL && album->title[0] != '\0') {
            detail_name = album->title;
        }
        const char *artist_name = album != NULL && album->artist != NULL
            ? album->artist : "";
        size_t track_count = sorane_demo_album_track_count(target->detail_id);
        if(artist_name[0] != '\0') {
            (void)snprintf(context_text, sizeof(context_text), "%s / %zu tracks",
                           artist_name, track_count);
        }
        else {
            (void)snprintf(context_text, sizeof(context_text), "%zu tracks", track_count);
        }
    }
    else {
        const sorane_demo_artist_t *artist = sorane_demo_artist(target->detail_id);
        if(artist != NULL && artist->name != NULL && artist->name[0] != '\0') {
            detail_name = artist->name;
        }
        (void)snprintf(context_text, sizeof(context_text), "%zu albums / %zu tracks",
                       sorane_demo_artist_album_count(target->detail_id),
                       sorane_demo_artist_track_count(target->detail_id));
    }

    sorane_theme_set_label(target->title, heading, &lv_font_montserrat_14);
    lv_obj_set_pos(target->title, 96, 49);
    lv_obj_set_size(target->title, 168, 18);
    lv_obj_set_pos(target->detail_title, 80, 72);
    lv_obj_set_pos(target->detail_context, 80, 102);
    sorane_theme_set_label(target->detail_title, detail_name, &lv_font_montserrat_20);
    sorane_theme_set_label(target->detail_context, context_text, &lv_font_montserrat_14);
    lv_obj_clear_flag(target->title, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(target->hint, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(target->detail_title, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(target->detail_context, LV_OBJ_FLAG_HIDDEN);
}

static void set_mode(library_view_t *target, library_mode_t mode, const char *detail_id)
{
    target->mode = mode;
    target->detail_id = detail_id;
    if(target->search_panel != NULL) {
        lv_obj_add_flag(target->search_panel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(target->list, LV_OBJ_FLAG_HIDDEN);
    }
    update_title(target);
    render_list(target, mode == LIBRARY_ROOT ? target->root_scroll_y : target->detail_scroll_y);
    if(mode == LIBRARY_ROOT && target->searching) {
        show_search(target);
        return;
    }
    if(mode == LIBRARY_ROOT) {
        size_t selected = current_selection(target);
        if(selected < target->item_count && target->row_buttons[selected] != NULL) {
            lv_group_focus_obj(target->row_buttons[selected]);
        }
    }
}

static void on_list_scroll(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_SCROLL) return;
    library_view_t *target = lv_event_get_user_data(event);
    if(target == NULL || target->list == NULL || target->rendering) return;
    int scroll_y = lv_obj_get_scroll_y(target->list);
    if(target->mode == LIBRARY_ROOT) target->root_scroll_y = scroll_y;
    else target->detail_scroll_y = scroll_y;
}

static void navigate_to_track(library_view_t *target, const char *track_id)
{
    const sorane_demo_track_t *track = sorane_demo_track(track_id);
    if(track == NULL || track->id == NULL || track->id[0] == '\0' ||
       target->context.player == NULL ||
       !sorane_player_select_track(target->context.player, track->id)) return;
    if(target->context.navigate != NULL) {
        target->context.navigate(target->context.user_data, SORANE_DEST_NOW_PLAYING);
    }
}

static void on_search_result(lv_event_t *event)
{
    library_view_t *target = lv_event_get_user_data(event);
    lv_obj_t *row = lv_event_get_current_target(event);
    size_t index = 0;
    while(index < target->search_results.count && target->search_rows[index] != row)
        ++index;
    if(index == target->search_results.count) return;

    if(lv_event_get_code(event) == LV_EVENT_KEY) {
        uint32_t key = lv_event_get_key(event);
        if(key == LV_KEY_UP && index > 0) --index;
        else if(key == LV_KEY_DOWN && index + 1 < target->search_results.count) ++index;
        else return;
        if(target->search_rows[index] != NULL) {
            lv_group_focus_obj(target->search_rows[index]);
            lv_obj_scroll_to_view(target->search_rows[index], LV_ANIM_OFF);
        }
        lv_event_stop_bubbling(event);
        return;
    }

    target->search_focus = row;
    const sorane_library_search_item_t *result = target->search_results.items[index];
    if(result->kind == SORANE_LIBRARY_SEARCH_TRACK) {
        navigate_to_track(target, result->id);
    }
    else {
        remember_current(target);
        target->detail_selected = 0;
        target->detail_scroll_y = 0;
        library_mode_t mode = result->kind == SORANE_LIBRARY_SEARCH_ALBUM
            ? LIBRARY_ALBUM_DETAIL : LIBRARY_ARTIST_DETAIL;
        defer_detail(target, mode, result->id);
    }
}

static void update_search(library_view_t *target)
{
    const char *query = lv_textarea_get_text(target->search_query);
    sorane_library_search_status_t status = sorane_library_search(
        target->search_catalog.items, target->search_catalog.count,
        query, strlen(query), SORANE_LIBRARY_SEARCH_MAX_RESULTS, &target->search_results);
    lv_obj_clean(target->search_list);
    memset(target->search_rows, 0, sizeof(target->search_rows));
    target->search_focus = target->search_query;
    bool show_results = status == SORANE_LIBRARY_SEARCH_OK &&
                        target->search_results.count != 0;
    if(!show_results) {
        sorane_theme_set_label(target->search_message,
            status == SORANE_LIBRARY_SEARCH_OK ? "No matches" : "Search unavailable",
            &lv_font_montserrat_20);
        lv_obj_clear_flag(target->search_message, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(target->search_help, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(target->search_list, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(target->search_count, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    lv_obj_add_flag(target->search_message, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(target->search_help, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(target->search_list, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(target->search_count, LV_OBJ_FLAG_HIDDEN);
    for(size_t i = 0; i < target->search_results.count; ++i) {
        const sorane_library_search_item_t *result = target->search_results.items[i];
        char metadata[2 * SORANE_LIBRARY_SEARCH_MAX_TEXT_BYTES + 4];
        char duration[16] = "";
        const char *artist = result->artist != NULL ? result->artist : "";
        const char *album = result->album != NULL ? result->album : "";
        (void)snprintf(metadata, sizeof(metadata), "%s%s%s", artist,
                       *artist && *album ? " / " : "", album);
        if(result->kind == SORANE_LIBRARY_SEARCH_TRACK) {
            const sorane_demo_track_t *track = sorane_demo_track(result->id);
            if(track != NULL) {
                unsigned seconds = track->duration_ms / 1000u;
                (void)snprintf(duration, sizeof(duration), "%u:%02u",
                               seconds / 60u, seconds % 60u);
            }
        }
        else if(result->kind == SORANE_LIBRARY_SEARCH_ARTIST) {
            (void)snprintf(metadata, sizeof(metadata), "%zu albums / %zu tracks",
                           sorane_demo_artist_album_count(result->id),
                           sorane_demo_artist_track_count(result->id));
        }
        lv_obj_t *row = sorane_theme_catalog_row(target->search_list,
            (int)i * SEARCH_ROW_HEIGHT, result->name, metadata, duration,
            on_search_result, target);
        if(row != NULL) {
            lv_obj_add_flag(row, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
            lv_obj_add_event_cb(row, on_search_result, LV_EVENT_KEY, target);
        }
        target->search_rows[i] = row;
    }
    lv_obj_scroll_to_y(target->search_list, 0, LV_ANIM_OFF);
    char count[24];
    (void)snprintf(count, sizeof(count), "%zu%s %s", target->search_results.count,
                   target->search_results.truncated ? "+" : "",
                   target->search_results.count == 1u ? "match" : "matches");
    sorane_theme_set_label(target->search_count, count, &lv_font_montserrat_12);
}

static void show_search(library_view_t *target)
{
    lv_obj_add_flag(target->title, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(target->category_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(target->hint, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(target->list, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(target->search_launcher, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(target->search_panel, LV_OBJ_FLAG_HIDDEN);
    int scroll = lv_obj_get_scroll_y(target->search_list);
    lv_group_focus_obj(target->search_focus != NULL ? target->search_focus
                                                    : target->search_query);
    lv_obj_scroll_to_y(target->search_list, scroll, LV_ANIM_OFF);
}

static void close_search(library_view_t *target)
{
    target->searching = false;
    target->search_composing = false;
    lv_obj_add_flag(target->search_panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(target->list, LV_OBJ_FLAG_HIDDEN);
    update_title(target);
    lv_group_focus_obj(target->search_launcher);
}

static void on_search_launcher(lv_event_t *event)
{
    library_view_t *target = lv_event_get_user_data(event);
    cancel_scrub(target);
    lv_textarea_set_text(target->search_query, "");
    target->searching = true;
    target->search_focus = target->search_query;
    show_search(target);
    update_search(target);
}

static void on_search_query(lv_event_t *event)
{
    library_view_t *target = lv_event_get_user_data(event);
    if(lv_event_get_code(event) == LV_EVENT_DEFOCUSED) {
        target->search_composing = false;
        return;
    }
    const char *query = lv_textarea_get_text(target->search_query);
    lv_obj_set_style_text_font(target->search_query,
        sorane_theme_font_for_text(query, &lv_font_montserrat_14), 0);
    if(target->searching) update_search(target);
}

/* Match Unicode scalar values without normalizing them. Disallow controls in
 * the single-line query. A text commit is accepted or rejected as a unit. */
static bool valid_query_insert(const char *text, size_t remaining)
{
    const unsigned char *p = (const unsigned char *)text;
    while(*p != 0) {
        unsigned lead = *p++;
        unsigned tail = 0;
        unsigned low = 0x80, high = 0xbf;
        if(lead < 0x20 || lead == 0x7f) return false;
        if(lead >= 0xc2 && lead <= 0xdf) tail = 1;
        else if(lead >= 0xe0 && lead <= 0xef) {
            tail = 2;
            if(lead == 0xe0) low = 0xa0;
            if(lead == 0xed) high = 0x9f;
        }
        else if(lead >= 0xf0 && lead <= 0xf4) {
            tail = 3;
            if(lead == 0xf0) low = 0x90;
            if(lead == 0xf4) high = 0x8f;
        }
        else if(lead >= 0x80) return false;
        if(remaining <= tail) return false;
        remaining -= tail + 1;
        for(unsigned i = 0; i < tail; ++i) {
            if(*p < low || *p > high) return false;
            ++p;
            low = 0x80;
            high = 0xbf;
        }
    }
    return true;
}

static void on_query_insert(lv_event_t *event)
{
    lv_obj_t *field = lv_event_get_current_target(event);
    const char *input = lv_event_get_param(event);
    if(input == NULL || (input[0] == LV_KEY_DEL && input[1] == '\0')) return;
    size_t used = strlen(lv_textarea_get_text(field));
    if(!valid_query_insert(input, SORANE_LIBRARY_SEARCH_MAX_QUERY_BYTES - used))
        lv_textarea_set_insert_replace(field, "");
}

static void draw_magnifier_handle(lv_event_t *event)
{
    lv_obj_t *handle = lv_event_get_current_target(event);
    lv_area_t area;
    lv_obj_get_coords(handle, &area);
    lv_draw_rect_dsc_t dot;
    lv_draw_rect_dsc_init(&dot);
    dot.bg_color = lv_color_hex(SORANE_COLOR_ACCENT_DK);
    dot.radius = 1;
    for(int offset = 0; offset < 6; ++offset) {
        lv_area_t pixel = {area.x1 + offset, area.y1 + offset,
                           area.x1 + offset + 2, area.y1 + offset + 2};
        lv_draw_rect(lv_event_get_layer(event), &dot, &pixel);
    }
}

static void make_magnifier(lv_obj_t *parent, int x, int y)
{
    lv_obj_t *lens = lv_obj_create(parent);
    lv_obj_remove_style_all(lens);
    lv_obj_set_pos(lens, x + 2, y + 2);
    lv_obj_set_size(lens, 12, 12);
    lv_obj_clear_flag(lens, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(lens, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(lens, 2, 0);
    lv_obj_set_style_border_color(lens, lv_color_hex(SORANE_COLOR_ACCENT_DK), 0);
    lv_obj_t *handle = lv_obj_create(parent);
    lv_obj_remove_style_all(handle);
    lv_obj_set_pos(handle, x + 11, y + 11);
    lv_obj_set_size(handle, 8, 8);
    lv_obj_clear_flag(handle, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(handle, draw_magnifier_handle, LV_EVENT_DRAW_MAIN, NULL);
}

static void create_search(library_view_t *target)
{
    target->search_panel = lv_obj_create(target->page);
    lv_obj_remove_style_all(target->search_panel);
    lv_obj_set_pos(target->search_panel, 0, 0);
    lv_obj_set_size(target->search_panel, 360, 360);
    lv_obj_clear_flag(target->search_panel, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(target->search_panel, LV_OBJ_FLAG_EVENT_BUBBLE | LV_OBJ_FLAG_HIDDEN);
    (void)sorane_theme_label(target->search_panel, "Search", 108, 52, 144, 28,
        &lv_font_montserrat_20, SORANE_COLOR_TEXT, LV_TEXT_ALIGN_CENTER);
    target->search_query = lv_textarea_create(target->search_panel);
    lv_textarea_set_one_line(target->search_query, true);
    lv_obj_set_pos(target->search_query, 78, 89);
    lv_obj_set_size(target->search_query, 204, 48);
    lv_obj_set_style_pad_left(target->search_query, 38, 0);
    lv_obj_set_style_pad_right(target->search_query, 12, 0);
    lv_obj_set_style_pad_top(target->search_query, 14, 0);
    lv_obj_set_style_pad_bottom(target->search_query, 0, 0);
    lv_obj_set_style_radius(target->search_query, 24, 0);
    lv_obj_set_style_bg_color(target->search_query, lv_color_hex(SORANE_COLOR_SURFACE_2), 0);
    lv_obj_set_style_border_color(target->search_query, lv_color_hex(SORANE_COLOR_ACCENT_DK), 0);
    lv_obj_set_style_border_width(target->search_query, 1, 0);
    lv_obj_set_style_border_width(target->search_query, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(target->search_query, 0, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(target->search_query, 0, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_width(target->search_query, 0,
                                   LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY);
    lv_obj_set_style_text_color(target->search_query, lv_color_hex(SORANE_COLOR_TEXT), 0);
    lv_obj_set_style_text_color(target->search_query, lv_color_hex(SORANE_COLOR_MUTED),
                                LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_add_flag(target->search_query, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_textarea_set_text_selection(target->search_query, true);
    lv_textarea_set_placeholder_text(target->search_query, "Title, artist or album");
    lv_obj_add_event_cb(target->search_query, on_query_insert, LV_EVENT_INSERT, NULL);
    lv_obj_add_event_cb(target->search_query, on_search_query, LV_EVENT_VALUE_CHANGED, target);
    lv_obj_add_event_cb(target->search_query, on_search_query, LV_EVENT_DEFOCUSED, target);
    make_magnifier(target->search_panel, 90, 103);

    target->search_list = lv_obj_create(target->search_panel);
    lv_obj_remove_style_all(target->search_list);
    lv_obj_set_pos(target->search_list, 74, 150);
    lv_obj_set_size(target->search_list, 212, SEARCH_LIST_HEIGHT);
    lv_obj_set_scroll_dir(target->search_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(target->search_list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(target->search_list, LV_OBJ_FLAG_SCROLL_ELASTIC |
                                          LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_add_flag(target->search_list, LV_OBJ_FLAG_EVENT_BUBBLE);
    target->search_count = sorane_theme_label(target->search_panel, "", 116, 302, 128, 17,
        &lv_font_montserrat_12, SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    target->search_message = sorane_theme_label(target->search_panel, "No matches",
        78, 173, 204, 29, &lv_font_montserrat_20, SORANE_COLOR_TEXT, LV_TEXT_ALIGN_CENTER);
    target->search_help = sorane_theme_label(target->search_panel,
        "Try another title, artist or album.", 63, 207, 234, 20,
        &lv_font_montserrat_12, SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    (void)sorane_demo_search_catalog_init(&target->search_catalog);
}

static void on_row_clicked(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    library_view_t *target = lv_event_get_user_data(event);
    lv_obj_t *button = lv_event_get_target(event);
    if(target == NULL || button == NULL) return;
    if(target->ignore_next_click == button) {
        target->ignore_next_click = NULL;
        return;
    }
    size_t index = 0;
    while(index < target->item_count && target->row_buttons[index] != button) ++index;
    if(index >= target->item_count) return;
    library_item_t item = target->items[index];
    if(target->mode == LIBRARY_ROOT) {
        set_current_selection(target, index);
        target->root_scroll_y = current_scroll(target);
        if(item.kind == ITEM_ALBUM) {
            remember_current(target);
            target->detail_selected = 0;
            target->detail_scroll_y = 0;
            defer_detail(target, LIBRARY_ALBUM_DETAIL, item.id);
        }
        else if(item.kind == ITEM_ARTIST) {
            remember_current(target);
            target->detail_selected = 0;
            target->detail_scroll_y = 0;
            defer_detail(target, LIBRARY_ARTIST_DETAIL, item.id);
        }
        else navigate_to_track(target, item.id);
        return;
    }
    set_current_selection(target, index);
    target->detail_scroll_y = current_scroll(target);
    if(item.kind == ITEM_ALBUM) {
        remember_current(target);
        target->detail_selected = 0;
        target->detail_scroll_y = 0;
        defer_detail(target, LIBRARY_ALBUM_DETAIL, item.id);
    }
    else if(item.kind == ITEM_TRACK) {
        navigate_to_track(target, item.id);
    }
}

static void go_back(library_view_t *target)
{
    if(target->mode != LIBRARY_ROOT) {
        if(target->history_depth == 0) return;
        library_history_entry_t entry = target->history[--target->history_depth];
        restore_history_entry(target, &entry);
        set_mode(target, entry.mode, entry.detail_id);
        return;
    }
    if(target->searching) {
        close_search(target);
        return;
    }
    if(target->context.navigate != NULL) {
        target->context.navigate(target->context.user_data, SORANE_DEST_HOME);
    }
}

static void deferred_back(void *user_data)
{
    go_back(user_data);
}

static void on_escape(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_KEY) return;
    uint32_t key = lv_event_get_key(event);
    if(key != LV_KEY_ESC && key != LV_KEY_BACKSPACE) return;
    library_view_t *target = lv_event_get_user_data(event);
    if(target == NULL) return;
    if(target->searching && target->mode == LIBRARY_ROOT) {
        if(key == LV_KEY_ESC) {
            if(target->search_composing) target->search_composing = false;
            else close_search(target);
        }
        lv_event_stop_bubbling(event);
        return;
    }
    if(target->press_active || target->scrub_active) {
        cancel_scrub(target);
        return;
    }
    if(target->mode == LIBRARY_ROOT) go_back(target);
    else (void)lv_async_call(deferred_back, target);
}

static void on_library_key(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_KEY) return;
    library_view_t *target = lv_event_get_user_data(event);
    if(target == NULL || target->mode != LIBRARY_ROOT || target->searching) return;
    uint32_t key = lv_event_get_key(event);
    if(key != LV_KEY_LEFT && key != LV_KEY_RIGHT) return;
    int next = (int)target->category + (key == LV_KEY_RIGHT ? 1 : 2);
    if(next >= 3) next -= 3;
    target->category = category_for_index((size_t)next);
    target->root_selected = 0;
    target->root_scroll_y = 0;
    target->history_depth = 0;
    update_title(target);
    render_list(target, 0);
    lv_event_stop_bubbling(event);
}

static void on_library_edge(lv_event_t *event)
{
    library_view_t *target = lv_event_get_user_data(event);
    if(target == NULL) return;
    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_PRESS_LOST) {
        target->edge_press_active = false;
        return;
    }
    lv_indev_t *indev = lv_event_get_indev(event);
    if(indev == NULL || lv_indev_get_type(indev) != LV_INDEV_TYPE_POINTER) return;
    lv_point_t point = {0, 0};
    lv_indev_get_point(indev, &point);
    if(code == LV_EVENT_PRESSED) {
        target->mode_press_origin = point;
        target->edge_press_active = point.x >= 336;
    }
    else if(code == LV_EVENT_RELEASED && target->edge_press_active) {
        int dx = point.x - target->mode_press_origin.x;
        int dy = point.y - target->mode_press_origin.y;
        target->edge_press_active = false;
        if(dx <= -48 && -dx > (dy < 0 ? -dy : dy)) {
            go_back(target);
            lv_event_stop_bubbling(event);
        }
    }
}

static void commit_pending_category(void *user_data)
{
    library_view_t *target = user_data;
    if(target == NULL || target->mode != LIBRARY_ROOT) return;

    target->category = target->pending_category;
    target->root_selected = 0;
    target->root_scroll_y = 0;
    target->history_depth = 0;
    /* The click event has already been dispatched (or suppressed by scroll).
     * Clear a possible stale row pointer before replacing list children. */
    target->ignore_next_click = NULL;
    target->mode_press_row = NULL;
    update_title(target);
    render_list(target, 0);
}

static lv_obj_t *row_for_event_target(library_view_t *target, lv_obj_t *object)
{
    if(target == NULL || object == NULL) return NULL;
    for(size_t i = 0; i < target->item_count; ++i) {
        lv_obj_t *row = target->row_buttons[i];
        for(lv_obj_t *current = object; current != NULL && current != target->list;
            current = lv_obj_get_parent(current)) {
            if(current == row) return row;
        }
    }
    return NULL;
}

static void on_category_swipe(lv_event_t *event)
{
    library_view_t *target = lv_event_get_user_data(event);
    if(target == NULL || target->mode != LIBRARY_ROOT) return;
    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_PRESS_LOST) {
        if(target->mode_press_row != NULL &&
           target->ignore_next_click == target->mode_press_row) {
            /* LVGL will not send CLICKED after PRESS_LOST. */
            target->ignore_next_click = NULL;
        }
        target->mode_press_active = false;
        target->mode_swiping = false;
        target->mode_press_row = NULL;
        return;
    }
    lv_indev_t *indev = lv_event_get_indev(event);
    if(indev == NULL || lv_indev_get_type(indev) != LV_INDEV_TYPE_POINTER) return;
    lv_point_t point = {0, 0};
    lv_indev_get_point(indev, &point);
    if(code == LV_EVENT_PRESSED) {
        target->mode_press_origin = point;
        target->mode_press_active = true;
        target->mode_swiping = false;
        target->mode_press_row = row_for_event_target(target,
                                                       lv_event_get_target(event));
    }
    else if(target->mode_press_active && code == LV_EVENT_PRESSING) {
        int dx = point.x - target->mode_press_origin.x;
        int dy = point.y - target->mode_press_origin.y;
        int abs_dx = dx < 0 ? -dx : dx;
        int abs_dy = dy < 0 ? -dy : dy;
        if(abs_dx >= 32 && abs_dx > abs_dy) {
            target->mode_swiping = true;
            /* A horizontal mode swipe owns this release. Keep LVGL's normal
             * release dispatch so the category can commit on release; consume
             * the row click that LVGL would otherwise send immediately after. */
            target->ignore_next_click = target->mode_press_row;
        }
    }
    else if(target->mode_press_active && code == LV_EVENT_RELEASED) {
        int dx = point.x - target->mode_press_origin.x;
        if(target->mode_swiping) {
            int next = (int)target->category + (dx < 0 ? 1 : 2);
            if(next >= 3) next -= 3;
            target->pending_category = category_for_index((size_t)next);
            (void)lv_async_call(commit_pending_category, target);
        }
        target->mode_press_active = false;
        target->mode_swiping = false;
        target->mode_press_row = NULL;
    }
}

static int bucket_index(char bucket)
{
    if(bucket == '#') return 0;
    if(bucket >= 'A' && bucket <= 'Z') return 1 + bucket - 'A';
    return ALPHABET_BUCKETS - 1;
}

static char bucket_for_y(int y)
{
    int local_y = y - LIBRARY_LIST_Y;
    if(local_y < 0) local_y = 0;
    if(local_y >= LIBRARY_LIST_HEIGHT) local_y = LIBRARY_LIST_HEIGHT - 1;
    int index = local_y * ALPHABET_BUCKETS / LIBRARY_LIST_HEIGHT;
    if(index >= ALPHABET_BUCKETS) index = ALPHABET_BUCKETS - 1;
    return bucket_labels[index];
}

static int distance_squared(const lv_point_t *a, const lv_point_t *b)
{
    int dx = a->x - b->x;
    int dy = a->y - b->y;
    return dx * dx + dy * dy;
}

static size_t nearest_bucket_item(library_view_t *target, char selected,
                                  char *resolved)
{
    int start = bucket_index(selected);
    int best_distance = 2 * ALPHABET_BUCKETS;
    size_t best = target->item_count;
    char best_bucket = selected;
    for(size_t i = 0; i < target->item_count; ++i) {
        char bucket = target->items[i].bucket;
        int index = bucket_index(bucket);
        int distance = index - start;
        /* Use the next populated bucket, or the last previous bucket if
         * there is no populated bucket ahead. Do not wrap at the rail end. */
        if(distance < 0) distance = ALPHABET_BUCKETS - distance;
        if(distance < best_distance) {
            best_distance = distance;
            best = i;
            best_bucket = bucket;
        }
    }
    if(resolved != NULL) *resolved = best_bucket;
    return best;
}

static void hide_feedback(lv_timer_t *timer)
{
    library_view_t *target = lv_timer_get_user_data(timer);
    target->feedback_timer = NULL;
    sorane_theme_set_label(target->hint, library_hint, &lv_font_montserrat_14);
}

static void update_scrub_visual(library_view_t *target, char bucket)
{
    target->shown_bucket = bucket;
    (void)nearest_bucket_item(target, bucket, &target->scrub_bucket);
    char letter[] = { target->scrub_bucket, '\0' };
    const char *preview = target->scrub_bucket == '\0' ? "Other" : letter;
    char line[40];
    (void)snprintf(line, sizeof(line), "Preview %s / release to jump", preview);
    sorane_theme_set_label(target->az_hint, line, &lv_font_montserrat_14);
    sorane_theme_set_label(target->az_letter, preview,
                           target->scrub_bucket == '\0' ? &lv_font_montserrat_20
                                                        : &lv_font_montserrat_24);
}

static void cancel_scrub(library_view_t *target)
{
    lv_obj_set_scroll_dir(target->list, LV_DIR_VER);
    if(target->hold_timer != NULL) {
        lv_timer_delete(target->hold_timer);
        target->hold_timer = NULL;
    }
    if(target->feedback_timer != NULL) {
        lv_timer_delete(target->feedback_timer);
        target->feedback_timer = NULL;
    }
    sorane_theme_set_label(target->hint, library_hint, &lv_font_montserrat_14);
    lv_obj_add_flag(target->az_popup, LV_OBJ_FLAG_HIDDEN);
    if(target->scrub_row != NULL) {
        lv_obj_clear_flag(target->scrub_row, LV_OBJ_FLAG_PRESS_LOCK);
        target->scrub_row = NULL;
    }
    target->press_active = false;
    target->scrub_active = false;
    target->press_indev = NULL;
}

static void finish_scrub(library_view_t *target)
{
    char resolved = target->scrub_bucket;
    size_t index = nearest_bucket_item(target, resolved, NULL);
    cancel_scrub(target);
    if(index >= target->item_count) return;

    lv_obj_scroll_to_y(target->list, (int)index * LIBRARY_ROW_HEIGHT, LV_ANIM_OFF);
    set_current_selection(target, index);
    if(target->row_buttons[index] != NULL) lv_group_focus_obj(target->row_buttons[index]);
    int scroll_y = current_scroll(target);
    if(target->mode == LIBRARY_ROOT) target->root_scroll_y = scroll_y;
    else target->detail_scroll_y = scroll_y;
    char notice[32];
    if(resolved == '\0') (void)snprintf(notice, sizeof(notice), "Jumped to Other");
    else (void)snprintf(notice, sizeof(notice), "Jumped to %c", resolved);
    target->feedback_timer = lv_timer_create(hide_feedback, 700, target);
    if(target->feedback_timer != NULL) {
        lv_timer_set_repeat_count(target->feedback_timer, 1);
        sorane_theme_set_label(target->hint, notice, &lv_font_montserrat_14);
    }
}

static void arm_scrub(lv_timer_t *timer)
{
    library_view_t *target = lv_timer_get_user_data(timer);
    target->hold_timer = NULL;
    if(!target->press_active) return;

    lv_point_t point = { 0, 0 };
    lv_indev_get_point(target->press_indev, &point);
    if(lv_indev_get_state(target->press_indev) != LV_INDEV_STATE_PRESSED ||
       distance_squared(&point, &target->press_origin) > HOLD_SLOP * HOLD_SLOP) {
        cancel_scrub(target);
        return;
    }

    target->scrub_active = true;
    target->mode_press_active = false;
    target->mode_swiping = false;
    target->mode_press_row = NULL;
    target->ignore_next_click = target->scrub_row;
    lv_obj_add_flag(target->scrub_row, LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_clear_flag(target->az_popup, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_scroll_dir(target->list, LV_DIR_NONE);
    update_scrub_visual(target, bucket_for_y(point.y));
}

static void on_az_input(lv_event_t *event)
{
    library_view_t *target = lv_event_get_user_data(event);
    lv_event_code_t code = lv_event_get_code(event);
    lv_indev_t *indev = lv_event_get_indev(event);
    if(indev == NULL || lv_indev_get_type(indev) != LV_INDEV_TYPE_POINTER) return;

    if(code == LV_EVENT_PRESSED) {
        if(target->press_active || target->mode != LIBRARY_ROOT) return;
        lv_obj_t *row = row_for_event_target(target, lv_event_get_target(event));
        if(row == NULL) return;
        target->ignore_next_click = NULL;
        cancel_scrub(target);
        target->scrub_row = row;
        target->press_indev = indev;
        target->press_active = true;
        lv_indev_get_point(indev, &target->press_origin);
        /* Start a timer so the host need not generate mouse motion while held. */
        target->hold_timer = lv_timer_create(arm_scrub, HOLD_MS, target);
        if(target->hold_timer != NULL) lv_timer_set_repeat_count(target->hold_timer, 1);
        return;
    }

    if(!target->press_active || indev != target->press_indev) return;
    if(code == LV_EVENT_PRESS_LOST) {
        cancel_scrub(target);
        return;
    }

    lv_point_t point = { 0, 0 };
    lv_indev_get_point(indev, &point);
    if(!target->scrub_active) {
        if(code == LV_EVENT_RELEASED ||
           distance_squared(&point, &target->press_origin) > HOLD_SLOP * HOLD_SLOP)
            cancel_scrub(target);
        return;
    }

    char bucket = bucket_for_y(point.y);
    if(bucket != target->shown_bucket) update_scrub_visual(target, bucket);
    if(code == LV_EVENT_RELEASED) finish_scrub(target);
}

static void create_view(library_view_t *target, lv_obj_t *page,
                        const sorane_ui_context_t *context)
{
    memset(target, 0, sizeof(*target));
    target->page = page;
    if(context != NULL) target->context = *context;
    target->category = SORANE_DEMO_ALBUMS;
    target->mode = LIBRARY_ROOT;
    target->search_ring = lv_obj_create(page);
    lv_obj_remove_style_all(target->search_ring);
    lv_obj_set_pos(target->search_ring, 29, 29);
    lv_obj_set_size(target->search_ring, 302, 302);
    lv_obj_clear_flag(target->search_ring, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(target->search_ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_color(target->search_ring, lv_color_hex(SORANE_COLOR_RULE), 0);
    lv_obj_set_style_border_width(target->search_ring, 1, 0);
    lv_obj_add_event_cb(page, on_escape, LV_EVENT_KEY, target);

    lv_obj_add_event_cb(page, on_library_key, LV_EVENT_KEY, target);
    lv_obj_add_event_cb(page, on_library_edge, LV_EVENT_PRESSED, target);
    lv_obj_add_event_cb(page, on_library_edge, LV_EVENT_RELEASED, target);
    lv_obj_add_event_cb(page, on_library_edge, LV_EVENT_PRESS_LOST, target);
    target->title = sorane_theme_label(page, "Albums", 80, 68, 200, 28,
                                       &lv_font_montserrat_20,
                                       SORANE_COLOR_TEXT, LV_TEXT_ALIGN_CENTER);
    target->category_label = sorane_theme_label(page, "Albums", 92, 100, 122, 22,
        &lv_font_montserrat_14, SORANE_COLOR_ACCENT_DK, LV_TEXT_ALIGN_CENTER);
    target->hint = sorane_theme_label(page, library_hint, 110, 300, 140, 18,
                                      &lv_font_montserrat_12,
                                      SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    target->detail_title = sorane_theme_label(page, "", 80, 71, 200, 28,
                                              &lv_font_montserrat_20,
                                              SORANE_COLOR_TEXT, LV_TEXT_ALIGN_CENTER);
    target->detail_context = sorane_theme_label(page, "", 80, 103, 200, 18,
                                                &lv_font_montserrat_14,
                                                SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    lv_obj_add_flag(target->detail_title, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(target->detail_context, LV_OBJ_FLAG_HIDDEN);

    target->list = lv_obj_create(page);
    lv_obj_set_pos(target->list, LIBRARY_LIST_X, LIBRARY_LIST_Y);
    lv_obj_set_size(target->list, LIBRARY_LIST_WIDTH, LIBRARY_LIST_HEIGHT);
    lv_obj_add_flag(target->list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(target->list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(target->list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_opa(target->list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(target->list, 0, 0);
    lv_obj_set_style_pad_all(target->list, 0, 0);
    lv_obj_set_style_bg_color(target->list, lv_color_hex(SORANE_COLOR_ACCENT),
                              LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(target->list, LV_OPA_50, LV_PART_SCROLLBAR);
    lv_obj_set_style_width(target->list, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(target->list, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(target->list, LV_RADIUS_CIRCLE, LV_PART_SCROLLBAR);
    lv_obj_add_event_cb(target->list, on_list_scroll, LV_EVENT_SCROLL, target);
    lv_obj_add_event_cb(target->list, on_az_input, LV_EVENT_PRESSED, target);
    lv_obj_add_event_cb(target->list, on_az_input, LV_EVENT_PRESSING, target);
    lv_obj_add_event_cb(target->list, on_az_input, LV_EVENT_RELEASED, target);
    lv_obj_add_event_cb(target->list, on_az_input, LV_EVENT_PRESS_LOST, target);
    lv_obj_add_event_cb(target->list, on_category_swipe, LV_EVENT_PRESSED, target);
    lv_obj_add_event_cb(target->list, on_category_swipe, LV_EVENT_PRESSING, target);
    lv_obj_add_event_cb(target->list, on_category_swipe, LV_EVENT_RELEASED, target);
    lv_obj_add_event_cb(target->list, on_category_swipe, LV_EVENT_PRESS_LOST, target);

    target->az_popup = lv_obj_create(page);
    lv_obj_set_pos(target->az_popup, 64, 136);
    lv_obj_set_size(target->az_popup, 232, 88);
    lv_obj_clear_flag(target->az_popup, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(target->az_popup, 0, 0);
    lv_obj_set_style_radius(target->az_popup, 16, 0);
    lv_obj_set_style_border_width(target->az_popup, 1, 0);
    lv_obj_set_style_border_color(target->az_popup, lv_color_hex(SORANE_COLOR_RULE), 0);
    lv_obj_set_style_bg_color(target->az_popup, lv_color_hex(SORANE_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_opa(target->az_popup, LV_OPA_COVER, 0);
    target->az_letter = sorane_theme_label(target->az_popup, "", 8, 10, 214, 35,
        &lv_font_montserrat_24, SORANE_COLOR_ACCENT_DK, LV_TEXT_ALIGN_CENTER);
    target->az_hint = sorane_theme_label(target->az_popup, "", 8, 49, 214, 20,
        &lv_font_montserrat_14, SORANE_COLOR_TEXT, LV_TEXT_ALIGN_CENTER);
    lv_obj_add_flag(target->az_popup, LV_OBJ_FLAG_HIDDEN);
    target->search_launcher = sorane_theme_button(page, "Search Library", 218, 86, 64, 48,
                                                  false, on_search_launcher, target);
    lv_obj_add_flag(lv_obj_get_child(target->search_launcher, 0), LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_pad_all(target->search_launcher, 0, 0);
    lv_obj_set_style_shadow_width(target->search_launcher, 0, 0);
    make_magnifier(target->search_launcher, 22, 14);
    lv_obj_set_style_radius(target->search_launcher, 24, 0);
    lv_obj_set_style_bg_color(target->search_launcher, lv_color_hex(SORANE_COLOR_SURFACE), 0);
    lv_obj_set_style_border_color(target->search_launcher, lv_color_hex(SORANE_COLOR_ACCENT_DK), 0);
    lv_obj_set_style_border_width(target->search_launcher, 1, 0);
    lv_obj_set_style_outline_pad(target->search_launcher, -2, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_pad(target->search_launcher, -2, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_color(target->search_launcher, lv_color_hex(SORANE_COLOR_ACCENT_DK),
                                   LV_STATE_FOCUS_KEY);
    create_search(target);
    update_title(target);
    render_list(target, 0);
}

void sorane_library_create(lv_obj_t *page, const sorane_ui_context_t *context)
{
    if(page == NULL) return;
    create_view(&view, page, context);
}

void sorane_library_refresh(lv_obj_t *page, const sorane_ui_context_t *context)
{
    if(page == NULL || view.page != page) return;
    if(context != NULL) view.context = *context;
    if(view.mode == LIBRARY_ROOT && view.searching) {
        show_search(&view);
        return;
    }
    update_title(&view);
    render_list(&view, view.mode == LIBRARY_ROOT
                       ? view.root_scroll_y : view.detail_scroll_y);
}

bool sorane_library_search_visible(void)
{
    return view.searching && view.mode == LIBRARY_ROOT;
}

bool sorane_library_search_query_focused(void)
{
    return sorane_library_search_visible() &&
           lv_obj_has_state(view.search_query, LV_STATE_FOCUSED);
}

void sorane_library_search_commit_text(const char *text)
{
    if(text == NULL || !sorane_library_search_query_focused()) return;
    view.search_composing = false;
    size_t used = strlen(lv_textarea_get_text(view.search_query));
    if(valid_query_insert(text, SORANE_LIBRARY_SEARCH_MAX_QUERY_BYTES - used))
        lv_textarea_add_text(view.search_query, text);
}

void sorane_library_search_set_composing(bool composing)
{
    view.search_composing = composing && sorane_library_search_query_focused();
}

void sorane_library_search_wheel(int x, int y, int steps)
{
    if(!sorane_library_search_visible() ||
       lv_obj_has_flag(view.search_list, LV_OBJ_FLAG_HIDDEN)) return;
    lv_area_t area;
    lv_obj_get_coords(view.search_list, &area);
    if(x < area.x1 || x > area.x2 || y < area.y1 || y > area.y2) return;
    if(steps < -3) steps = -3;
    if(steps > 3) steps = 3;
    lv_obj_scroll_by_bounded(view.search_list, 0, steps * SEARCH_ROW_HEIGHT, LV_ANIM_OFF);
}
