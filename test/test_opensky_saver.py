import os
import re

import pytest

from harness.ui import PLAY

pytestmark = pytest.mark.ui

CLOCK_24 = re.compile(r"^\d\d:\d\d$")
CLOCK_12 = re.compile(r"^(?:[1-9]|1[0-2]):\d\d$")
DATE = re.compile(r"^[A-Z][a-z]+day, \d\d [A-Z][a-z]+$")
DAWN = "Alpha Band/First Light/01 Dawn.flac"


def maybe_shot(ui, name):
    shots_dir = os.environ.get("SAVER_SHOTS_DIR")
    if shots_dir:
        os.makedirs(shots_dir, exist_ok=True)
        ui.cmd("shot", os.path.join(shots_dir, name))


@pytest.mark.stack(settings={"ui.theme": "discfw-dark"})
def test_saver_ignored_on_discfw_dark(ui):
    assert ui.state()["saver"] == 0
    ui.cmd("saver")
    assert ui.state()["saver"] == 0
    assert ui.state()["nav"] == "home"


@pytest.mark.stack(settings={"ui.theme": "opensky-dark", "time.24h": "1"})
def test_saver_24h_12h_and_dismiss(ui, dsys):
    assert ui.state()["saver"] == 0
    ui.cmd("saver")
    assert ui.state()["saver"] == 1

    texts = ui.texts("top")
    assert any(CLOCK_24.match(t) for t in texts), texts
    assert any(DATE.match(t) for t in texts), texts
    assert "AM" not in texts and "PM" not in texts
    maybe_shot(ui, "saver-24h.png")

    dsys.set("time.24h", "0")
    ui.wait(lambda _: any(t in ("AM", "PM") for t in ui.texts("top")), what="AM/PM shown")
    texts = ui.texts("top")
    assert any(CLOCK_12.match(t) for t in texts), texts
    assert any(t in ("AM", "PM") for t in texts), texts
    maybe_shot(ui, "saver-12h.png")

    ui.tap(180, 180)
    assert ui.state()["saver"] == 0
    assert ui.state()["nav"] == "home"


@pytest.mark.stack(settings={"ui.theme": "opensky-dark", "time.24h": "1"})
def test_saver_shows_playing_track(ui, mpd):
    mpd.cmd(f'add "{DAWN}"')
    mpd.cmd("play 0")
    ui.wait(lambda s: s["title"] == "Dawn" and s["state"] == PLAY, what="Dawn playing")

    ui.cmd("saver")
    assert ui.state()["saver"] == 1
    texts = ui.texts("top")
    assert any("Dawn" in t for t in texts), texts
    maybe_shot(ui, "saver-playing.png")

    ui.back()
    assert ui.state()["saver"] == 0
    assert ui.state()["nav"] == "home"


@pytest.mark.stack(settings={"ui.theme": "opensky-dark", "lock.enabled": "1", "lock.unsynced": "show"})
def test_saver_dismiss_returns_to_lock_screen(stack, ui, dsys):
    mark = stack.watch.mark()
    dsys.cmd("action", "lock")
    stack.watch.wait("screen", lambda kv: kv["state"] == "off", since=mark)
    ui.wait(lambda s: s["screen"] == 0, what="screen off")
    ui.wake()
    ui.wait(lambda s: s["screen"] == 1 and s["locked"] == 1, what="lock screen visible")

    ui.cmd("saver")
    assert ui.state()["saver"] == 1
    ui.tap(180, 180)
    st = ui.state()
    assert (st["saver"], st["locked"]) == (0, 1)


@pytest.mark.stack(settings={"ui.theme": "opensky-dark"})
def test_saver_dismiss_on_key_and_close_cmd(ui):
    ui.cmd("saver")
    assert ui.state()["saver"] == 1
    ui.cmd("saver", "close")
    assert ui.state()["saver"] == 0

    ui.cmd("saver")
    assert ui.state()["saver"] == 1
    ui.cmd("hid", "add", "kbd")
    ui.cmd("hid", "ev", "kbd", "1", "57", "1")  # KEY_SPACE press
    assert ui.state()["saver"] == 0
    assert ui.state()["nav"] == "home"
    ui.cmd("hid", "del", "kbd")


@pytest.mark.stack(settings={"ui.theme": "opensky-dark"})
def test_saver_closes_on_screen_off(stack, ui, dsys):
    ui.cmd("saver")
    assert ui.state()["saver"] == 1
    mark = stack.watch.mark()
    dsys.cmd("action", "lock")
    stack.watch.wait("screen", lambda kv: kv["state"] == "off", since=mark)
    ui.wait(lambda s: s["screen"] == 0 and s["saver"] == 0, what="saver closed on screen off")
