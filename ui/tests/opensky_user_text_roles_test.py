#!/usr/bin/env python3
"""Widget-level font-role checks for multilingual Open Sky user data."""

from pathlib import Path
import re


UI = Path(__file__).resolve().parents[1]


def source(name: str) -> str:
    return (UI / name).read_text(encoding="utf-8")


def function_body(text: str, name: str) -> str:
    match = re.search(rf"\b{re.escape(name)}\s*\([^;]*?\)\s*\{{", text)
    assert match, f"missing function {name}"
    start = match.end()
    depth = 1
    for index in range(start, len(text)):
        if text[index] == "{":
            depth += 1
        elif text[index] == "}":
            depth -= 1
            if depth == 0:
                return text[start:index]
    raise AssertionError(f"unterminated function {name}")


def requires_role(file: str, function: str, widget: str, role: str) -> None:
    body = function_body(source(file), function)
    pattern = rf"lv_obj_set_style_text_font\s*\(\s*{re.escape(widget)}\s*,\s*TF\({re.escape(role)}\)"
    assert re.search(pattern, body), f"{file}:{function} must assign {widget} the TF({role}) widget role"


def test_opensky_track_artist_and_collection_widgets_use_user_roles() -> None:
    requires_role("home.c", "home_create", "g_np_title", "USER_16")
    requires_role("home.c", "home_create", "g_np_artist", "USER_14")
    requires_role("library.c", "row_two", "t", "USER_16")
    requires_role("library.c", "row_two", "s", "USER_14")
    requires_role("albumwall.c", "albumwall_refresh", "g_name", "USER_18")
    requires_role("albumwall.c", "albumwall_refresh", "g_artist", "USER_16")
    requires_role("folderbrowser.c", "fb_bind", "nm", "USER_16")
    requires_role("playlistview.c", "plv_bind", "t", "USER_16")
    requires_role("playlistview.c", "plv_bind", "a", "USER_14")
    requires_role("npmenus.c", "menu_row", "l", "USER_16")
    requires_role("upnext.c", "un_add_row", "t", "USER_16")
    upnext = function_body(source("upnext.c"), "un_add_row")
    assert "lv_label_set_text(t, q->title[0] ? q->title : \"Untitled\")" in upnext
    assert re.search(r"lv_obj_set_style_text_font\s*\(\s*s\s*,\s*cur\s*\?\s*TF\(UI_14\)\s*:\s*TF\(USER_14\)", upnext)

    saver = function_body(source("saver.c"), "relayout")
    assert re.search(r"if\s*\(g_track\s*&&\s*sky\).*?TF\(USER_16\)", saver, re.S)
    assert re.search(r"if\s*\(g_artist\s*&&\s*sky\).*?TF\(USER_14\)", saver, re.S)


def test_folder_path_widget_keeps_its_12px_theme_face_and_script_fallback() -> None:
    folder = source("folderbrowser.c")
    create = function_body(folder, "folderbrowser_create")
    assert "g_path_label" in function_body(folder, "folder_opensky_path")
    assert re.search(r"lv_label_set_text\s*\(\s*g_path_label\s*,\s*path\s*\)", function_body(folder, "folder_opensky_path"))
    assert re.search(r"lv_obj_set_style_text_font\s*\(\s*g_path_label\s*,\s*TF\(UI_12\)", create)

    # TF(UI_12) is a theme-selected face; theme_font_chain attaches the existing
    # same-size multilingual chain, which covers intl, optional TTC, and CJK fonts.
    theme = source("theme.c")
    chain = function_body(theme, "theme_font_chain")
    assert "tf->fallback = ui_font_cjk(px)" in chain
    ui = source("ui.c")
    cjk = function_body(ui, "ui_font_cjk")
    assert "ui_intl_font(size)" in cjk and "fontft_font(size)" in cjk
    assert "s_cjk" in cjk and "s_font[size].fallback = next" in cjk


if __name__ == "__main__":
    for test in (
        test_opensky_track_artist_and_collection_widgets_use_user_roles,
        test_folder_path_widget_keeps_its_12px_theme_face_and_script_fallback,
    ):
        test()
        print(f"PASS {test.__name__}")
