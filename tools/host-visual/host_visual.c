#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <stdio.h>
#include <string.h>

#include "lvgl.h"
#include "platform/platform.h"
#include "player_mock.h"
#include "theme.h"
#include "ui.h"

static sorane_platform_t platform;
static const char *capture_dir;
static int failures;
static uint32_t window_id;
static const uint32_t fixture_mouse_id = UINT32_MAX - 1;

static int SDLCALL filter_fixture_input(void *data, SDL_Event *event)
{
    (void)data;
    /* A windowed capture can run on an active desktop. Only the fixture's
     * mouse events should drive its scripted route sequence. */
    if(event->type == SDL_MOUSEMOTION) return event->motion.which == fixture_mouse_id;
    if(event->type == SDL_MOUSEBUTTONDOWN || event->type == SDL_MOUSEBUTTONUP)
        return event->button.which == fixture_mouse_id;
    if(event->type == SDL_WINDOWEVENT && event->window.event == SDL_WINDOWEVENT_LEAVE)
        return 0;
    return 1;
}

#define CHECK(condition) do { if(!(condition)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #condition); \
    ++failures; \
} } while(0)

static void pump(uint32_t ms)
{
    uint32_t start = SDL_GetTicks();
    do {
        if(!sorane_platform_pump(&platform)) {
            CHECK(false);
            return;
        }
    } while(SDL_GetTicks() - start < ms);
}

static void mouse(uint32_t type, int x, int y)
{
    SDL_Event event = {0};
    event.type = type;

    if(type == SDL_MOUSEMOTION) {
        event.motion.windowID = window_id;
        event.motion.which = fixture_mouse_id;
        event.motion.state = SDL_BUTTON_LMASK;
        event.motion.x = x;
        event.motion.y = y;
    } else {
        event.button.windowID = window_id;
        event.button.which = fixture_mouse_id;
        event.button.state = type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED;
        event.button.button = SDL_BUTTON_LEFT;
        event.button.x = x;
        event.button.y = y;
    }
    CHECK(SDL_PushEvent(&event) == 1);
    pump(45);
}

static void tap(int x, int y)
{
    mouse(SDL_MOUSEMOTION, x, y);
    mouse(SDL_MOUSEBUTTONDOWN, x, y);
    mouse(SDL_MOUSEBUTTONUP, x, y);
    pump(220);
}

static void queue_key(SDL_Keycode code)
{
    SDL_Event event = {0};
    event.type = SDL_KEYDOWN;
    event.key.windowID = window_id;
    event.key.state = SDL_PRESSED;
    event.key.keysym.sym = code;
    CHECK(SDL_PushEvent(&event) == 1);
}

static void key(SDL_Keycode code)
{
    queue_key(code);
    pump(250);
}

static void queue_text_input(const char *text)
{
    SDL_Event event = {0};
    event.type = SDL_TEXTINPUT;
    event.text.windowID = window_id;
    CHECK(strlen(text) < sizeof(event.text.text));
    (void)snprintf(event.text.text, sizeof(event.text.text), "%s", text);
    CHECK(SDL_PushEvent(&event) == 1);
}

static void text_input(const char *text)
{
    queue_text_input(text);
    pump(80);
}

static void text_input_burst(const char *text)
{
    for(size_t i = 0; text[i] != '\0'; ++i) {
        SDL_Event event = {0};
        event.type = SDL_TEXTINPUT;
        event.text.windowID = window_id;
        event.text.text[0] = text[i];
        event.text.text[1] = '\0';
        CHECK(SDL_PushEvent(&event) == 1);
    }
}

static lv_obj_t *focused(void)
{
    for(lv_indev_t *indev = lv_indev_get_next(NULL); indev != NULL;
        indev = lv_indev_get_next(indev)) {
        if(lv_indev_get_type(indev) == LV_INDEV_TYPE_KEYPAD)
            return lv_group_get_focused(lv_indev_get_group(indev));
    }
    return NULL;
}

static void wheel(int amount)
{
    SDL_Event event = {0};
    event.type = SDL_MOUSEWHEEL;
    event.wheel.windowID = window_id;
    event.wheel.mouseX = 180;
    event.wheel.mouseY = 220;
    event.wheel.y = amount;
    CHECK(SDL_PushEvent(&event) == 1);
    pump(90);
}

static void swipe(int x, int y, int dx, int dy)
{
    mouse(SDL_MOUSEMOTION, x, y);
    mouse(SDL_MOUSEBUTTONDOWN, x, y);
    for(int i = 1; i <= 4; ++i) mouse(SDL_MOUSEMOTION, x + dx * i / 4, y + dy * i / 4);
    mouse(SDL_MOUSEBUTTONUP, x + dx, y + dy);
    pump(320);
}

static lv_obj_t *label(lv_obj_t *obj, const char *text)
{
    if(lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return NULL;
    if(lv_obj_check_type(obj, &lv_label_class) &&
       strcmp(lv_label_get_text(obj), text) == 0) return obj;
    for(uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i) {
        lv_obj_t *found = label(lv_obj_get_child(obj, (int32_t)i), text);
        if(found != NULL) return found;
    }
    return NULL;
}

static lv_obj_t *visible_image(lv_obj_t *obj)
{
    if(lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return NULL;
    if(lv_obj_check_type(obj, &lv_image_class)) return obj;
    for(uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i) {
        lv_obj_t *found = visible_image(lv_obj_get_child(obj, (int32_t)i));
        if(found != NULL) return found;
    }
    return NULL;
}

static void frame(const char *name)
{
    if(capture_dir == NULL) return;
    SDL_Renderer *renderer = lv_sdl_window_get_renderer(lv_display_get_default());
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, 360, 360, 32, SDL_PIXELFORMAT_ARGB8888);
    char path[1024];
    int length = snprintf(path, sizeof(path), "%s/%s.bmp", capture_dir, name);
    CHECK(length > 0 && (size_t)length < sizeof(path));
    if(surface == NULL) {
        CHECK(false);
        return;
    }
    int w = 0, h = 0;
    CHECK(SDL_GetRendererOutputSize(renderer, &w, &h) == 0 && w == 360 && h == 360);
    CHECK(SDL_RenderReadPixels(renderer, NULL, surface->format->format, surface->pixels, surface->pitch) == 0);
    CHECK(SDL_SaveBMP(surface, path) == 0);
    SDL_FreeSurface(surface);
}

static unsigned check_flat_rows(lv_obj_t *obj)
{
    if(lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return 0;
    unsigned rows = 0;
    if(lv_obj_check_type(obj, &lv_button_class) &&
       lv_obj_get_height(obj) == 48 && lv_obj_get_width(obj) >= 140) {
        lv_area_t row, viewport;
        lv_obj_get_coords(obj, &row);
        lv_obj_get_coords(lv_obj_get_parent(obj), &viewport);
        if(row.y1 >= viewport.y1 && row.y2 <= viewport.y2) {
            ++rows;
            int outline = lv_obj_get_style_outline_pad(obj, LV_STATE_FOCUSED) < 0 ? 0 : 3;
            CHECK(sorane_theme_rect_inside_safe_circle(row.x1, row.y1,
                  lv_area_get_width(&row), lv_area_get_height(&row), outline));
            for(uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i) {
                lv_obj_t *child = lv_obj_get_child(obj, (int32_t)i);
                if(!lv_obj_check_type(child, &lv_label_class)) continue;
                lv_area_t area;
                lv_obj_get_coords(child, &area);
                CHECK(area.x1 >= row.x1 && area.x2 <= row.x2);
                CHECK(area.y1 >= row.y1 && area.y2 < row.y2);
                const lv_font_t *font = lv_obj_get_style_text_font(child, LV_PART_MAIN);
                CHECK(lv_area_get_height(&area) >= font->line_height);
                for(uint32_t j = 0; j < i; ++j) {
                    lv_obj_t *sibling = lv_obj_get_child(obj, (int32_t)j);
                    if(!lv_obj_check_type(sibling, &lv_label_class)) continue;
                    lv_area_t other;
                    lv_obj_get_coords(sibling, &other);
                    CHECK(area.x2 < other.x1 || other.x2 < area.x1 ||
                          area.y2 < other.y1 || other.y2 < area.y1);
                }
                if(lv_obj_get_style_text_align(child, LV_PART_MAIN) == LV_TEXT_ALIGN_RIGHT) {
                    const char *text = lv_label_get_text(child);
                    CHECK(strstr(text, "...") == NULL);
                    CHECK(lv_text_get_width(text, (uint32_t)strlen(text), font, 0) <= lv_area_get_width(&area));
                }
            }
        }
    }
    for(uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i) {
        rows += check_flat_rows(lv_obj_get_child(obj, (int32_t)i));
    }
    return rows;
}

static void home(const char *name, const char *destination)
{
    lv_obj_t *screen = lv_screen_active();
    lv_obj_t *title = label(screen, destination);
    CHECK(title != NULL);
    if(title != NULL) {
        lv_obj_t *page = lv_obj_get_parent(title);
        unsigned centered = 0;
        /* The Queue glyph has three filled dots and three filled rules. */
        bool queue_glyph = false;
        for(uint32_t i = 0; i < lv_obj_get_child_count(page); ++i) {
            lv_obj_t *obj = lv_obj_get_child(page, (int32_t)i);
            lv_area_t area;
            lv_obj_get_coords(obj, &area);
            if(lv_obj_has_flag(obj, LV_OBJ_FLAG_CLICKABLE) &&
               !lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) &&
               area.x1 + area.x2 >= 357 && area.x1 + area.x2 <= 361 &&
               lv_area_get_width(&area) >= 80) {
                ++centered;
                queue_glyph = lv_obj_get_child_count(obj) == 6;
                for(uint32_t j = 0; j < lv_obj_get_child_count(obj); ++j) {
                    lv_obj_t *part = lv_obj_get_child(obj, (int32_t)j);
                    if(lv_obj_get_style_bg_opa(part, LV_PART_MAIN) != LV_OPA_COVER)
                        queue_glyph = false;
                }
            }
        }
        CHECK(centered == 1);
        CHECK(queue_glyph == (strcmp(destination, "Queue") == 0));
    }
    frame(name);
}

static void check_lyrics(sorane_player_t *player)
{
    CHECK(sorane_player_select_track(player, "track_last_train"));
    CHECK(sorane_player_pause(player));
    CHECK(sorane_player_seek(player, 0));
    tap(180, 91);
    CHECK(visible_image(lv_screen_active()) != NULL);
    frame("artwork-focus-local");
    swipe(180, 153, 0, -86);
    CHECK(label(lv_screen_active(), "LYRICS") != NULL);
    CHECK(label(lv_screen_active(), "Waiting for lyrics") != NULL);
    lv_obj_t *artist = label(lv_screen_active(), "Mira Sol");
    lv_obj_t *upcoming = label(lv_screen_active(), "The platform hums");
    CHECK(artist != NULL && upcoming != NULL);
    if(artist != NULL && upcoming != NULL) {
        lv_area_t artist_area, upcoming_area;
        lv_obj_get_coords(artist, &artist_area);
        lv_obj_get_coords(upcoming, &upcoming_area);
        CHECK(artist_area.y2 < upcoming_area.y1);
    }
    frame("lyrics-local-start");

    CHECK(sorane_player_seek(player, 1900));
    CHECK(sorane_player_play(player));
    pump(800);
    lv_obj_t *line = label(lv_screen_active(), "The platform hums");
    CHECK(line != NULL && lv_color_eq(lv_obj_get_style_text_color(line, 0),
                                      lv_color_hex(SORANE_COLOR_DARK_ACCENT)));
    frame("lyrics-local-active");
    CHECK(sorane_player_pause(player));
    CHECK(sorane_player_seek(player, 15000));
    pump(350);
    line = label(lv_screen_active(), "Night folds into dawn");
    CHECK(line != NULL && lv_color_eq(lv_obj_get_style_text_color(line, 0),
                                      lv_color_hex(SORANE_COLOR_DARK_ACCENT)));
    frame("lyrics-local-seek");
    sorane_player_snapshot_t snapshot = {0};
    CHECK(sorane_player_snapshot(player, &snapshot));
    CHECK(snapshot.position_ms == 15000 && !snapshot.playing);

    CHECK(sorane_player_select_track(player, "track_blue_distance"));
    pump(350);
    CHECK(label(lv_screen_active(), "No lyrics saved") != NULL);
    frame("lyrics-empty");
    CHECK(sorane_player_select_track(player, "track_paper_satellites"));
    pump(350);
    CHECK(label(lv_screen_active(), "Invalid lyrics") != NULL);
    frame("lyrics-invalid");
    CHECK(sorane_player_select_track(player, "track_blue_distance_live"));
    pump(350);
    CHECK(label(lv_screen_active(), "Lyrics unavailable") != NULL);
    frame("lyrics-unavailable");
    CHECK(sorane_player_select_track(player, "track_map_of_glass"));
    CHECK(sorane_player_seek(player, 7000));
    pump(350);
    line = label(lv_screen_active(), "A quiet line of light");
    CHECK(line != NULL && lv_color_eq(lv_obj_get_style_text_color(line, 0),
                                      lv_color_hex(SORANE_COLOR_DARK_ACCENT)));
    frame("lyrics-demo-fallback");

    key(SDLK_DOWN);
    CHECK(label(lv_screen_active(), "LYRICS") == NULL);
    key(SDLK_UP);
    CHECK(label(lv_screen_active(), "LYRICS") != NULL);
    swipe(180, 112, 0, 85);
    CHECK(label(lv_screen_active(), "LYRICS") == NULL);
    swipe(344, 180, -70, 0);
    CHECK(label(lv_screen_active(), "NOW PLAYING") != NULL);
    CHECK(visible_image(lv_screen_active()) != NULL);
    frame("now-playing-return");
}

static void expect_track(sorane_player_t *player, const char *id)
{
    sorane_player_snapshot_t snapshot = {0};
    CHECK(sorane_player_snapshot(player, &snapshot));
    CHECK(strcmp(snapshot.current_track_id, id) == 0);
    CHECK(label(lv_screen_active(), "NOW PLAYING") != NULL);
}

/* SDL's dummy driver owns an in-process clipboard. Keep the windowed run
 * independent of the desktop clipboard. */
static void paste_dummy(const char *text)
{
    CHECK(SDL_SetClipboardText(text) == 0);
    SDL_Event event = {0};
    event.type = SDL_KEYDOWN;
    event.key.windowID = window_id;
    event.key.state = SDL_PRESSED;
    event.key.keysym.sym = SDLK_v;
    event.key.keysym.mod = KMOD_CTRL;
    CHECK(SDL_PushEvent(&event) == 1);
    pump(100);
}

static void check_search(sorane_player_t *player)
{
    swipe(344, 180, -70, 0);
    home("home-after-lyrics", "Now Playing");
    swipe(190, 151, -70, 0);
    tap(180, 151);
    CHECK(label(lv_screen_active(), "Albums") != NULL);
    swipe(200, 175, -70, 0);
    swipe(200, 175, -70, 0);
    CHECK(label(lv_screen_active(), "Tracks") != NULL);
    swipe(160, 267, 0, -80);
    lv_obj_t *scope = label(lv_screen_active(), "Tracks");
    lv_obj_t *library_list = NULL;
    if(scope != NULL) {
        lv_obj_t *page = lv_obj_get_parent(scope);
        for(uint32_t i = 0; i < lv_obj_get_child_count(page); ++i) {
            lv_obj_t *child = lv_obj_get_child(page, (int32_t)i);
            if(lv_obj_get_width(child) == 212 && lv_obj_get_height(child) == 144)
                library_list = child;
        }
    }
    CHECK(library_list != NULL);
    int prior_scroll = library_list != NULL ? lv_obj_get_scroll_y(library_list) : 0;
    CHECK(prior_scroll > 0);

    tap(250, 110);
    lv_obj_t *query = focused();
    CHECK(query != NULL && lv_obj_check_type(query, &lv_textarea_class));
    if(query == NULL || !lv_obj_check_type(query, &lv_textarea_class)) return;
    lv_area_t query_area;
    lv_obj_get_coords(query, &query_area);
    CHECK(lv_area_get_width(&query_area) == 204 && lv_area_get_height(&query_area) == 48);
    CHECK(sorane_theme_rect_inside_safe_circle(query_area.x1, query_area.y1, 204, 48, 0));
    CHECK(strcmp(lv_textarea_get_text(query), "") == 0);
    CHECK(label(lv_screen_active(), "26 matches") != NULL);

    char burst[41];
    for(size_t i = 0; i < sizeof(burst) - 1u; ++i)
        burst[i] = (char)('a' + i % 26u);
    burst[sizeof(burst) - 1u] = '\0';
    text_input_burst(burst);
    CHECK(sorane_platform_pump(&platform));
    CHECK(strlen(lv_textarea_get_text(query)) == 32u);
    CHECK(strncmp(lv_textarea_get_text(query), burst, 32u) == 0);
    CHECK(sorane_platform_pump(&platform));
    CHECK(strcmp(lv_textarea_get_text(query), burst) == 0);
    lv_textarea_set_text(query, "");

    queue_text_input("a");
    queue_key(SDLK_BACKSPACE);
    queue_text_input("b");
    CHECK(sorane_platform_pump(&platform));
    CHECK(strcmp(lv_textarea_get_text(query), "b") == 0);
    lv_textarea_set_text(query, "");

    queue_text_input("a");
    queue_key(SDLK_TAB);
    queue_text_input("b");
    CHECK(sorane_platform_pump(&platform));
    CHECK(strcmp(lv_textarea_get_text(query), "a") == 0);
    CHECK(focused() != query);
    tap(150, 112);
    CHECK(focused() == query);
    lv_textarea_set_text(query, "");

    for(size_t i = 0; i < 20; ++i) {
        queue_text_input("x");
        queue_key(SDLK_BACKSPACE);
    }
    queue_text_input("b");
    CHECK(sorane_platform_pump(&platform));
    CHECK(strcmp(lv_textarea_get_text(query), "") == 0);
    CHECK(sorane_platform_pump(&platform));
    CHECK(strcmp(lv_textarea_get_text(query), "b") == 0);
    lv_textarea_set_text(query, "");

    text_input("Blue Distance");
    CHECK(strcmp(lv_textarea_get_text(query), "Blue Distance") == 0);
    CHECK(label(lv_screen_active(), "5 matches") != NULL);
    CHECK(label(lv_screen_active(), "3:18") != NULL);
    CHECK(label(lv_screen_active(), "4:31") != NULL);
    CHECK(check_flat_rows(lv_screen_active()) == 3);
    frame("search-results");

    lv_obj_t *duration = label(lv_screen_active(), "4:31");
    lv_obj_t *results_list = duration != NULL
        ? lv_obj_get_parent(lv_obj_get_parent(duration)) : NULL;
    CHECK(results_list != NULL);
    wheel(-1);
    int wheel_scroll = results_list != NULL ? lv_obj_get_scroll_y(results_list) : 0;
    CHECK(wheel_scroll > 0);
    swipe(170, 195, 0, 75);
    CHECK(results_list != NULL && lv_obj_get_scroll_y(results_list) < wheel_scroll);
    wheel(3);
    tap(185, 112);
    key(SDLK_TAB);
    CHECK(focused() != NULL && focused() != query);
    key(SDLK_DOWN);
    key(SDLK_DOWN);
    key(SDLK_RETURN);
    expect_track(player, "track_blue_distance_live");
    tap(180, 91);
    CHECK(label(lv_screen_active(), "Swipe up on artwork for lyrics") != NULL);
    swipe(344, 180, -70, 0);
    CHECK(label(lv_screen_active(), "NOW PLAYING") != NULL);
    swipe(344, 180, -70, 0);
    CHECK(label(lv_screen_active(), "5 matches") != NULL);
    CHECK(strcmp(lv_textarea_get_text(query), "Blue Distance") == 0);
    CHECK(focused() != NULL && focused() != query);
    key(SDLK_UP);
    key(SDLK_RETURN);
    expect_track(player, "track_blue_distance");
    key(SDLK_ESCAPE);
    CHECK(label(lv_screen_active(), "5 matches") != NULL);

    wheel(-3);
    int search_scroll = results_list != NULL ? lv_obj_get_scroll_y(results_list) : 0;
    CHECK(search_scroll > 0);
    tap(150, 270);
    CHECK(label(lv_screen_active(), "ALBUM DETAIL") != NULL);
    key(SDLK_ESCAPE);
    CHECK(label(lv_screen_active(), "5 matches") != NULL);
    CHECK(results_list != NULL && lv_obj_get_scroll_y(results_list) == search_scroll);
    swipe(344, 180, -70, 0);
    CHECK(label(lv_screen_active(), "Tracks") != NULL);
    CHECK(library_list != NULL && lv_obj_get_scroll_y(library_list) == prior_scroll);

    /* The launcher receives focus when Search closes. Enter reopens it. */
    key(SDLK_RETURN);
    CHECK(focused() == query);
    text_input("Mountain Echo");
    CHECK(label(lv_screen_active(), "No matches") != NULL);
    frame("search-no-matches");
    SDL_Event edit = {0};
    edit.type = SDL_TEXTEDITING;
    edit.edit.windowID = window_id;
    edit.edit.text[0] = 'x';
    CHECK(SDL_PushEvent(&edit) == 1);
    pump(100);
    key(SDLK_ESCAPE);
    CHECK(label(lv_screen_active(), "No matches") != NULL);
    key(SDLK_ESCAPE);
    CHECK(label(lv_screen_active(), "Tracks") != NULL);
    CHECK(library_list != NULL && lv_obj_get_scroll_y(library_list) == prior_scroll);

    tap(250, 110);
    if(strcmp(SDL_GetCurrentVideoDriver(), "dummy") == 0) {
        char oversize[130];
        memset(oversize, 'a', sizeof(oversize) - 1u);
        oversize[sizeof(oversize) - 1u] = '\0';
        paste_dummy(oversize);
        CHECK(strcmp(lv_textarea_get_text(query), "") == 0);
        paste_dummy("abc");
        CHECK(strcmp(lv_textarea_get_text(query), "abc") == 0);
        for(int i = 0; i < 3; ++i) key(SDLK_BACKSPACE);
    }
    text_input("\xE6\x98\x9F\xE3\x82\x92");
    CHECK(strlen(lv_textarea_get_text(query)) == 6);
    CHECK(label(lv_screen_active(), "1 match") != NULL);
    key(SDLK_BACKSPACE);
    CHECK(strcmp(lv_textarea_get_text(query), "\xE6\x98\x9F") == 0);
    text_input("\xC0\x80");
    CHECK(strlen(lv_textarea_get_text(query)) == 3);
    key(SDLK_BACKSPACE);
    for(unsigned i = 0; i < 4; ++i) text_input("1234567890123456789012345678901");
    text_input("\xF0\x9F\x8E\xB5");
    CHECK(strlen(lv_textarea_get_text(query)) == 128);
    text_input("x");
    CHECK(strlen(lv_textarea_get_text(query)) == 128);
    key(SDLK_BACKSPACE);
    CHECK(strlen(lv_textarea_get_text(query)) == 124);
    key(SDLK_ESCAPE);
    CHECK(label(lv_screen_active(), "Tracks") != NULL);
}

static void check_search_window_shutdown(void)
{
    tap(250, 110);
    lv_obj_t *query = focused();
    CHECK(query != NULL && lv_obj_check_type(query, &lv_textarea_class));
    if(query == NULL || !lv_obj_check_type(query, &lv_textarea_class)) return;

    text_input_burst("abcdefghijklmnopqrstuvwxyzabcdefghijklmn");
    SDL_Event close = {0};
    close.type = SDL_WINDOWEVENT;
    close.window.windowID = window_id;
    close.window.event = SDL_WINDOWEVENT_CLOSE;
    CHECK(SDL_PushEvent(&close) == 1);

    CHECK(sorane_platform_pump(&platform));
    CHECK(!sorane_platform_pump(&platform));
    CHECK(lv_display_get_default() == NULL);
}

int main(int argc, char **argv)
{
    if(argc == 2) capture_dir = argv[1];
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
    sorane_player_t player = {0};
    if(!sorane_platform_init(&platform)) return 1;
    if(!sorane_mock_player_init(&player)) {
        sorane_platform_deinit(&platform);
        return 1;
    }
    SDL_Renderer *renderer = lv_sdl_window_get_renderer(lv_display_get_default());
    SDL_Window *window = SDL_RenderGetWindow(renderer);
    window_id = window != NULL ? SDL_GetWindowID(window) : 0;
    CHECK(window_id != 0);
    SDL_SetEventFilter(filter_fixture_input, NULL);
    sorane_ui_init(&player);
    pump(350);
    swipe(170, 151, 70, 0);
    home("home-wrap-collections", "Collections");
    swipe(170, 151, 70, 0);
    home("home-wrap-queue", "Queue");
    swipe(190, 151, -70, 0);
    swipe(190, 151, -70, 0);
    home("home-wrap-now-playing", "Now Playing");

    swipe(190, 151, -70, 0);
    home("home-library", "Library");
    tap(180, 151);
    CHECK(label(lv_screen_active(), "Albums") != NULL);
    CHECK(check_flat_rows(lv_screen_active()) >= 3);
    frame("library-albums");
    frame("search-launcher");
    tap(140, 171);
    CHECK(label(lv_screen_active(), "Aerial Lines") != NULL);
    CHECK(check_flat_rows(lv_screen_active()) >= 2);
    frame("library-album-detail");
    swipe(344, 180, -70, 0);
    CHECK(label(lv_screen_active(), "Albums") != NULL);
    swipe(207, 150, -70, 0);
    CHECK(label(lv_screen_active(), "Artists") != NULL);
    CHECK(check_flat_rows(lv_screen_active()) >= 3);
    frame("library-artists");
    swipe(207, 150, -70, 0);
    CHECK(label(lv_screen_active(), "Tracks") != NULL);
    CHECK(check_flat_rows(lv_screen_active()) >= 3);
    frame("library-tracks");
    swipe(120, 150, 70, 0);
    swipe(120, 150, 70, 0);
    CHECK(label(lv_screen_active(), "Albums") != NULL);
    swipe(344, 180, -70, 0);
    home("home-return-library", "Library");
    swipe(190, 151, -70, 0);
    home("home-queue", "Queue");
    tap(180, 151);
    CHECK(label(lv_screen_active(), "QUEUE") != NULL);
    CHECK(check_flat_rows(lv_screen_active()) >= 3);
    frame("queue");
    lv_obj_t *next = label(lv_screen_active(), "Blue Distance");
    CHECK(next != NULL);
    lv_area_t next_before = {0};
    if(next != NULL) lv_obj_get_coords(next, &next_before);
    swipe(180, 248, 0, -80);
    CHECK(check_flat_rows(lv_screen_active()) >= 3);
    lv_area_t next_after = {0};
    if(next != NULL) lv_obj_get_coords(next, &next_after);
    CHECK(next != NULL && next_after.y1 < next_before.y1);
    frame("queue-scrolled");
    swipe(344, 180, -70, 0);
    CHECK(label(lv_screen_active(), "NOW PLAYING") != NULL);
    swipe(344, 180, -70, 0);
    home("home-return-queue", "Queue");
    swipe(190, 151, -70, 0);
    home("home-collections", "Collections");
    tap(180, 151);
    CHECK(label(lv_screen_active(), "Favorites") != NULL);
    CHECK(check_flat_rows(lv_screen_active()) >= 3);
    frame("collections");
    tap(160, 184);
    CHECK(label(lv_screen_active(), "Playlists") != NULL);
    CHECK(check_flat_rows(lv_screen_active()) >= 3);
    frame("collections-playlists");
    tap(160, 136);
    CHECK(label(lv_screen_active(), "Evening Notes") != NULL);
    CHECK(check_flat_rows(lv_screen_active()) == 3);
    frame("collections-playlist-detail");
    swipe(344, 180, -70, 0);
    CHECK(label(lv_screen_active(), "Playlists") != NULL);
    swipe(344, 180, -70, 0);
    CHECK(label(lv_screen_active(), "Favorites") != NULL);
    swipe(344, 180, -70, 0);
    home("home-return-collections", "Collections");
    swipe(170, 151, 70, 0);
    home("home-reverse-queue", "Queue");
    swipe(170, 151, 70, 0);
    home("home-reverse-library", "Library");
    tap(180, 151);
    CHECK(label(lv_screen_active(), "Albums") != NULL);

    mouse(SDL_MOUSEMOTION, 150, 174);
    mouse(SDL_MOUSEBUTTONDOWN, 150, 174);
    pump(480);
    mouse(SDL_MOUSEMOTION, 315, 248);
    CHECK(label(lv_screen_active(), "Preview S / release to jump") != NULL);
    frame("library-scrub-preview");
    mouse(SDL_MOUSEBUTTONUP, 315, 248);
    CHECK(label(lv_screen_active(), "Jumped to S") != NULL);
    frame("library-scrub-committed");

    swipe(344, 180, -70, 0);
    home("home-after-scrub", "Library");
    swipe(170, 151, 70, 0);
    tap(180, 151);
    CHECK(label(lv_screen_active(), "NOW PLAYING") != NULL);
    CHECK(visible_image(lv_screen_active()) != NULL);
    frame("now-playing-artwork");
    check_lyrics(&player);
    check_search(&player);
    check_search_window_shutdown();

    sorane_platform_deinit(&platform);
    sorane_player_deinit(&player);
    return failures != 0;
}
