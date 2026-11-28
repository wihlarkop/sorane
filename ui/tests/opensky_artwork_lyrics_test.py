#!/usr/bin/env python3
"""Source contract regressions for Open Sky immersive artwork and lyrics."""

from pathlib import Path
import re


UI = Path(__file__).resolve().parents[1]


def read(name: str) -> str:
    return (UI / name).read_text(encoding="utf-8")


def body(text: str, name: str) -> str:
    match = re.search(rf"\b{re.escape(name)}\s*\([^;]*?\)\s*\{{", text)
    assert match, f"missing function {name}"
    depth = 1
    for pos in range(match.end(), len(text)):
        depth += (text[pos] == "{") - (text[pos] == "}")
        if not depth:
            return text[match.end():pos]
    raise AssertionError(f"unterminated function {name}")


def test_artwork_overlay_keeps_lyrics_and_navigation_open_sky_only() -> None:
    ui = read("ui.c")
    opened = body(ui, "ui_np_fsart_open")
    assert "if(opensky_active())" in opened
    assert "lyrics_immersive_open()" in opened
    click = body(ui, "fsart_click_cb")
    assert "fsart_lyrics_visible = !fsart_lyrics_visible" in click
    assert "lyrics_immersive_visible(fsart_lyrics_visible)" in click
    gesture = body(ui, "ui_np_fsart_gesture")
    assert 'if(dy < 0)' in gesture and "lyrics_immersive_focus(1)" in gesture
    assert "else ui_np_fsart_close()" in gesture


def test_lyrics_reuse_player_clock_and_handle_late_results_and_track_changes() -> None:
    lyrics = read("lyrics.c")
    render = body(lyrics, "immersive_render")
    assert "lrc_index_at(g_ll, g_nll, lyrics_position())" in render
    assert "TC(TEXT_LYRICS)" in render and "TC(TEXT_MUTED)" in render
    assert "lv_label_set_text(g_imm_plain, g_lplain)" in render
    poll = body(lyrics, "lyrics_poll")
    assert "g_immersive && ui_np_fsart_active()" in poll
    assert "lyrics_immersive_open()" in poll and "strcmp(st.path, g_path)" in poll
    assert "show_timed(g_lbuf, on)" in poll


def test_missing_lyrics_feedback_requires_explicit_focus_and_fits_round_safe_area() -> None:
    lyrics = read("lyrics.c")
    render = body(lyrics, "immersive_render")
    assert 'if(g_imm_focus && !g_imm_loading) immersive_status("No synchronized lyrics\\nfor this track")' in render
    assert "lv_obj_set_size(g_imm_box, 240" in render
    assert "lv_obj_set_width(g_imm_line[i], 240)" in body(lyrics, "lyrics_immersive_create")
    ui = read("ui.c")
    assert 'lv_label_set_text(fsart_missing, "ARTWORK UNAVAILABLE")' in ui
    assert "fsart_fallback" in ui


if __name__ == "__main__":
    for test in (
        test_artwork_overlay_keeps_lyrics_and_navigation_open_sky_only,
        test_lyrics_reuse_player_clock_and_handle_late_results_and_track_changes,
        test_missing_lyrics_feedback_requires_explicit_focus_and_fits_round_safe_area,
    ):
        test()
        print(f"PASS {test.__name__}")
