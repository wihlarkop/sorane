import os
import time

import pytest

from harness.util import until

pytestmark = pytest.mark.ui


def test_host_boot_skips_splash_by_default(ui):
    st = ui.state()
    assert st["splash"] == 0
    assert st["nav"] == "home"


@pytest.mark.stack(settings={"ui.theme": "discfw-dark"}, env={"DISCUI_SPLASH": "1"})
def test_splash_never_runs_on_discfw_theme(ui):
    assert ui.state()["splash"] == 0


@pytest.mark.stack(settings={"ui.theme": "opensky-dark"}, env={"DISCUI_SPLASH": "1"})
def test_splash_boot_tap_skips_and_runs_once_per_boot(stack, ui):
    assert ui.state()["splash"] == 1
    ui.tap(180, 180)
    assert ui.state()["splash"] == 0
    assert ui.state()["nav"] == "home"

    stack.restart_discui()
    assert stack.ui.state()["splash"] == 0


@pytest.mark.stack(settings={"ui.theme": "opensky-dark"})
def test_splash_animates_and_auto_dismisses(ui):
    shots_dir = os.environ.get("SPLASH_SHOTS_DIR")
    if shots_dir:
        os.makedirs(shots_dir, exist_ok=True)

    t0 = time.monotonic()
    ui.cmd("splash")
    assert ui.state()["splash"] == 1

    for ms, label in [(400, "0400ms"), (900, "0900ms"), (1500, "1500ms")]:
        dt = t0 + ms / 1000.0 - time.monotonic()
        if dt > 0:
            time.sleep(dt)
        assert ui.state()["splash"] == 1
        if shots_dir:
            ui.cmd("shot", os.path.join(shots_dir, f"splash-{label}.png"))

    dt = t0 + 2.4 - time.monotonic()
    if dt > 0:
        time.sleep(dt)
    until(lambda: ui.state()["splash"] == 0, what="splash auto-dismissed", timeout=3.0)
    assert ui.state()["nav"] == "home"
    if shots_dir:
        ui.cmd("shot", os.path.join(shots_dir, "splash-2400ms.png"))
