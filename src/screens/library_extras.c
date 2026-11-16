#include "screens.h"

#include <string.h>

#include "demo_collections.h"
#include "demo_library.h"

enum { VIEW_WIDTH = 236, VIEW_HEIGHT = 128, ROW_HEIGHT = 46, MAX_ROWS = 16 };
typedef enum { COLLECTIONS_ROOT = 0, COLLECTIONS_TRACKS } collection_screen_mode_t;
typedef struct {
    lv_obj_t *page;
    sorane_ui_context_t context;
    lv_obj_t *title;
    lv_obj_t *hint;
    lv_obj_t *back;
    lv_obj_t *tabs[3];
    lv_obj_t *list;
    sorane_demo_collection_kind_t kind;
    collection_screen_mode_t mode;
    char detail_id[SORANE_PLAYER_TRACK_ID_CAP];
    size_t row_count;
} library_extras_view_t;
typedef struct {
    collection_screen_mode_t mode;
    sorane_demo_collection_kind_t kind;
    char detail_id[SORANE_PLAYER_TRACK_ID_CAP];
} pending_transition_t;
static library_extras_view_t view;
static pending_transition_t pending_transition;
static bool transition_scheduled;
static const char *const tab_titles[] = {"Favorites", "Playlists", "Artists"};
static void on_tab(lv_event_t *event);
static void on_row(lv_event_t *event);

static void apply_pending_transition(void *user_data)
{
    (void)user_data;
    transition_scheduled = false;
    view.mode = pending_transition.mode;
    view.kind = pending_transition.kind;
    memcpy(view.detail_id, pending_transition.detail_id,
           sizeof(view.detail_id));
    sorane_library_extras_refresh(view.page, &view.context);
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
        if(length >= sizeof(pending_transition.detail_id))
            length = sizeof(pending_transition.detail_id) - 1;
        memcpy(pending_transition.detail_id, detail_id, length);
    }
    if(transition_scheduled) return;

    /* LVGL runs async callbacks after the current input event dispatch. This
     * keeps render_rows/lv_obj_clean from deleting the row being dispatched. */
    transition_scheduled = true;
    if(lv_async_call(apply_pending_transition, NULL) != LV_RESULT_OK)
        transition_scheduled = false;
}

static void set_visible(lv_obj_t *object, bool visible)
{
    if(object == NULL) return;
    if(visible) lv_obj_clear_flag(object, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
}
static void on_back(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_CLICKED && lv_event_get_code(event) != LV_EVENT_KEY) return;
    library_extras_view_t *target = lv_event_get_user_data(event);
    if(target == NULL) return;
    if(target->mode == COLLECTIONS_TRACKS) {
        schedule_transition(COLLECTIONS_ROOT, target->kind, NULL);
    } else if(target->context.navigate != NULL) {
        target->context.navigate(target->context.user_data, SORANE_DEST_LIBRARY);
    }
}
static void on_escape(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_KEY) return;
    uint32_t key = lv_event_get_key(event);
    if(key == LV_KEY_ESC || key == LV_KEY_BACKSPACE) on_back(event);
}
static const sorane_demo_track_t *track_for_row(size_t index)
{
    const char *id = NULL;
    if(view.mode != COLLECTIONS_TRACKS) return NULL;
    switch(view.kind) {
    case SORANE_DEMO_COLLECTION_FAVORITES: id = sorane_demo_favorite_track_id(index); break;
    case SORANE_DEMO_COLLECTION_PLAYLISTS: id = sorane_demo_playlist_track_id(view.detail_id, index); break;
    case SORANE_DEMO_COLLECTION_ALBUM_ARTISTS: id = sorane_demo_album_artist_track_id(view.detail_id, index); break;
    default: break;
    }
    return sorane_demo_track(id);
}
static size_t row_data_count(void)
{
    if(view.mode == COLLECTIONS_ROOT) return sorane_demo_collection_count(view.kind);
    switch(view.kind) {
    case SORANE_DEMO_COLLECTION_FAVORITES: return sorane_demo_favorite_count();
    case SORANE_DEMO_COLLECTION_PLAYLISTS: return sorane_demo_playlist_track_count(view.detail_id);
    case SORANE_DEMO_COLLECTION_ALBUM_ARTISTS: return sorane_demo_album_artist_track_count(view.detail_id);
    default: return 0;
    }
}
static void render_rows(void)
{
    if(view.list == NULL) return;
    lv_obj_clean(view.list);
    view.row_count = 0;
    size_t count = row_data_count();
    if(count > MAX_ROWS) count = MAX_ROWS;
    sorane_player_snapshot_t snapshot = {0};
    bool have_snapshot = sorane_player_snapshot(view.context.player, &snapshot);
    for(size_t i = 0; i < count; ++i) {
        const char *id = NULL, *title = NULL, *subtitle = NULL;
        if(view.mode == COLLECTIONS_ROOT) {
            const sorane_demo_collection_row_t *row = sorane_demo_collection_row(view.kind, i);
            if(row == NULL) continue;
            id = row->id; title = row->title; subtitle = row->subtitle;
        } else {
            const sorane_demo_track_t *track = track_for_row(i);
            if(track == NULL) continue;
            id = track->id; title = track->title;
            subtitle = track->artist != NULL && track->artist[0] != '\0' ? track->artist : "Unknown artist";
        }
        lv_obj_t *button = sorane_theme_button(view.list, title, 4,
            (int)view.row_count * ROW_HEIGHT, VIEW_WIDTH - 12, ROW_HEIGHT - 3,
            false, on_row, (void *)id);
        if(button == NULL) continue;
        ++view.row_count;
        lv_obj_set_style_radius(button, 9, 0);
        lv_obj_set_style_pad_all(button, 0, 0);
        lv_obj_t *label = lv_obj_get_child(button, 0);
        if(label != NULL) {
            sorane_theme_set_label(label, title, &lv_font_montserrat_14);
            lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
            lv_obj_set_width(label, VIEW_WIDTH - 92);
            lv_obj_set_height(label, 20);
            lv_obj_align(label, LV_ALIGN_TOP_LEFT, 9, subtitle != NULL ? 3 : 12);
            lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_LEFT, 0);
        }
        lv_obj_t *sub = sorane_theme_label(button, subtitle != NULL ? subtitle : "",
            9, 25, VIEW_WIDTH - 36, 16, &lv_font_montserrat_14,
            SORANE_COLOR_MUTED, LV_TEXT_ALIGN_LEFT);
        if(sub != NULL) lv_label_set_long_mode(sub, LV_LABEL_LONG_DOT);
        if(view.mode == COLLECTIONS_TRACKS && have_snapshot &&
           strcmp(snapshot.current_track_id, id) == 0) {
            (void)sorane_theme_label(button, "NOW", VIEW_WIDTH - 67, 13, 42, 18,
                &lv_font_montserrat_14, SORANE_COLOR_ACCENT, LV_TEXT_ALIGN_RIGHT);
        }
    }
    if(count == 0 || view.row_count == 0) {
        const char *empty = view.mode == COLLECTIONS_TRACKS ? "No demo tracks here yet" : "No demo collections yet";
        (void)sorane_theme_label(view.list, empty, 8, 28, VIEW_WIDTH - 24, 40,
            &lv_font_montserrat_14, SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    }
}
static void on_tab(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    library_extras_view_t *target = lv_event_get_user_data(event);
    if(target == NULL) return;
    sorane_demo_collection_kind_t kind = target->kind;
    for(size_t i = 0; i < 3; ++i) {
        if(lv_event_get_target(event) == target->tabs[i]) {
            kind = (sorane_demo_collection_kind_t)i;
            break;
        }
    }
    schedule_transition(COLLECTIONS_ROOT, kind, NULL);
}
static void on_row(lv_event_t *event)
{
    if(lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    const char *id = lv_event_get_user_data(event);
    if(id == NULL) return;
    if(view.mode == COLLECTIONS_ROOT) {
        schedule_transition(COLLECTIONS_TRACKS, view.kind, id);
    } else if(view.context.player != NULL &&
              sorane_player_select_track(view.context.player, id) &&
              view.context.navigate != NULL) {
        view.context.navigate(view.context.user_data, SORANE_DEST_NOW_PLAYING);
    }
}
void sorane_library_extras_create(lv_obj_t *page, const sorane_ui_context_t *context)
{
    if(page == NULL) return;
    sorane_theme_apply_page(page);
    memset(&view, 0, sizeof(view));
    view.page = page;
    if(context != NULL) view.context = *context;
    view.kind = SORANE_DEMO_COLLECTION_FAVORITES;
    lv_obj_add_event_cb(page, on_escape, LV_EVENT_KEY, &view);
    view.back = sorane_theme_icon_button(page, SORANE_ICON_BACK,
        62, 58, 48, 48, false, on_back, &view);
    view.title = sorane_theme_label(page, "Favorites", 118, 68, 178, 24,
        &lv_font_montserrat_20, SORANE_COLOR_TEXT, LV_TEXT_ALIGN_LEFT);
    view.hint = sorane_theme_label(page, "DEMO - read only", 80, 117, 200, 18,
        &lv_font_montserrat_14, SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    for(size_t i = 0; i < 3; ++i) {
        view.tabs[i] = sorane_theme_button(page, tab_titles[i], 62 + (int)i * 80,
            136, 76, 48, i == 0, on_tab, &view);
    }
    view.list = lv_obj_create(page);
    lv_obj_set_pos(view.list, 62, 190);
    lv_obj_set_size(view.list, VIEW_WIDTH, 110);
    lv_obj_set_scroll_dir(view.list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(view.list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(view.list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(view.list, 0, 0);
    lv_obj_set_style_pad_all(view.list, 0, 0);
    lv_obj_add_flag(view.list, LV_OBJ_FLAG_SCROLLABLE);
    render_rows();
}
void sorane_library_extras_refresh(lv_obj_t *page, const sorane_ui_context_t *context)
{
    (void)context;
    if(page == NULL || view.page != page) return;
    static const char *const titles[] = {"Favorites", "Playlists", "Album Artists"};
    sorane_theme_set_label(view.title, view.mode == COLLECTIONS_TRACKS
        ? (view.kind == SORANE_DEMO_COLLECTION_FAVORITES ? "Favorites" :
           view.kind == SORANE_DEMO_COLLECTION_PLAYLISTS ? "Playlist" : "Artist")
        : titles[view.kind], &lv_font_montserrat_20);
    set_visible(view.back, true);
    if(view.hint != NULL) sorane_theme_set_label(view.hint,
        view.mode == COLLECTIONS_TRACKS ? "DEMO - tap a track to play" : "DEMO - read only",
        &lv_font_montserrat_14);
    for(size_t i = 0; i < 3; ++i) {
        if(view.tabs[i] != NULL) lv_obj_set_style_bg_color(view.tabs[i],
            lv_color_hex(i == (size_t)view.kind ? SORANE_COLOR_ACCENT_DK : SORANE_COLOR_SURFACE), 0);
        set_visible(view.tabs[i], view.mode == COLLECTIONS_ROOT);
    }
    render_rows();
}
