import struct
import zlib

import pytest

from harness.ui import PLAY

pytestmark = pytest.mark.ui

DAWN = "Alpha Band/First Light/01 Dawn.flac"
THEMES = ["discfw-dark", "opensky-light", "opensky-dark", "something-light", "terminal-dark"]


def pixel(path, x, y):
    """RGB at x, y of a discui screenshot (8-bit RGB, unfiltered rows)."""
    with open(path, "rb") as f:
        data = f.read()
    pos, idat, width = 8, b"", 0
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            width = struct.unpack(">I", body[:4])[0]
        elif kind == b"IDAT":
            idat += body
        pos += n + 12
    raw = zlib.decompress(idat)
    i = y * (1 + width * 3) + 1 + x * 3
    return tuple(raw[i:i + 3])


def luma(rgb):
    return (rgb[0] * 299 + rgb[1] * 587 + rgb[2] * 114) / 1000


def shoot(ui, name):
    ui.idle()
    return ui.shot(name)


@pytest.mark.parametrize("theme", THEMES)
def test_theme_screens(make_stack, theme):
    stack = make_stack(settings={"ui.theme": theme})
    ui, dsys, mpd = stack.ui, stack.sys, stack.mpd
    home = shoot(ui, "home")
    # A point between the tile rows shows the page background.
    bg = pixel(home, 180, 16)
    if theme == "discfw-dark":
        assert bg == (0, 0, 0)
    if theme.endswith("-light"):
        assert pixel(home, 30, 180) != (0, 0, 0)
        assert luma(pixel(home, 30, 250)) > 150
    else:
        assert luma(pixel(home, 30, 250)) < 110

    mpd.cmd(f'add "{DAWN}"')
    mpd.cmd("play 0")
    ui.goto("nowplaying")
    ui.wait(lambda s: s["title"] == "Dawn" and s["state"] == PLAY, what="song in UI")
    mpd.cmd("pause 1")
    shoot(ui, "nowplaying")
    menu = sorted((t for t in ui.targets() if t.kind == "button"), key=lambda t: (t.y > 250, t.x))[1]
    ui.tap(menu.x, menu.y)
    assert ui.state()["modalk"] == "menu"
    shoot(ui, "menu")
    ui.back()

    for name in ("library", "settings"):
        ui.home()
        ui.goto(name)
        shoot(ui, name)
    ui.page("display")
    assert "Theme" in ui.rows().texts()
    shoot(ui, "display")
    ui.tap_row("Theme")
    shoot(ui, "theme-pick")
    ui.back()

    ui.home()
    ui.page("system")
    ui.tap_row("Reboot")
    assert ui.state()["modalk"] == "confirm"
    shoot(ui, "confirm")
    ui.back()

    ui.home()
    ui.goto("playlists")
    head = next(t for t in ui.targets() if t.kind == "label" and t.y < 70)
    ui.tap(head.x, head.y)
    ui.tap_row("New empty playlist…")
    assert ui.state()["modalk"] == "text"
    shoot(ui, "keyboard")
    ui.back()

    ui.home()
    ui.swipe(180, 6, 180, 200)
    assert ui.state()["shade"] == 1
    shoot(ui, "shade")
    ui.back()

    mark = stack.watch.mark()
    dsys.cmd("action", "lock")
    stack.watch.wait("screen", lambda kv: kv["state"] == "off", since=mark)
    ui.wait(lambda s: s["screen"] == 0, what="screen off in the UI")
    ui.wake()
    assert ui.wait(lambda s: s["screen"] == 1, what="screen on")["locked"] == 1
    shoot(ui, "lock")


def test_theme_change_restarts_ui_with_new_colours(stack, ui, dsys):
    before = pixel(ui.shot("before"), 30, 250)
    starts = stack.procs["discui"].starts
    dsys.set("ui.theme", "opensky-light")
    ui = stack.wait_respawn(starts)
    after = pixel(ui.shot("after"), 30, 250)
    assert luma(before) < 30 < 150 < luma(after)


def test_accent_defaults_to_the_theme_and_can_be_overridden(make_stack):
    def play_button(settings):
        ui = make_stack(settings=settings).ui
        ui.goto("nowplaying")
        play = max((t for t in ui.targets() if t.kind == "button" and t.y > 250), key=lambda t: t.w)
        return pixel(ui.shot("accent"), play.x - play.w // 2 + 6, play.y)

    assert make_stack().sys.get("ui.accent") == "theme"
    native = play_button({"ui.theme": "something-dark"})
    green = play_button({"ui.theme": "something-dark", "ui.accent": "green"})
    assert native[0] > 180 and native[1] < 90
    assert green[1] > green[0]
