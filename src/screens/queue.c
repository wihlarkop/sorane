#include "screens.h"

#include <stdio.h>
#include <string.h>

#include "theme.h"

enum {
    QUEUE_VISIBLE_UP_NEXT = 2,
    QUEUE_CARD_X = 80,
    QUEUE_CARD_WIDTH = 200,
    QUEUE_CARD_HEIGHT = 38,
    QUEUE_FIRST_CARD_Y = 216,
    QUEUE_CARD_GAP = 4
};

typedef struct {
    lv_obj_t *page;
    sorane_ui_context_t context;
    lv_obj_t *current_title;
    lv_obj_t *current_context;
    lv_obj_t *empty_current;
    lv_obj_t *up_next_heading;
    lv_obj_t *empty_queue;
    lv_obj_t *cards[QUEUE_VISIBLE_UP_NEXT];
    lv_obj_t *card_titles[QUEUE_VISIBLE_UP_NEXT];
    lv_obj_t *card_artists[QUEUE_VISIBLE_UP_NEXT];
    lv_obj_t *more_label;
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
    set_visible(target->empty_queue, !has_next);
    if(!has_next) {
        sorane_theme_set_label(target->empty_queue,
                               have_snapshot ? "No tracks up next" : "Queue unavailable",
                               &lv_font_montserrat_14);
    }

    for(size_t row = 0; row < QUEUE_VISIBLE_UP_NEXT; ++row) {
        size_t queue_index = first_next + row;
        sorane_player_track_info_t track = { 0 };
        bool available = has_next && queue_index < count &&
            sorane_player_queue_track(target->context.player, queue_index,
                                      &track);
        bool show = has_next && queue_index < count;
        set_visible(target->cards[row], show);
        if(!show) continue;

        sorane_theme_set_label(target->card_titles[row],
            available ? nonempty(track.title, "Untitled track")
                          : "Track information unavailable",
            &lv_font_montserrat_14);
        sorane_theme_set_label(target->card_artists[row],
            available ? nonempty(track.artist, "Unknown artist")
                          : "Unknown artist",
            &lv_font_montserrat_14);
    }

    size_t remaining = next_count > QUEUE_VISIBLE_UP_NEXT
        ? next_count - QUEUE_VISIBLE_UP_NEXT : 0u;
    if(remaining > 0u) {
        char more[48];
        (void)snprintf(more, sizeof(more), "+ %zu more", remaining);
        sorane_theme_set_label(target->more_label, more, &lv_font_montserrat_14);
        set_visible(target->more_label, true);
    }
    else {
        set_visible(target->more_label, false);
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

    view.up_next_heading = sorane_theme_label(page, "UP NEXT", QUEUE_CARD_X,
        202, QUEUE_CARD_WIDTH, 16, &lv_font_montserrat_14,
        SORANE_COLOR_MUTED, LV_TEXT_ALIGN_LEFT);

    for(size_t i = 0; i < QUEUE_VISIBLE_UP_NEXT; ++i) {
        int y = QUEUE_FIRST_CARD_Y + (int)i * (QUEUE_CARD_HEIGHT + QUEUE_CARD_GAP);
        view.cards[i] = lv_obj_create(page);
        lv_obj_set_pos(view.cards[i], QUEUE_CARD_X, y);
        lv_obj_set_size(view.cards[i], QUEUE_CARD_WIDTH, QUEUE_CARD_HEIGHT);
        lv_obj_clear_flag(view.cards[i], LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(view.cards[i], 10, 0);
        lv_obj_set_style_bg_color(view.cards[i], lv_color_hex(SORANE_COLOR_SURFACE), 0);
        lv_obj_set_style_bg_opa(view.cards[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(view.cards[i], lv_color_hex(SORANE_COLOR_SURFACE_2), 0);
        lv_obj_set_style_border_width(view.cards[i], 1, 0);
        lv_obj_set_style_pad_all(view.cards[i], 0, 0);
        view.card_titles[i] = sorane_theme_label(view.cards[i], "", 9, 2,
            QUEUE_CARD_WIDTH - 18, 18, &lv_font_montserrat_14,
            SORANE_COLOR_TEXT, LV_TEXT_ALIGN_LEFT);
        view.card_artists[i] = sorane_theme_label(view.cards[i], "", 9, 20,
            QUEUE_CARD_WIDTH - 18, 15, &lv_font_montserrat_14,
            SORANE_COLOR_MUTED, LV_TEXT_ALIGN_LEFT);
    }

    view.empty_queue = sorane_theme_label(page, "", QUEUE_CARD_X, 238,
        QUEUE_CARD_WIDTH, 20, &lv_font_montserrat_14,
        SORANE_COLOR_MUTED, LV_TEXT_ALIGN_LEFT);
    view.more_label = sorane_theme_label(page, "", 96, 307, 168, 18,
        &lv_font_montserrat_14, SORANE_COLOR_MUTED, LV_TEXT_ALIGN_CENTER);
    refresh_view(&view);
}

void sorane_queue_refresh(lv_obj_t *page, const sorane_ui_context_t *context)
{
    if(page == NULL || view.page != page) return;
    if(context != NULL) view.context = *context;
    refresh_view(&view);
}
