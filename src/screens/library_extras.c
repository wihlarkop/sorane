#include "screens.h"

#include <stdio.h>
#include <string.h>

#include "demo_collections.h"
#include "demo_library.h"

enum {
    LIST_X = 84,
    LIST_Y = 112,
    LIST_WIDTH = 192,
    ROW_HEIGHT = 48,
    LIST_HEIGHT = 3 * ROW_HEIGHT,
    MAX_ROWS = 32,
    MODE_COUNT = 3
};

typedef enum {
    COLLECTIONS_CATEGORIES = 0,
    COLLECTIONS_ROOT,
    COLLECTIONS_TRACKS
} collection_screen_mode_t;

typedef enum {
    ROW_CATEGORY = 0,
    ROW_COLLECTION,
    ROW_TRACK
} collection_row_action_kind_t;

typedef struct {
    collection_row_action_kind_t action;
    sorane_demo_collection_kind_t collection_kind;
    const char *id;
} collection_row_action_t;

typedef struct {
    collection_screen_mode_t mode;
    sorane_demo_collection_kind_t kind;
    char detail_id[SORANE_PLAYER_TRACK_ID_CAP];
} pending_transition_t;

typedef struct {
    lv_obj_t *page;
    sorane_ui_context_t context;
    lv_obj_t *title;
    lv_obj_t *subtitle;
    lv_obj_t *list;
    lv_obj_t *rows[MAX_ROWS];
    collection_row_action_t actions[MAX_ROWS];
    collection_screen_mode_t mode;
    sorane_demo_collection_kind_t kind;
    char detail_id[SORANE_PLAYER_TRACK_ID_CAP];
    int scroll_y[MODE_COUNT];
    size_t selected[MODE_COUNT];
    size_t row_count;
    lv_point_t edge_press;
    bool edge_press_active;
} library_extras_view_t;

static library_extras_view_t view;
static pending_transition_t pending_transition;
static bool transition_scheduled;

static void on_row(lv_event_t *event);
static void render_current_state(void);

static const char *const category_titles[] = {
    "Favorites", "Playlists", "Album Artists"
};
static const char *const category_meta[] = {
    "Saved tracks", "Listening sets", "Music by artist"
};
static const char *const category_counts[] = {
    "3", "3", "4"
};

static void set_header(void)
{
    if(view.title == NULL || view.subtitle == NULL) return;
    if(view.mode == COLLECTIONS_CATEGORIES) {
        sorane_theme_set_label(view.title, "Collections", &lv_font_montserrat_20);
        sorane_theme_set_label(view.subtitle, "3 CATEGORIES",
                               &lv_font_montserrat_12);
    }
    else if(view.mode == COLLECTIONS_ROOT) {
        const char *name = category_titles[view.kind];
        sorane_theme_set_label(view.title, name, &lv_font_montserrat_20);
        size_t count = sorane_demo_collection_count(view.kind);
        char meta[48];
        if(view.kind == SORANE_DEMO_COLLECTION_FAVORITES) {
            (void)snprintf(meta, sizeof(meta), "%u TRACKS",
                           (unsigned)sorane_demo_favorite_count());
        }
        else if(view.kind == SORANE_DEMO_COLLECTION_PLAYLISTS) {
            (void)snprintf(meta, sizeof(meta), "%u PLAYLISTS", (unsigned)count);
        }
        else {
            (void)snprintf(meta, sizeof(meta), "%u ARTISTS", (unsigned)count);
        }
        sorane_theme_set_label(view.subtitle, meta, &lv_font_montserrat_12);
    }
    else {
        const char *name = "Collection";
        if(view.kind == SORANE_DEMO_COLLECTION_FAVORITES) {
            name = "Favorites";
        }
        else {
            const sorane_demo_collection_row_t *row = NULL;
            size_t count = sorane_demo_collection_count(view.kind);
            for(size_t i = 0; i < count; ++i) {
                const sorane_demo_collection_row_t *candidate =
                    sorane_demo_collection_row(view.kind, i);
                if(candidate != NULL && view.detail_id[0] != '\0' &&
                   strcmp(candidate->id, view.detail_id) == 0) {
                    row = candidate;
                    break;
                }
            }
            if(row != NULL && row->title != NULL) name = row->title;
        }
        sorane_theme_set_label(view.title, name, &lv_font_montserrat_20);
        size_t count = view.kind == SORANE_DEMO_COLLECTION_FAVORITES
            ? sorane_demo_favorite_count()
            : view.kind == SORANE_DEMO_COLLECTION_PLAYLISTS
                ? sorane_demo_playlist_track_count(view.detail_id)
                : sorane_demo_album_artist_track_count(view.detail_id);
        char meta[40];
        (void)snprintf(meta, sizeof(meta), "%u TRACKS", (unsigned)count);
        sorane_theme_set_label(view.subtitle, meta, &lv_font_montserrat_12);
    }
}

static void apply_pending_transition(void *user_data)
{
    (void)user_data;
    transition_scheduled = false;
    view.mode = pending_transition.mode;
    view.kind = pending_transition.kind;
    memcpy(view.detail_id, pending_transition.detail_id, sizeof(view.detail_id));
    render_current_state();
}

static void schedule_transition(collection_screen_mode_t mode,
                                sorane_demo_collection_kind_t kind,
                                const char *detail_id)
{
    pending_transition.mode = mode;
    pending_transition.kind = kind;
    memset(pending_transition.detail_id, 0,
           sizeof(pending_transition.detail_id));
    if(detail_id != NULL) {
        size_t length = strlen(detail_id);
        if(length >= sizeof(pending_transition.detail_id)) {
            length = sizeof(pending_transition.detail_id) - 1u;
        }
        memcpy(pending_transition.detail_id, detail_id, length);
    }
    if(transition_scheduled) return;
    transition_scheduled = true;
    if(lv_async_call(apply_pending_transition, NULL) != LV_RESULT_OK) {
        transition_scheduled = false;
    }
}

static const sorane_demo_track_t *track_for_row(size_t index)
{
    const char *id = NULL;
    switch(view.kind) {
    case SORANE_DEMO_COLLECTION_FAVORITES:
        id = sorane_demo_favorite_track_id(index);
        break;
    case SORANE_DEMO_COLLECTION_PLAYLISTS:
        id = sorane_demo_playlist_track_id(view.detail_id, index);
        break;
    case SORANE_DEMO_COLLECTION_ALBUM_ARTISTS:
        id = sorane_demo_album_artist_track_id(view.detail_id, index);
        break;
    default:
        break;
    }
    return sorane_demo_track(id);
}

static size_t row_data_count(void)
{
    if(view.mode == COLLECTIONS_CATEGORIES) return 3;
    if(view.mode == COLLECTIONS_ROOT) {
        return sorane_demo_collection_count(view.kind);
    }
    switch(view.kind) {
    case SORANE_DEMO_COLLECTION_FAVORITES:
        return sorane_demo_favorite_count();
    case SORANE_DEMO_COLLECTION_PLAYLISTS:
        return sorane_demo_playlist_track_count(view.detail_id);
    case SORANE_DEMO_COLLECTION_ALBUM_ARTISTS:
        return sorane_demo_album_artist_track_count(view.detail_id);
    default:
        return 0;
    }
}

static void record_action(size_t index, collection_row_action_kind_t action,
                          sorane_demo_collection_kind_t kind, const char *id)
{
    view.actions[index].action = action;
    view.actions[index].collection_kind = kind;
    view.actions[index].id = id;
}

static void append_row(size_t index, const char *title, const char *metadata,
                       const char *trailing, sorane_row_state_t state,
                       collection_row_action_kind_t action,
                       sorane_demo_collection_kind_t kind, const char *id)
{
    if(index >= MAX_ROWS) return;
    record_action(index, action, kind, id);
    lv_obj_t *row = sorane_theme_flat_row(view.list, 0,
        (int)index * ROW_HEIGHT, LIST_WIDTH, ROW_HEIGHT, title, metadata,
        trailing, state, false, on_row, &view.actions[index]);
    view.rows[index] = row;
    if(row != NULL) ++view.row_count;
}

static void on_row(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    collection_row_action_t *action = lv_event_get_user_data(event);
    if(action == NULL) return;

    view.scroll_y[view.mode] = lv_obj_get_scroll_y(view.list);
    for(size_t i = 0; i < view.row_count; ++i) {
        if(lv_event_get_target(event) == view.rows[i]) {
            view.selected[view.mode] = i;
            break;
        }
    }

    if(action->action == ROW_CATEGORY) {
        view.selected[COLLECTIONS_ROOT] = 0;
        view.scroll_y[COLLECTIONS_ROOT] = 0;
        schedule_transition(COLLECTIONS_ROOT, action->collection_kind, NULL);
        return;
    }
    if(action->action == ROW_COLLECTION) {
        if(action->id == NULL || strlen(action->id) >= sizeof(view.detail_id)) return;
        view.selected[COLLECTIONS_TRACKS] = 0;
        view.scroll_y[COLLECTIONS_TRACKS] = 0;
        schedule_transition(COLLECTIONS_TRACKS, action->collection_kind,
                            action->id);
        return;
    }
    if(action->action == ROW_TRACK && action->id != NULL &&
       view.context.player != NULL &&
       sorane_player_select_track(view.context.player, action->id) &&
       view.context.navigate != NULL) {
        view.context.navigate(view.context.user_data, SORANE_DEST_NOW_PLAYING);
    }
}

static void render_rows(void)
{
    if(view.list == NULL) return;
    lv_obj_clean(view.list);
    memset(view.rows, 0, sizeof(view.rows));
    memset(view.actions, 0, sizeof(view.actions));
    view.row_count = 0;

    size_t count = row_data_count();
    if(count > MAX_ROWS) count = MAX_ROWS;
    sorane_player_snapshot_t snapshot = {0};
    bool have_snapshot = sorane_player_snapshot(view.context.player, &snapshot);

    for(size_t i = 0; i < count; ++i) {
        if(view.mode == COLLECTIONS_CATEGORIES) {
            size_t kind = i;
            append_row(i, category_titles[kind], category_meta[kind],
                category_counts[kind], i == view.selected[view.mode]
                    ? SORANE_ROW_SELECTED : SORANE_ROW_DEFAULT,
                ROW_CATEGORY, (sorane_demo_collection_kind_t)kind, NULL);
            continue;
        }
        if(view.mode == COLLECTIONS_ROOT) {
            const sorane_demo_collection_row_t *collection =
                sorane_demo_collection_row(view.kind, i);
            if(collection == NULL) continue;
            append_row(i, collection->title,
                collection->subtitle != NULL ? collection->subtitle : "Collection",
                "", i == view.selected[view.mode]
                    ? SORANE_ROW_SELECTED : SORANE_ROW_DEFAULT,
                ROW_COLLECTION, view.kind, collection->id);
            continue;
        }

        const sorane_demo_track_t *track = track_for_row(i);
        if(track == NULL) continue;
        char metadata[144];
        const char *artist = track->artist != NULL && track->artist[0] != '\0'
            ? track->artist : "Unknown artist";
        bool playing = have_snapshot &&
            strcmp(snapshot.current_track_id, track->id) == 0;
        if(playing) {
            (void)snprintf(metadata, sizeof(metadata), "PLAYING / %s", artist);
        }
        else {
            (void)snprintf(metadata, sizeof(metadata), "%s", artist);
        }
        char duration[12] = "";
        uint32_t seconds = track->duration_ms / 1000u;
        if(track->duration_ms > 0u) {
            (void)snprintf(duration, sizeof(duration), "%u:%02u",
                           (unsigned)(seconds / 60u), (unsigned)(seconds % 60u));
        }
        append_row(i, track->title, metadata, duration,
            playing ? SORANE_ROW_PLAYING
                : i == view.selected[view.mode]
                    ? SORANE_ROW_SELECTED : SORANE_ROW_DEFAULT,
            ROW_TRACK, view.kind, track->id);
    }

    if(view.row_count == 0u) {
        const char *title = view.mode == COLLECTIONS_TRACKS
            ? "No tracks in this collection" : "No collections available";
        const char *metadata = "Nothing to display";
        (void)sorane_theme_flat_row(view.list, 0, 0, LIST_WIDTH, ROW_HEIGHT,
            title, metadata, "", SORANE_ROW_DISABLED, false, NULL, NULL);
    }
    lv_obj_update_layout(view.list);
    lv_obj_scroll_to_y(view.list, view.scroll_y[view.mode], LV_ANIM_OFF);
}

static void render_current_state(void)
{
    set_header();
    render_rows();
    if(view.mode == COLLECTIONS_CATEGORIES && view.rows[view.selected[view.mode]] != NULL) {
        lv_group_focus_obj(view.rows[view.selected[view.mode]]);
    }
    else if(view.row_count != 0u && view.rows[view.selected[view.mode]] != NULL) {
        lv_group_focus_obj(view.rows[view.selected[view.mode]]);
    }
}

static void return_one_level(void)
{
    if(view.mode == COLLECTIONS_TRACKS) {
        schedule_transition(COLLECTIONS_ROOT, view.kind, NULL);
    }
    else if(view.mode == COLLECTIONS_ROOT) {
        schedule_transition(COLLECTIONS_CATEGORIES, view.kind, NULL);
    }
    else if(view.context.navigate != NULL) {
        view.context.navigate(view.context.user_data, SORANE_DEST_HOME);
        return;
    }
}

static void on_escape(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_KEY) return;
    uint32_t key = lv_event_get_key(event);
    if(key != LV_KEY_ESC && key != LV_KEY_BACKSPACE) return;
    return_one_level();
    lv_event_stop_bubbling(event);
}

static void on_edge_gesture(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_PRESS_LOST) {
        view.edge_press_active = false;
        return;
    }
    lv_indev_t *input = lv_indev_active();
    if(input == NULL || lv_indev_get_type(input) != LV_INDEV_TYPE_POINTER) return;
    lv_point_t point;
    lv_indev_get_point(input, &point);
    if(code == LV_EVENT_PRESSED) {
        view.edge_press_active = point.x >= 336;
        if(view.edge_press_active) view.edge_press = point;
    }
    else if(code == LV_EVENT_RELEASED && view.edge_press_active) {
        view.edge_press_active = false;
        int dx = point.x - view.edge_press.x;
        int dy = point.y - view.edge_press.y;
        int abs_dy = dy < 0 ? -dy : dy;
        if(dx <= -48 && -dx > abs_dy) {
            return_one_level();
            lv_event_stop_bubbling(event);
        }
    }
}

void sorane_library_extras_create(lv_obj_t *page, const sorane_ui_context_t *context)
{
    if(page == NULL) return;
    sorane_theme_apply_page(page);
    memset(&view, 0, sizeof(view));
    memset(&pending_transition, 0, sizeof(pending_transition));
    transition_scheduled = false;
    view.page = page;
    view.mode = COLLECTIONS_CATEGORIES;
    view.kind = SORANE_DEMO_COLLECTION_FAVORITES;
    if(context != NULL) view.context = *context;

    lv_obj_add_event_cb(page, on_escape, LV_EVENT_KEY, &view);
    lv_obj_add_event_cb(page, on_edge_gesture, LV_EVENT_PRESSED, &view);
    lv_obj_add_event_cb(page, on_edge_gesture, LV_EVENT_RELEASED, &view);
    lv_obj_add_event_cb(page, on_edge_gesture, LV_EVENT_PRESS_LOST, &view);

    view.title = sorane_theme_label(page, "Collections", 95, 56,
        170, 28, &lv_font_montserrat_20, SORANE_COLOR_TEXT,
        LV_TEXT_ALIGN_CENTER);
    view.subtitle = sorane_theme_label(page, "", 84, 88, 192, 18,
        &lv_font_montserrat_12, SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    view.list = lv_obj_create(page);
    lv_obj_set_pos(view.list, LIST_X, LIST_Y);
    lv_obj_set_size(view.list, LIST_WIDTH, LIST_HEIGHT);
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
    lv_obj_add_flag(view.list, LV_OBJ_FLAG_SCROLLABLE);

    render_current_state();
}

void sorane_library_extras_refresh(lv_obj_t *page,
                                   const sorane_ui_context_t *context)
{
    if(page == NULL || view.page != page) return;
    if(context != NULL) view.context = *context;
    render_current_state();
}
