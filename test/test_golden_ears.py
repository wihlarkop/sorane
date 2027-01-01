import re
import wave
from pathlib import Path

import pytest

from harness.ui import PLAY
from harness.util import until


pytestmark = pytest.mark.ui

PRESET = "Preamp: -4 dB\nFilter 1: ON PK Fc 1000 Hz Gain 3 dB Q 1\n"


@pytest.mark.parametrize("theme", ["opensky-light", "discfw-dark"])
def test_golden_ears_preview_and_restore(make_stack, theme):
    stack = make_stack(copy_music=True, settings={"ui.theme": theme, "eq.jack35": "my:Warm", "audio.balance": "2"},
                       files={"data/eq/Warm.txt": PRESET})
    ui, mpd = stack.ui, stack.mpd
    preview = Path(stack.run) / "eq.quiz"
    base = Path(stack.run) / "eq.dac"
    original = base.read_bytes()
    preset = Path(stack.data) / "eq" / "Warm.txt"

    ui.page("audio")
    ui.tap_row("Golden Ears")
    assert ui.find("Play a track first")
    ui.shot("golden-ears-idle")
    with wave.open(str(Path(stack.music) / "Golden Ears.wav"), "wb") as stereo:
        stereo.setparams((2, 2, 44100, 0, "NONE", "not compressed"))
        second = bytes(44100 * 4)
        for _ in range(60):
            stereo.writeframesraw(second)
    mpd.cmd('update "Golden Ears.wav"')
    mpd.wait_updated()
    mpd.cmd('add "Golden Ears.wav"')
    mpd.cmd("repeat 1")
    mpd.cmd("play 0")
    ui.wait(lambda state: state["state"] == PLAY)
    volume = stack.sys.state()["vol"]
    ui.shot("golden-ears-setup")

    ui.tapt("Start round")
    until(preview.exists, "A preview")
    until(lambda: ui.find("Listen to A and B"), "A acknowledged")
    ui.tapt("B")
    until(lambda: ui.find("Which band was boosted or cut?"), "B acknowledged")
    ui.shot("golden-ears-listening")
    for round_no in range(5):
        affected = re.search(r"ON PK Fc (\d+) Hz Gain (-?\d+) dB", preview.read_text())
        assert affected
        hz, gain = map(int, affected.groups())
        band = {125: "125 Hz", 1000: "1 kHz", 8000: "8 kHz"}[hz]
        ui.tapt(f"{'+' if gain > 0 else '-'}{band}")
        until(lambda: ui.find("Correct!") and not preview.exists(), "restored before feedback")
        if round_no < 4:
            ui.tapt("Next round")
            until(lambda: ui.find("Listen to A and B"), "next A acknowledged")
            ui.tapt("B")
            until(lambda: ui.find("Which band was boosted or cut?"), "next B acknowledged")
    ui.shot("golden-ears-feedback")
    ui.tapt("See score")
    assert ui.find("Score 5/5")
    assert "0\t0\t5\n" in (Path(stack.data) / "golden_ears.tsv").read_text()
    ui.shot("golden-ears-summary")

    ui.tapt("Play again")
    ui.tapt("Blind A/B")
    ui.tapt("Start round")
    until(preview.exists, "blind A/B preview")
    ui.back()
    until(lambda: not preview.exists(), "preview removed on Back")

    ui.tap_row("Golden Ears")
    ui.tapt("Stereo Balance")
    ui.tapt("Start round")
    until(lambda: ui.find("Listen to A and B"), "balance A acknowledged")
    ui.tapt("B")
    until(lambda: ui.find("Which way did B shift?"), "balance B acknowledged")
    assert sorted(map(int, preview.read_text().splitlines()[0].split()[-2:])) == [0, 300]
    mpd.cmd("pause 1")
    until(lambda: ui.find("Play a track first") and not preview.exists(), "preview removed on pause")
    assert base.read_bytes() == original
    assert preset.read_text() == PRESET
    assert stack.sys.get("audio.balance") == "2"
    assert stack.sys.state()["vol"] == volume
