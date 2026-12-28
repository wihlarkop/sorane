"""DTS-CD audio in PCM WAV (full-scale noise when played) is skipped before it is heard."""

import os
import struct
import time
import wave

import pytest

from harness.media import tone
from harness.util import until

pytestmark = [pytest.mark.ui, pytest.mark.stack(copy_music=True)]

FRAME = 2048


def dts14_frame():
    """One DTS core frame header as 14-bit little-endian words (44.1 kHz, FSIZE 1791)."""
    nblks, fsize, amode, sfreq = 15, 1791, 9, 8
    raw = bytes([0x7F, 0xFE, 0x80, 0x01,
                 0x80 | 31 << 2 | nblks >> 6 & 1,
                 (nblks & 0x3F) << 2 | fsize >> 12 & 3,
                 fsize >> 4 & 0xFF,
                 (fsize & 0x0F) << 4 | amode >> 2 & 0x0F,
                 (amode & 3) << 6 | sfreq << 2])
    bits = int.from_bytes(raw, "big") >> 2
    words = [bits >> s & 0x3FFF for s in (56, 42, 28, 14, 0)]
    return struct.pack("<5H", *[w | 0xC000 if w & 0x2000 else w for w in words]).ljust(FRAME, b"\0")


def dts_wav(path, seconds=5, silence=0):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(44100)
        w.writeframes(bytes(silence) + dts14_frame() * (seconds * 176400 // FRAME))


@pytest.fixture
def lib(stack, mpd):
    d = os.path.join(stack.music, "Wav")
    dts_wav(f"{d}/dts.wav")
    dts_wav(f"{d}/late.wav", silence=1 << 20)
    tone(f"{d}/plain.wav", seconds=20)
    tone(f"{d}/short.wav", seconds=3)
    with wave.open(f"{d}/quiet.wav", "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(44100)
        w.writeframes(bytes(6 * 176400))
    with open(f"{d}/image.cue", "w") as f:
        f.write('FILE "dts.wav" WAVE\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n'
                '  TRACK 02 AUDIO\n    INDEX 01 00:02:00\n')
    mpd.cmd("update")
    mpd.wait_updated()
    return d


def queue(mpd, *names):
    for n in names:
        mpd.cmd(f'add "Wav/{n}"')


def files(mpd):
    return [f.removeprefix("Wav/") for f in mpd.queue_files()]


def playing(mpd, name):
    return mpd.wait(lambda s: s["state"] == "play" and mpd.current()["file"] == f"Wav/{name}", what=f"playing {name}")


def skipped(ui):
    return ui.wait(lambda s: s["toast"].startswith("Skipped DTS-CD"), what="DTS toast")


def tap_queue(ui, title):
    ui.goto("queue")
    ui.tap_row(title)


@pytest.mark.parametrize("name", ["dts.wav", "late.wav"])
def test_tapping_a_dts_wav_never_plays_it(stack, ui, mpd, lib, name):
    # first in the queue but not next to the current song, so it is not scanned in advance
    queue(mpd, "plain.wav", "quiet.wav", "short.wav", name)
    tap_queue(ui, name)
    skipped(ui)
    until(lambda: files(mpd) == ["plain.wav", "quiet.wav", "short.wav"], "DTS removed")
    assert mpd.status()["state"] != "play" or mpd.current()["file"] != f"Wav/{name}"


@pytest.mark.parametrize("name", ["plain.wav", "quiet.wav"])
def test_normal_wav_plays_at_once(stack, ui, mpd, lib, name):
    queue(mpd, "short.wav", "plain.wav", "quiet.wav")
    ui.goto("queue")
    start = time.monotonic()
    ui.tap_row(name)
    playing(mpd, name)
    assert time.monotonic() - start < 2
    assert files(mpd) == ["short.wav", "plain.wav", "quiet.wav"]
    assert ui.state()["toast"] == ""


def test_upcoming_dts_is_removed_before_the_queue_reaches_it(stack, ui, mpd, lib):
    queue(mpd, "short.wav", "dts.wav", "plain.wav")
    tap_queue(ui, "short.wav")
    skipped(ui)
    ui.shot("skipped")
    until(lambda: files(mpd) == ["short.wav", "plain.wav"], "DTS removed")
    assert mpd.current()["file"] == "Wav/short.wav"
    playing(mpd, "plain.wav")


def test_dts_reached_from_another_client_is_skipped(stack, ui, mpd, lib):
    queue(mpd, "plain.wav", "quiet.wav", "short.wav", "dts.wav", "late.wav")
    mpd.cmd("play 3")
    until(lambda: "dts.wav" not in files(mpd) and "late.wav" not in files(mpd), "DTS removed")
    skipped(ui)


def test_folder_of_only_dts_plays_nothing(stack, ui, mpd, lib):
    d = os.path.join(stack.music, "Noise")
    dts_wav(f"{d}/a.wav")
    dts_wav(f"{d}/b.wav")
    mpd.cmd("update")
    mpd.wait_updated()
    ui.folder(d)
    ui.tap_row("a.wav")
    skipped(ui)
    until(lambda: not mpd.queue_files(), "queue empty")
    assert mpd.status()["state"] == "stop"


def test_cue_track_of_a_dts_wav_is_skipped(stack, ui, mpd, lib):
    queue(mpd, "plain.wav")
    mpd.cmd('load "Wav/image.cue"')
    assert len(mpd.queue_files()) == 3
    tap_queue(ui, "plain.wav")
    skipped(ui)
    until(lambda: files(mpd) == ["plain.wav"], "DTS cue tracks removed")
