#!/usr/bin/env python3
"""Source contract checks for the Open Sky music Song Info layout."""

from pathlib import Path
import math
import re
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / "songinfo.c").read_text(encoding="utf-8")
MOCKUP = (ROOT.parent / "docs/design/roadmap57/r05-song-info/open-sky-song-info-mockups.svg").read_text(encoding="utf-8")
ET.fromstring(MOCKUP)


def constant(name: str) -> int:
    match = re.search(rf"#define\s+{name}\s+(\d+)", SOURCE)
    assert match, f"missing layout constant {name}"
    return int(match.group(1))


def rect_corners_inside_circle(x: int, y: int, width: int, height: int) -> bool:
    return all(
        math.hypot(px - 180, py - 180) <= 179
        for px, py in ((x, y), (x + width, y), (x, y + height), (x + width, y + height))
    )


def test_opensky_scroll_and_back_targets_fit_the_circular_safe_area() -> None:
    assert rect_corners_inside_circle(
        constant("SI_OS_VIEW_X"), constant("SI_OS_VIEW_Y"),
        constant("SI_OS_VIEW_W"), constant("SI_OS_VIEW_H"),
    )
    assert rect_corners_inside_circle(
        constant("SI_OS_BACK_X") - constant("SI_OS_BACK_EXT"),
        constant("SI_OS_BACK_Y") - constant("SI_OS_BACK_EXT"),
        constant("SI_OS_BACK_W") + 2 * constant("SI_OS_BACK_EXT"),
        constant("SI_OS_BACK_H") + 2 * constant("SI_OS_BACK_EXT"),
    )


def test_music_detail_uses_scrollable_wrapping_opensky_typography() -> None:
    assert "LV_DIR_VER" in SOURCE
    assert "LV_LABEL_LONG_WRAP" in SOURCE
    assert "theme_font_fixed(THEME_FONT_UI_14)" in SOURCE
    assert "theme_font_fixed(THEME_FONT_USER_14)" in SOURCE
    assert 'strcmp(kit->id, "Open Sky") == 0' in SOURCE
    assert "SI_OS_SCROLL" in SOURCE
    assert "Unknown artist" in SOURCE and "Unknown album" in SOURCE
    assert "TRACK_PATH_MAX]; si_fmt_folder" in SOURCE
    assert not re.search(r"font:[^}]*Georgia", MOCKUP)
    assert "font:13px system-ui,sans-serif" in MOCKUP
    assert "font:14px system-ui,sans-serif" in MOCKUP
    assert "SCROLL" in MOCKUP
    assert "—" in MOCKUP


def test_user_metadata_widgets_select_user_fallback_font_roles() -> None:
    # Inspect the role selected on the actual production widget constructors.
    label_factory = SOURCE[SOURCE.index("static lv_obj_t *si_os_label"):SOURCE.index("static lv_obj_t *si_os_card")]
    assert "user_text ? THEME_FONT_USER_14 : THEME_FONT_UI_14" in label_factory
    assert re.search(r"g_os_album\s*=\s*si_os_label\([^;]*,\s*14,\s*1\)", SOURCE)
    genre_style = re.search(r"static void si_os_row_style\(int index\)(.*?)\n}\n", SOURCE, re.S)
    assert genre_style, "missing production row styling for Genre widget"
    assert re.search(r"if\s*\(index\s*==\s*F_GENRE\s*\).*?theme_font_fixed\(THEME_FONT_USER_14\)", genre_style.group(1), re.S)
    # The shared USER role is backed by ui_font_cjk(14), whose glyph coverage
    # is exercised by font_coverage_test.py for mixed scripts.
    assert "case THEME_FONT_USER_14: return ui_font_cjk(14);" in (ROOT / "theme.c").read_text(encoding="utf-8")


def test_songinfo_scroll_resets_on_entry_and_track_identity_only() -> None:
    setter = SOURCE[SOURCE.index("void songinfo_set("):]
    reset = SOURCE[SOURCE.index("static void si_scroll_reset"):SOURCE.index("static void si_os_make_layout")]
    assert "lv_obj_scroll_to_y(g_list, 0, LV_ANIM_OFF)" in reset
    assert "lv_obj_scroll_to_y(g_os_panel, 0, LV_ANIM_OFF)" in reset
    enter = re.search(r"void songinfo_enter\(void\)\s*\{([^}]*)\}", SOURCE)
    assert enter and "si_scroll_reset()" in enter.group(1)
    screenmgr = (ROOT / "screenmgr.c").read_text(encoding="utf-8")
    assert "if (to == SCR_SONGINFO && to != from) songinfo_enter();" in screenmgr
    # `changed` comes from si_poll(path, subtrack), while worker completion only
    # sets `have`; the scroll reset must not be keyed to async metadata arrival.
    assert "si_poll(st->path, tk_track, &tech, &changed)" in setter
    assert re.search(r"if\(current && changed\)\s+si_scroll_reset\(\)", setter)
    poll = SOURCE[SOURCE.index("static int si_poll("):SOURCE.index("static lv_obj_t *si_os_label")]
    assert "strcmp(g_si_path, path) != 0 || g_si_track != track" in poll
    assert "*changed = 1" in poll
    assert "if(have) cur = tech;" in setter
    assert not re.search(r"if\s*\(have\).*?si_scroll_reset", setter, re.S)


if __name__ == "__main__":
    for test in (
        test_opensky_scroll_and_back_targets_fit_the_circular_safe_area,
        test_music_detail_uses_scrollable_wrapping_opensky_typography,
        test_user_metadata_widgets_select_user_fallback_font_roles,
        test_songinfo_scroll_resets_on_entry_and_track_identity_only,
    ):
        test()
        print(f"PASS {test.__name__}")
