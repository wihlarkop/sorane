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


if __name__ == "__main__":
    for test in (
        test_opensky_scroll_and_back_targets_fit_the_circular_safe_area,
        test_music_detail_uses_scrollable_wrapping_opensky_typography,
    ):
        test()
        print(f"PASS {test.__name__}")
