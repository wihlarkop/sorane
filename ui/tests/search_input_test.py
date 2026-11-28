#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the real on-screen keyboard callback and Search commit contract."""
from pathlib import Path
import os
import subprocess
import tempfile

UI = Path(__file__).resolve().parents[1]


def c_function(source: str, signature: str) -> str:
    start = source.index(signature)
    brace = source.index("{", start)
    depth = 0
    for pos in range(brace, len(source)):
        if source[pos] == "{":
            depth += 1
        elif source[pos] == "}":
            depth -= 1
            if depth == 0:
                return source[start : pos + 1]
    raise ValueError(f"unterminated function: {signature}")


kb = (UI / "kbinput.c").read_text(encoding="utf-8")
search = (UI / "search.c").read_text(encoding="utf-8")
keyboard_callback = c_function(kb, "static void skb_key_cb(lv_event_t *e)")
query_done = c_function(search, "static void on_query_done(const char *text)")
search_leave = c_function(search, "void search_leave(void)")
screenmgr = (UI / "screenmgr.c").read_text(encoding="utf-8")
screen_leave = c_function(screenmgr, "static void screen_leave(int from, int to)")

assert 'ui_on(k->btn, skb_key_cb, LV_EVENT_CLICKED' in kb
assert 'ui_on(k->btn, skb_key_cb, LV_EVENT_LONG_PRESSED' in kb
assert 'lv_textarea_set_text(c->ta, "")' in keyboard_callback
assert "lv_textarea_delete_char(c->ta)" in keyboard_callback
assert "if(text) on_query(text)" in query_done

# Ending a Search visit clears its query, empty state/results, clear control,
# and scroll position; a keyboard Cancel stays inside the visit and preserves it.
assert "if (from == SCR_SEARCH && to != SCR_SEARCH) search_leave();" in screen_leave
assert "g_query[0]=0" in search_leave
assert 'lv_label_set_text(g_bar_lbl, "Search library")' in search_leave
assert "lv_obj_add_flag(g_clear, LV_OBJ_FLAG_HIDDEN)" in search_leave
assert "search_layout(0)" in search_leave and "rebuild(g_query)" in search_leave
assert "lv_obj_scroll_to_y(g_results, 0, LV_ANIM_OFF)" in search_leave

harness = r'''#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { char text[128]; } lv_obj_t;
typedef int lv_event_code_t;
typedef struct { lv_event_code_t code; void *user_data; } lv_event_t;
enum { LV_EVENT_LONG_PRESSED = 1, LV_EVENT_CLICKED = 2 };
typedef enum { SKB_LOWER, SKB_UPPER, SKB_NUM, SKB_SYM } skb_mode_t;
typedef enum { SKB_CHAR, SKB_SHIFT, SKB_MODE, SKB_SPACE, SKB_BKSP, SKB_OK } skb_kind_t;
typedef struct skb_s skb_t;
typedef struct { skb_t *ctx; skb_kind_t kind; uint8_t row, col; lv_obj_t *btn, *label; } skb_key_t;
struct skb_s { lv_obj_t *kb, *ta; void (*submit)(void); skb_mode_t mode; skb_key_t keys[31]; uint8_t key_count; };
static const char *g_search_query;
static lv_event_code_t lv_event_get_code(lv_event_t *e) { return e->code; }
static void *lv_event_get_user_data(lv_event_t *e) { return e->user_data; }
static void lv_textarea_set_text(lv_obj_t *ta, const char *s) { snprintf(ta->text, sizeof ta->text, "%s", s); }
static void lv_textarea_add_text(lv_obj_t *ta, const char *s) { strncat(ta->text, s, sizeof ta->text - strlen(ta->text) - 1); }
static void lv_textarea_delete_char(lv_obj_t *ta) { size_t n = strlen(ta->text); if(n) ta->text[n - 1] = '\0'; }
static char skb_char(const skb_t *c, uint8_t row, uint8_t col) { (void)row; (void)col; return c->mode == SKB_UPPER ? 'A' : 'a'; }
static void skb_refresh(skb_t *c) { (void)c; }
static void on_query(const char *text) { if(text) g_search_query = text; }
'''

main = r'''int main(void) {
    lv_obj_t ta = {{0}}, btn = {{0}}, label = {{0}};
    skb_t ctx = { .ta = &ta, .mode = SKB_LOWER };
    skb_key_t backspace = { .ctx = &ctx, .kind = SKB_BKSP };
    skb_key_t letter = { .ctx = &ctx, .kind = SKB_CHAR, .row = 0, .col = 0 };
    backspace.btn = letter.btn = &btn;
    backspace.label = letter.label = &label;
    lv_event_t ev = { .user_data = &backspace };

    lv_textarea_set_text(&ta, "disc");
    ev.code = LV_EVENT_CLICKED;
    skb_key_cb(&ev);
    assert(strcmp(ta.text, "dis") == 0); /* individual deletion */
    skb_key_cb(&ev); skb_key_cb(&ev);
    assert(strcmp(ta.text, "d") == 0);   /* repeated deletion */
    skb_key_cb(&ev); skb_key_cb(&ev);
    assert(strcmp(ta.text, "") == 0);    /* empty and extra delete are safe */

    lv_textarea_set_text(&ta, "clear me");
    ev.code = LV_EVENT_LONG_PRESSED;
    skb_key_cb(&ev);
    ev.code = LV_EVENT_CLICKED;            /* release may also deliver CLICKED */
    skb_key_cb(&ev);
    assert(strcmp(ta.text, "") == 0);    /* hold-to-clear */
    ev.user_data = &letter;
    skb_key_cb(&ev);
    assert(strcmp(ta.text, "a") == 0);    /* retyping after clear */

    g_search_query = "previous";
    on_query_done(NULL);                   /* Cancel */
    assert(strcmp(g_search_query, "previous") == 0);
    on_query_done("");                     /* confirmed empty query */
    assert(strcmp(g_search_query, "") == 0);
    on_query_done("again");                /* confirmed nonempty query */
    assert(strcmp(g_search_query, "again") == 0);
    puts("PASS keyboard deletion, hold-clear, retyping, cancel, and confirmed queries");
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="diskos-search-input-") as tmp:
    c_path = Path(tmp) / "search_input_test.c"
    exe = Path(tmp) / "search_input_test"
    c_path.write_text(harness + "\n" + keyboard_callback + "\n" + query_done + "\n" + main,
                      encoding="utf-8")
    compiler = os.environ.get("CC", "cc")
    subprocess.run([compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", str(c_path), "-o", str(exe)], check=True)
    result = subprocess.run([str(exe)], check=True, text=True, capture_output=True)
    print(result.stdout, end="")
