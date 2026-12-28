"""DSF and DFF files are in the library and folder browser and play (converted to PCM by MPD)."""

import os
import struct
import subprocess

import pytest

pytestmark = [
    pytest.mark.ui,
    pytest.mark.stack(copy_music=True),
    pytest.mark.skipif("[dsf]" not in subprocess.run(["mpd", "--version"], capture_output=True, text=True).stdout,
                       reason="MPD built without -Ddsd=true"),
]

SILENCE = bytes([0x69])
RATE = 2822400


def dsf(path, seconds=3):
    blocks = seconds * RATE // 8 // 4096
    data = SILENCE * (2 * 4096 * blocks)
    fmt = struct.pack("<4sQIIIIIIQII", b"fmt ", 52, 1, 0, 2, 2, RATE, 1, blocks * 4096 * 8, 4096, 0)
    with open(path, "wb") as f:
        f.write(struct.pack("<4sQQQ", b"DSD ", 28, 92 + len(data), 0) + fmt)
        f.write(struct.pack("<4sQ", b"data", 12 + len(data)) + data)


def dff(path, seconds=3):
    def chunk(name, body):
        return name + struct.pack(">Q", len(body)) + body + b"\0" * (len(body) & 1)

    prop = chunk(b"FS  ", struct.pack(">I", RATE)) + chunk(b"CHNL", struct.pack(">H", 2) + b"SLFTSRGT") \
        + chunk(b"CMPR", b"DSD \x0enot compressed\0")
    body = b"DSD " + chunk(b"FVER", struct.pack(">I", 0x01050000)) + chunk(b"PROP", b"SND " + prop) \
        + chunk(b"DSD ", SILENCE * (seconds * RATE // 8 * 2))
    with open(path, "wb") as f:
        f.write(chunk(b"FRM8", body))


def test_dsd_files_are_listed_and_play(stack, ui, mpd):
    d = os.path.join(stack.music, "Dsd")
    os.makedirs(d)
    dsf(f"{d}/one.dsf")
    dff(f"{d}/two.dff")
    mpd.cmd("update")
    mpd.wait_updated()
    assert [e["file"] for e in mpd.records('lsinfo "Dsd"')] == ["Dsd/one.dsf", "Dsd/two.dff"]
    ui.folder(d)
    assert ui.rows().texts() == ["one.dsf", "two.dff"]
    for name in ("one.dsf", "two.dff"):
        ui.folder(d)
        ui.tap_row(name)
        mpd.wait(lambda s: s["state"] == "play" and s.get("audio", "").startswith("dsd64:"), what=name)
        assert mpd.current()["file"] == f"Dsd/{name}"
