import os
import re

import pytest

from harness.ui import PAUSE, PLAY

pytestmark = pytest.mark.ui

DAWN = "Alpha Band/First Light/01 Dawn.flac"
LONG = "Long/Long Song.flac"


def maybe_shot(ui, name):
    shots_dir = os.environ.get("LYRICS_SHOTS_DIR")
    if shots_dir:
        os.makedirs(shots_dir, exist_ok=True)
        ui.cmd("shot", os.path.join(shots_dir, f"{name}.png"))


def lyric_line_center(ui, text):
    for line in ui.dump("top"):
        m = re.search(r"label (-?\d+),(-?\d+) (\d+)x(\d+).* text=(.*)$", line)
        if m and m.group(5) == text:
            x, y, w, h = map(int, m.groups()[:4])
            return x + w // 2, y + h // 2
    raise AssertionError(f"no lyric line {text!r}")


@pytest.mark.parametrize("theme, hour, shot_name", [
    ("opensky-light", "13", "lyrics-glow-day"),
    ("opensky-dark", "23", "lyrics-glow-night"),
])
def test_opensky_tap_lyric_line_seeks_and_glows(make_stack, theme, hour, shot_name):
    s = make_stack(settings={"ui.theme": theme})
    ui, mpd = s.ui, s.mpd

    ui.cmd("skyhour", hour)
    mpd.cmd(f'add "{DAWN}"')
    mpd.cmd("play 0")
    ui.goto("nowplaying")
    ui.wait(lambda st: st["title"] == "Dawn" and st["state"] == PLAY, what="Dawn playing")
    ui.wait(lambda st: st["lyrics"] == 3, what="synced lyrics loaded")
    mpd.cmd("pause 1")
    ui.wait(lambda st: st["state"] == PAUSE, what="paused")

    # Swipe up on Now Playing cover opens Open Sky lyrics modal on page 1
    ui.swipe(180, 160, 180, 50)
    st = ui.wait(lambda st: st["modalk"] == "custom" and st["cvpage"] == 1, what="opensky lyrics open")
    assert st["synced"] == 1

    # Tap third line -> seeks playback to ~2000 ms
    x, y = lyric_line_center(ui, "Third line, the end")
    ui.tap(x, y)
    mpd_st = mpd.wait(lambda ms: float(ms["elapsed"]) >= 1.85, what="seek to third line")
    assert abs(float(mpd_st["elapsed"]) - 2.0) < 0.2
    assert ui.wait(lambda st: st["lyrline"] == 2, what="active line 2")["lyrline"] == 2
    maybe_shot(ui, shot_name)

    # Tap second line -> seeks back to ~1000 ms
    x, y = lyric_line_center(ui, "Second line of dawn")
    ui.tap(x, y)
    mpd_st = mpd.wait(lambda ms: 0.8 <= float(ms["elapsed"]) <= 1.25, what="seek to second line")
    assert ui.wait(lambda st: st["lyrline"] == 1, what="active line 1")["lyrline"] == 1

    ui.back()
    assert ui.state()["modal"] == 0
