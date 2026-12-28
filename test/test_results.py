"""Playlist export to the card, and commands that say what really happened."""

import os
import shutil
import signal
import time

import pytest

from harness.ui import PLAY

pytestmark = pytest.mark.ui

DAWN = "Alpha Band/First Light/01 Dawn.flac"
MORNING = "Alpha Band/First Light/02 Morning Road.flac"
RIGHT = "Beta Duo/Twin Peaks/02 Right.ogg"
FROST = "Délta Ünicode/Ёлка/02 Мороз.m4a"
SONGS = [DAWN, FROST, RIGHT, MORNING]
ON_COPY = pytest.mark.stack(copy_music=True)


def make(mpd, name, uris=SONGS):
    for u in uris:
        mpd.cmd(f'playlistadd "{name}" "{u}"')


def buttons(ui):
    return [t.text for t in ui.targets() if t.kind == "button"]


def button(ui, text):
    t = next(t for t in ui.targets() if t.kind == "button" and t.text == text)
    ui.tap(t.x, t.y)


def toast(ui, text, timeout=15.0):
    return ui.wait(lambda s: s["toast"] == text, timeout, f"toast {text!r}")


def card(stack, *parts):
    return os.path.join(stack.music, "Playlists", *parts)


def lines(path):
    with open(path, encoding="utf-8") as f:
        return f.read().splitlines()


def export(ui, name):
    ui.goto("playlists")
    ui.hold_row(name)
    ui.tap_row("Export to card")


def export_all(ui):
    ui.goto("playlists")
    t = next(t for t in ui.targets() if t.kind == "label" and t.y < 70)
    ui.tap(t.x, t.y)
    ui.tap_row("Export all to card")


@ON_COPY
def test_export_then_import_gives_the_same_songs(stack, ui, mpd):
    make(mpd, "Mix")
    export(ui, "Mix")
    toast(ui, 'Exported "Mix" to the card')
    out = lines(card(stack, "Mix.m3u8"))
    assert out[0] == "#EXTM3U"
    assert [x for x in out if not x.startswith("#")] == ["../" + s for s in SONGS]
    assert out[1].startswith("#EXTINF:") and out[1].endswith(" - Dawn")
    assert not os.path.exists(card(stack, "Mix.m3u8.tmp"))

    mpd.cmd('rm "Mix"')
    ui.folder(f"{stack.music}/Playlists")
    ui.tap_row("Mix.m3u8")
    ui.wait_modal("confirm")
    button(ui, "Import")
    toast(ui, 'Imported "Mix" (4 songs)')
    assert mpd.playlist("Mix") == SONGS


@ON_COPY
def test_export_asks_before_overwriting(stack, ui, mpd):
    make(mpd, "Mix")
    os.makedirs(card(stack))
    with open(card(stack, "Mix.m3u8"), "w") as f:
        f.write("mine\n")
    export(ui, "Mix")
    st = ui.wait_modal("confirm")
    assert st["modalt"] == '"Mix.m3u8" is already on the card'
    assert buttons(ui) == ["Cancel", "Overwrite"]
    button(ui, "Cancel")
    assert lines(card(stack, "Mix.m3u8")) == ["mine"]
    export(ui, "Mix")
    ui.wait_modal("confirm")
    button(ui, "Overwrite")
    toast(ui, 'Exported "Mix" to the card')
    assert lines(card(stack, "Mix.m3u8"))[0] == "#EXTM3U"


@ON_COPY
def test_export_all_keeps_names_apart(stack, ui, mpd):
    make(mpd, "mix", [DAWN])
    make(mpd, "Mix", [RIGHT])
    make(mpd, "Why?", [FROST])
    export_all(ui)
    toast(ui, "Exported 3 playlists to the card")
    files = sorted(os.listdir(card(stack)))
    assert len(files) == 3 and "Why_.m3u8" in files, files
    paths = sorted(x for n in files for x in lines(card(stack, n)) if not x.startswith("#"))
    assert paths == sorted("../" + s for s in (DAWN, RIGHT, FROST))


@ON_COPY
def test_export_all_can_skip_what_is_there(stack, ui, mpd):
    make(mpd, "Old", [DAWN])
    make(mpd, "New", [RIGHT])
    os.makedirs(card(stack))
    with open(card(stack, "Old.m3u8"), "w") as f:
        f.write("mine\n")
    export_all(ui)
    st = ui.wait_modal("confirm")
    assert st["modalt"] == "1 of 2 playlists are already on the card"
    button(ui, "Skip them")
    toast(ui, 'Exported "New" to the card')
    assert lines(card(stack, "Old.m3u8")) == ["mine"]


@ON_COPY
def test_export_says_why_it_could_not_write(stack, ui, mpd):
    make(mpd, "Mix")
    os.makedirs(card(stack))
    os.makedirs(card(stack, "Mix.m3u8.tmp", "in the way"))
    export(ui, "Mix")
    toast(ui, "Could not write to the SD card")
    assert not os.path.exists(card(stack, "Mix.m3u8"))

    shutil.rmtree(card(stack))
    with open(card(stack), "w") as f:
        f.write("not a folder")
    export(ui, "Mix")
    toast(ui, "Playlists on the card is not a folder")

    shutil.rmtree(stack.music)
    export(ui, "Mix")
    toast(ui, "No SD card")


def stall(stack):
    os.kill(stack.procs["mpd"].p.pid, signal.SIGSTOP)


def resume(stack):
    os.kill(stack.procs["mpd"].p.pid, signal.SIGCONT)


def test_stalled_load_keeps_the_ui_alive(stack, ui, mpd):
    """discsys kills a UI that does not answer for about 20 s; a playlist load may take 30 s."""
    make(mpd, "Mix")
    ui.goto("playlists")
    ui.hold_row("Mix")
    starts = stack.procs["discui"].starts
    stall(stack)
    try:
        ui.tap_row("Play")
        ui.wait(lambda s: s["toast"].startswith("Loading playlist"), 5.0, "loading notice")
        ui.shot("loading")
        end = time.monotonic() + 24
        while time.monotonic() < end:
            assert ui.state()["toast"].startswith("Loading playlist")
            time.sleep(1)
        assert stack.procs["discui"].alive() and stack.procs["discui"].starts == starts
    finally:
        resume(stack)
    ui.wait(lambda s: s["state"] == PLAY and s["nav"].endswith("nowplaying"), 15.0, "playing after the stall")
    assert mpd.queue_files() == SONGS


def test_load_without_reply_is_unknown_not_failed(stack, ui, mpd):
    make(mpd, "Mix")
    ui.goto("playlists")
    ui.hold_row("Mix")
    stall(stack)
    try:
        ui.tap_row("Play")
        toast(ui, "No reply: playlist load result unknown", 40.0)
        ui.shot("unknown")
        assert stack.procs["discui"].alive()
    finally:
        resume(stack)


def test_timeouts_and_refusals_are_reported(stack, ui, mpd):
    make(mpd, "Alpha", [DAWN])
    make(mpd, "Beta", [RIGHT])
    ui.goto("playlists")
    ui.hold_row("Alpha")
    ui.tap_row("Rename")
    n = ui.state()["toastn"]
    ui.type("Beta")
    assert ui.wait_toast(n)["toast"] == "Could not rename the playlist"

    mpd.cmd(f'add "{DAWN}"')
    ui.goto("queue")
    ui.wait(lambda s: s["list"] == 2, what="queue row")
    stall(stack)
    try:
        ui.tap_row("Dawn")
        toast(ui, "No reply: result unknown")
    finally:
        resume(stack)


def test_new_playlist_does_not_replace_one(ui, mpd):
    make(mpd, "Alpha", [DAWN])
    ui.goto("playlists")
    t = next(t for t in ui.targets() if t.kind == "label" and t.y < 70)
    ui.tap(t.x, t.y)
    ui.tap_row("New empty playlist…")
    n = ui.state()["toastn"]
    ui.type("Alpha")
    assert ui.wait_toast(n)["toast"] == "A playlist with this name exists"
    assert mpd.playlist("Alpha") == [DAWN]


@pytest.mark.stack(copy_music=True, files={"music/Mixed/01 good.mp3": "", "music/Mixed/02 bad.flac": "not audio", "music/Mixed/.mpdignore": "02 bad.flac\n"})
def test_partial_add_says_how_many(stack, ui, mpd):
    shutil.copy(os.path.join(stack.music, DAWN), os.path.join(stack.music, "Mixed", "01 good.mp3"))
    make(mpd, "Alpha", [RIGHT])
    ui.folder(f"{stack.music}")
    ui.hold_row("Mixed")
    ui.tap_row("Add to playlist…")
    ui.tap_row("Alpha")
    ui.wait(lambda s: "of 2" in s["toast"], 30.0, "partial add")
    assert ui.state()["toast"] == 'Added 1 of 2 to "Alpha" (rest not in library)'
    assert len(mpd.playlist("Alpha")) == 2
    assert "Mixed" in ui.rows().texts(), "the folder list survives the database reload"


def test_system_service_down_is_said(stack, ui):
    stack.stop_discsys()
    ui.goto("queue")
    t = next(t for t in ui.targets() if t.kind == "label" and t.y < 70)
    ui.tap(t.x, t.y)
    ui.tap_row("Group by…")
    n = ui.state()["toastn"]
    ui.tap_row("Folder")
    assert ui.wait_toast(n)["toast"] == "System service not running"
