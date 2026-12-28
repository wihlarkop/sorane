"""tools/sorane-migrate.py on synthetic diskOS data: the player must be able to read what it writes."""

import json
import os
import sqlite3
import subprocess
import sys

import pytest

from harness.stack import BIN, TOP
from harness.util import until

pytestmark = pytest.mark.ui

TOOL = os.path.join(TOP, "tools", "sorane-migrate.py")
DAWN = "Alpha Band/First Light/01 Dawn.flac"
MORNING = "Alpha Band/First Light/02 Morning Road.flac"
RIGHT = "Beta Duo/Twin Peaks/02 Right.ogg"
FROST = "Délta Ünicode/Ёлка/02 Мороз.m4a"
SD = "/tmp/sdcard/"

LOADER = r"""
#include <sorane/store.h>
#include <stdio.h>
int main(int argc, char **argv)
{
	struct sor_store_parse_stats st;
	sor_store *s = sor_store_new(NULL);

	if (argc < 2 || sor_store_load(s, argv[1], &st) || st.malformed_lines || st.unknown_records || !st.header_found)
		return 1;
	for (size_t i = 0; i < sor_store_fav_count(s); i++)
		puts(sor_store_fav_at(s, i)->uri);
	sor_store_free(s);
	return 0;
}
"""


def song_db(path):
    """The diskOS tables the tool reads (docs/RE_CATALOGUE.md on legacy/diskos)."""
    db = sqlite3.connect(path)
    db.executescript("""
        CREATE TABLE SONG (ID INTEGER PRIMARY KEY, PATH TEXT, IS_CUE INTEGER, IS_ISO INTEGER, IS_LOVE INTEGER);
        CREATE TABLE MY_LOVE (ID INTEGER PRIMARY KEY, PATH TEXT, IS_CUE INTEGER, IS_ISO INTEGER);
        CREATE TABLE PLAYLIST_INFO (ID INTEGER PRIMARY KEY AUTOINCREMENT, NAME TEXT, ADD_TIME INT8);
        CREATE TABLE CUSTOM_PLAYLIST (ID INTEGER PRIMARY KEY, PLAYLIST_ID INTEGER, PATH TEXT, IS_CUE INTEGER,
                                      IS_ISO INTEGER);
    """)
    for p, love in ((DAWN, 0), (RIGHT, 1), (FROST, 1)):
        db.execute("INSERT INTO SONG (PATH, IS_CUE, IS_ISO, IS_LOVE) VALUES (?, 0, 0, ?)", (SD + p, love))
    for p, cue in ((FROST, 0), (DAWN, 0), ("Cue Artist/image.flac", 1)):
        db.execute("INSERT INTO MY_LOVE (PATH, IS_CUE, IS_ISO) VALUES (?, ?, 0)", (SD + p, cue))
    lists = {1: ("Road/Trip", [FROST, DAWN, RIGHT, MORNING]), 2: ("Zen", [RIGHT]), 3: ("\x01hidden", [DAWN]),
             4: ("Empty", [])}
    for pid, (name, songs) in lists.items():
        db.execute("INSERT INTO PLAYLIST_INFO (ID, NAME) VALUES (?, ?)", (pid, name))
        for p in songs:
            db.execute("INSERT INTO CUSTOM_PLAYLIST (PLAYLIST_ID, PATH, IS_CUE, IS_ISO) VALUES (?, ?, 0, 0)",
                       (pid, SD + p))
    db.execute("INSERT INTO CUSTOM_PLAYLIST (PLAYLIST_ID, PATH) VALUES (-1, ?)", (SD + DAWN,))
    db.commit()
    db.close()


def migrate(*args):
    r = subprocess.run([sys.executable, "-I", TOOL, "--format", "json", *args], capture_output=True, text=True,
                       timeout=60)
    assert r.returncode == 0, r.stderr
    return json.loads(r.stdout)


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def test_self_test():
    r = subprocess.run([sys.executable, "-I", TOOL, "--self-test"], capture_output=True, text=True, timeout=60)
    assert r.returncode == 0, r.stderr


def test_diskos_database_reaches_the_player(media, make_stack, tmp_path):
    db = str(tmp_path / "song.db")
    song_db(db)
    out = tmp_path / "out"
    assert not migrate("--song-db", db, "--out", str(out))["files_written"] and not out.exists()
    report = migrate("--song-db", db, "--sd-root", media, "--out", str(out), "--apply")
    assert report["totals"]["playlists"] == 2 and report["totals"]["missing"] == 0
    assert report["cue_skipped"] == [SD + "Cue Artist/image.flac"]
    assert sorted(os.listdir(out / "playlists")) == ["Road_Trip.m3u8", "Zen.m3u8"]

    loader = tmp_path / "loader"
    (tmp_path / "loader.c").write_text(LOADER)
    subprocess.run(["cc", "-fsanitize=address,undefined", "-I", os.path.join(TOP, "src", "sorane", "include"),
                    str(tmp_path / "loader.c"), f"{BIN}/sorane/libsorane_core.a", "-o", str(loader)], check=True)
    r = subprocess.run([str(loader), str(out / "sorane.state")], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert r.stdout.splitlines() == [FROST, DAWN, RIGHT]

    card = {f"music/Playlists/{n}": read(out / "playlists" / n) for n in os.listdir(out / "playlists")}
    stack = make_stack(copy_music=True, files=card)
    until(lambda: {"Road_Trip", "Zen"} <= set(stack.mpd.playlists()), "imports from the card", 20.0)
    assert stack.mpd.playlist("Road_Trip") == [FROST, DAWN, RIGHT, MORNING]
    assert stack.mpd.playlist("Zen") == [RIGHT]


def test_relative_entries_of_a_card_playlist(media, tmp_path):
    card = tmp_path / "sd"
    for p in (DAWN, RIGHT):
        (card / p).parent.mkdir(parents=True, exist_ok=True)
        (card / p).write_bytes(b"x")
    (card / "Lists").mkdir()
    (card / "Lists" / "a.m3u").write_text(f"../{DAWN}\n../{RIGHT}\n../../outside.mp3\n")
    out = tmp_path / "out"
    report = migrate("--playlists", str(card / "Lists" / "a.m3u"), "--sd-root", str(card), "--out", str(out), "--apply")
    assert report["totals"]["verified"] == 2 and report["totals"]["traversal_rejected"] == 1
    assert read(out / "playlists" / "a.m3u8").splitlines() == ["#EXTM3U", "../" + DAWN, "../" + RIGHT]
