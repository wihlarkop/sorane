"""Favorites, play history, audiobook bookmarks and "Play next"."""
import os
import time

import pytest

from harness.media import tone
from harness.ui import PLAY

pytestmark = pytest.mark.ui

DAWN = "Alpha Band/First Light/01 Dawn.flac"
ROAD = "Alpha Band/First Light/02 Morning Road.flac"
NOON = "Alpha Band/First Light/03 High Noon.flac"
LONG = "Long/Long Song.flac"
CH1 = "Audiobooks/Tale/01.flac"
CH2 = "Audiobooks/Tale/02.flac"
BOOKS = pytest.mark.stack(copy_music=True)


def state_file(*records):
    return {"data/sorane.state": "sorane_state 1\n" + "".join("\t".join(map(str, r)) + "\n" for r in records)}


def esc(uri):
    return uri.replace("%", "%25")


def records(stack, tag):
    try:
        with open(f"{stack.data}/sorane.state") as f:
            return [line.split("\t")[1:] for line in f.read().splitlines() if line.startswith(tag + "\t")]
    except FileNotFoundError:
        return []


def saved(stack, tag):
    """Restarting the UI writes the store out."""
    stack.restart_discui()
    return records(stack, tag)


def texts(ui):
    return ui.rows().texts()


def library(stack, *path):
    stack.ui.home()
    stack.ui.goto("library")
    for p in path:
        stack.ui.tap_row(p)


def play(ui, mpd, *uris):
    mpd.cmd("clear")
    for u in uris:
        mpd.cmd(f'add "{u}"')
    mpd.cmd("play 0")
    return ui.wait(lambda s: s["uri"] == uris[0] and s["state"] == PLAY, what="playing")


def heart(ui):
    return next((t for t in ui.targets() if t.kind == "button" and t.text in ("♥", "♡")), None)


def now_playing(ui, mpd, uri=LONG):
    mpd.cmd(f'add "{uri}"')
    mpd.cmd("play 0")
    mpd.cmd("pause 1")
    ui.goto("nowplaying")
    ui.wait(lambda s: s["uri"] == uri, what="song in UI")


def confirm(ui, label):
    ui.tapt(label)


@pytest.mark.stack(settings={"ui.theme": "discfw-dark"})
def test_heart_toggles_and_survives_restart(stack, ui, mpd):
    now_playing(ui, mpd)
    h = heart(ui)
    assert h.text == "♡" and h.w >= 44 and h.h >= 44
    for x in (h.x - h.w // 2, h.x + h.w // 2):
        for y in (h.y - h.h // 2, h.y + h.h // 2):
            assert (x - 180) ** 2 + (y - 180) ** 2 <= 180 ** 2
    n = ui.state()["toastn"]
    ui.tap(h.x, h.y)
    assert ui.wait_toast(n)["toast"] == "Added to favorites"
    assert heart(ui).text == "♥"
    ui.shot("heart-on")
    assert records(stack, "fav") == [], "written at once, not throttled"
    assert [r[0] for r in saved(stack, "fav")] == [LONG]
    stack.ui.goto("nowplaying")
    assert heart(stack.ui).text == "♥"


@pytest.mark.stack(settings={"ui.theme": "discfw-dark"})
def test_menu_adds_and_removes_favorite(ui, mpd):
    now_playing(ui, mpd)
    for label, mark in (("Add to favorites", "♥"), ("Remove from favorites", "♡")):
        menu = sorted((t for t in ui.targets() if t.kind == "button" and t.x > 250 and t.y < 250), key=lambda t: t.y)[0]
        ui.tap(menu.x, menu.y)
        ui.tap_row(label)
        assert heart(ui).text == mark


def test_library_song_menu_favorites_view(stack, ui, mpd):
    library(stack, "Favorites")
    assert ui.rows().count == 0
    library(stack, "Songs")
    for name in ("Dawn", "High Noon"):
        ui.hold_row(name)
        ui.tap_row("Add to favorites")
    ui.back()
    ui.tap_row("Favorites")
    assert texts(ui) == ["Shuffle all", "High Noon", "Dawn"]
    ui.shot("favorites")
    ui.hold_row("High Noon")
    ui.tap_row("Remove from favorites")
    assert texts(ui) == ["Shuffle all", "Dawn"]
    ui.tap_row("Dawn")
    mpd.wait(lambda s: s["state"] == "play", what="playing")
    assert mpd.queue_files() == [DAWN]


@pytest.mark.stack(settings={"ui.theme": "discfw-dark"},
                   files=state_file(("fav", ROAD, 1), ("fav", "Gone/nothing.flac", 2), ("fav", esc(DAWN), 3)))
def test_favorites_skip_missing_songs_and_keep_them(stack, ui, mpd):
    library(stack, "Favorites")
    assert texts(ui) == ["Shuffle all", "Dawn", "Morning Road"]
    ui.back()
    ui.hold_row("Favorites")
    ui.tap_row("Add to queue")
    assert mpd.queue_files() == [DAWN, ROAD]
    ui.hold_row("Favorites")
    ui.tap_row("Add to playlist…")
    ui.row(0)
    ui.type("Loved")
    assert mpd.playlist("Loved") == [DAWN, ROAD]
    ui.hold_row("Favorites")
    ui.tap_row("Play")
    mpd.wait(lambda s: s["state"] == "play", what="playing")
    assert mpd.queue_files() == [DAWN, ROAD]
    ui.goto("library")
    ui.hold_row("Favorites")
    ui.tap_row("Shuffle")
    assert mpd.wait(lambda s: s["random"] == "1", what="shuffle")
    library(stack, "Favorites", "Morning Road")
    ui.goto("nowplaying")
    h = heart(ui)
    ui.tap(h.x, h.y)
    assert sorted(r[0] for r in saved(stack, "fav")) == [DAWN, "Gone/nothing.flac"]


MANY = state_file(*[("fav", f"Gone/{i:05d} {'x' * 60}.flac", i) for i in range(4093)], ("fav", ROAD, 5000),
                  ("fav", DAWN, 5001), ("fav", NOON, 5002))


@pytest.mark.stack(files=MANY)
def test_4096_favorites(stack, ui, mpd):
    ui.goto("library")
    start = time.monotonic()
    ui.tap_row("Favorites")
    assert texts(ui) == ["Shuffle all", "High Noon", "Dawn", "Morning Road"]
    assert time.monotonic() - start < 8
    library(stack, "Songs")
    n = ui.state()["toastn"]
    ui.hold_row("Dusk")
    ui.tap_row("Add to favorites")
    assert ui.wait_toast(n)["toast"] == "Favorites are full"
    assert len(records(stack, "fav")) == 4096


@pytest.mark.stack(files=state_file(("hist", DAWN, 2, 100), ("hist", ROAD, 5, 50), ("hist", NOON, 1, 200)))
def test_history_views_order_and_clear(stack, ui):
    library(stack, "Recently played")
    assert texts(ui) == ["Shuffle all", "High Noon", "Dawn", "Morning Road"]
    library(stack, "Most played")
    assert texts(ui) == ["Shuffle all", "Morning Road", "Dawn", "High Noon"]
    ui.page("library")
    ui.tap_row("Clear play history…")
    confirm(ui, "Cancel")
    assert len(records(stack, "hist")) == 3
    ui.page("library")
    ui.tap_row("Clear play history…")
    confirm(ui, "Clear")
    library(stack, "Most played")
    assert ui.rows().count == 0
    assert saved(stack, "hist") == []


def counts(stack):
    return {r[0]: int(r[1]) for r in saved(stack, "hist")}


def test_play_counted_once_and_loops_count_again(stack, ui, mpd):
    play(ui, mpd, DAWN)
    mpd.wait(lambda s: s["state"] == "stop", timeout=10, what="song over")
    time.sleep(1)
    assert counts(stack) == {DAWN: 1}
    mpd.cmd("repeat 1")
    mpd.cmd("single 1")
    play(stack.ui, mpd, ROAD)
    time.sleep(8)
    mpd.cmd("stop")
    assert counts(stack)[ROAD] >= 2


def test_seek_and_pause_do_not_count(stack, ui, mpd):
    play(ui, mpd, LONG)
    for sec in (25, 1, 30, 2):
        mpd.cmd(f"seekcur {sec}")
        time.sleep(0.6)
    mpd.cmd("pause 1")
    time.sleep(2)
    assert counts(stack) == {}
    mpd.cmd("stop")
    play(stack.ui, mpd, LONG)
    time.sleep(21)
    mpd.cmd("seekcur 1")
    time.sleep(2)
    mpd.cmd("pause 1")
    time.sleep(1)
    mpd.cmd("pause 0")
    time.sleep(1)
    assert counts(stack) == {LONG: 1}


@pytest.mark.stack(settings={"lib.history": "0"})
def test_history_off(stack, ui, mpd):
    play(ui, mpd, DAWN)
    mpd.wait(lambda s: s["state"] == "stop", timeout=10, what="song over")
    assert counts(stack) == {}


def add_book(stack, mpd):
    for i, uri in enumerate((CH1, CH2)):
        tone(f"{stack.music}/{uri}", seconds=60, freq=300 + i * 100, tags={"title": f"Chapter {i + 1}"})
    mpd.cmd("update")
    mpd.wait_updated()


def listen(stack, mpd, at):
    """Plays chapter 1 up to a position, then switches to another song."""
    play(stack.ui, mpd, CH1)
    mpd.cmd(f"seekcur {at}")
    stack.ui.wait(lambda s: s["elapsed"] >= at * 1000, what="position")
    time.sleep(1)
    play(stack.ui, mpd, DAWN)


@BOOKS
def test_audiobook_resume_and_start_over(stack, ui, mpd):
    add_book(stack, mpd)
    listen(stack, mpd, 30)
    play(ui, mpd, CH1)
    ui.wait(lambda s: s["modalk"] == "choice", what="resume question")
    ui.shot("resume")
    ui.tapt("Resume")
    mpd.wait(lambda s: float(s.get("elapsed", 0)) >= 30, what="resumed")
    play(ui, mpd, DAWN)
    play(ui, mpd, CH1)
    ui.wait(lambda s: s["modalk"] == "choice", what="resume question")
    ui.tapt("Start over")
    play(ui, mpd, DAWN)
    assert saved(stack, "bmk") == []


@BOOKS
def test_audiobook_finished_clears_bookmark(stack, ui, mpd):
    add_book(stack, mpd)
    listen(stack, mpd, 30)
    assert [r[0] for r in saved(stack, "bmk")] == [CH1]
    play(stack.ui, mpd, CH1)
    stack.ui.wait(lambda s: s["modalk"] == "choice", what="resume question")
    stack.ui.tapt("Resume")
    mpd.cmd("seekcur 57")
    mpd.wait(lambda s: s["state"] == "stop", timeout=10, what="end of the book")
    time.sleep(1)
    assert saved(stack, "bmk") == []


@BOOKS
def test_continue_listening(stack, ui, mpd):
    add_book(stack, mpd)
    ui.goto("library")
    assert "Continue listening" not in texts(ui)
    listen(stack, mpd, 30)
    ui.goto("library")
    ui.tap_row("Continue listening")
    rows = ui.rows()
    assert rows.texts() == ["Chapter 1"] and rows[0].right.startswith("0:3")
    ui.shot("continue")
    ui.tap_row("Chapter 1")
    mpd.wait(lambda s: s["state"] == "play" and float(s.get("elapsed", 0)) >= 30, what="resumed")
    assert mpd.queue_files() == [CH1, CH2]
    assert ui.state()["modal"] == 0


@pytest.mark.stack(settings={"ui.theme": "discfw-dark"},
                   files={"data/sorane.state": "not a state file\n\x01\x02\n"})
def test_corrupt_state_is_kept_aside(stack, ui, mpd):
    with open(f"{stack.data}/sorane.state.bad") as f:
        assert f.read().startswith("not a state file")
    library(stack, "Favorites")
    assert ui.rows().count == 0
    now_playing(ui, mpd)
    h = heart(ui)
    ui.tap(h.x, h.y)
    assert [r[0] for r in saved(stack, "fav")] == [LONG]


@pytest.mark.stack(files=state_file(("fav", DAWN, 1), ("fav",)))
def test_damaged_line_keeps_the_rest(stack, ui):
    assert os.path.exists(f"{stack.data}/sorane.state.bad")
    assert [r[0] for r in records(stack, "fav")] == [DAWN]
    library(stack, "Favorites")
    assert texts(ui) == ["Shuffle all", "Dawn"]


@pytest.mark.stack(settings={"ui.theme": "discfw-dark"})
def test_written_once_a_minute(stack, ui, mpd):
    now_playing(ui, mpd)
    h = heart(ui)
    ui.tap(h.x, h.y)
    deadline = time.monotonic() + 65
    while not records(stack, "fav") and time.monotonic() < deadline:
        time.sleep(1)
    assert [r[0] for r in records(stack, "fav")] == [LONG]


@pytest.mark.stack(settings={"ui.theme": "discfw-dark"})
def test_written_on_shutdown(stack, ui, dsys, mpd):
    now_playing(ui, mpd)
    h = heart(ui)
    ui.tap(h.x, h.y)
    mark = stack.watch.mark()
    stack.expect_exit["discsys"] = True
    dsys.cmd("poweroff")
    stack.watch.wait("shutdown", since=mark)
    deadline = time.monotonic() + 10
    while not records(stack, "fav") and time.monotonic() < deadline:
        time.sleep(0.1)
    assert [r[0] for r in records(stack, "fav")] == [LONG]


def next_up(mpd):
    st = mpd.status()
    return mpd.queue_files()[int(st["song"]) + 1]


def queue_of(ui, mpd):
    play(ui, mpd, LONG, DAWN)
    mpd.cmd("pause 1")


def test_play_next_from_library(stack, ui, mpd):
    queue_of(ui, mpd)
    library(stack, "Songs")
    ui.hold_row("High Noon")
    ui.tap_row("Play next")
    assert next_up(mpd) == NOON
    assert len(mpd.queue_files()) == 3


def test_play_next_in_shuffle_sets_priority(stack, ui, mpd):
    queue_of(ui, mpd)
    mpd.cmd("random 1")
    ui.wait(lambda s: s["qlen"] == 2, what="queue")
    library(stack, "Songs")
    ui.hold_row("High Noon")
    ui.tap_row("Play next")
    assert [r["file"] for r in mpd.records("playlistinfo") if r.get("Prio") == "255"] == [NOON]


def test_play_next_from_folders_and_playlist(stack, ui, mpd):
    queue_of(ui, mpd)
    ui.folder(f"{stack.music}/Alpha Band/First Light")
    ui.holdt("03 High Noon.flac")
    ui.tap_row("Play next")
    assert next_up(mpd) == NOON
    mpd.cmd(f'playlistadd Mix "{ROAD}"')
    ui.goto("playlists")
    ui.tap_row("Mix")
    ui.hold_row("Morning Road")
    ui.tap_row("Play next")
    assert next_up(mpd) == ROAD
    ui.hold_row("Morning Road")
    ui.tap_row("Add to favorites")
    ui.goto("queue")
    ui.hold_row("Morning Road")
    ui.tap_row("Remove from favorites")
    assert saved(stack, "fav") == []
