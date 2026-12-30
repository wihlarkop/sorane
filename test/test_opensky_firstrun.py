import os

import pytest

pytestmark = pytest.mark.ui


def maybe_shot(ui, name):
    shots_dir = os.environ.get("FIRSTRUN_SHOTS_DIR")
    if shots_dir:
        os.makedirs(shots_dir, exist_ok=True)
        ui.cmd("shot", os.path.join(shots_dir, name))


def test_host_boot_skips_firstrun_by_default(ui):
    st = ui.state()
    assert st["firstrun"] == 0
    assert st["nav"] == "home"


@pytest.mark.stack(settings={"ui.theme": "discfw-dark"}, env={"DISCUI_FIRSTRUN": "1"})
def test_firstrun_never_runs_on_discfw_dark(stack, ui):
    assert ui.state()["firstrun"] == 0
    ui.cmd("firstrun")
    assert ui.state()["firstrun"] == 0
    assert not os.path.exists(os.path.join(stack.data, "ui.welcomed"))


@pytest.mark.stack(settings={"ui.theme": "opensky-dark"}, env={"DISCUI_FIRSTRUN": "1"})
def test_firstrun_steps_swipe_complete_and_persist(stack, ui):
    marker = os.path.join(stack.data, "ui.welcomed")
    assert ui.state()["firstrun"] == 1
    assert not os.path.exists(marker)

    texts = ui.texts("top")
    assert "Welcome to Sorane" in texts
    assert "Custom Open Sky UI for Snowsky Disc" in texts
    assert "Next" in texts
    assert "Skip" in texts
    maybe_shot(ui, "firstrun-step1.png")

    ui.tapt("Next")
    assert ui.state()["firstrun"] == 1
    texts = ui.texts("top")
    assert "Quick gestures" in texts
    assert "Swipe down: quick controls" in texts
    assert "Swipe up on lock to unlock" in texts
    assert "Tap Library > Songs to play" in texts
    assert "Get started" in texts
    maybe_shot(ui, "firstrun-step2.png")

    # Swipe right returns to Step 1, swipe left goes back to Step 2.
    ui.swipe(80, 180, 280, 180)
    assert "Welcome to Sorane" in ui.texts("top")
    ui.swipe(280, 180, 80, 180)
    assert "Quick gestures" in ui.texts("top")

    ui.tapt("Get started")
    assert ui.state()["firstrun"] == 0
    assert ui.state()["nav"] == "home"
    assert os.path.exists(marker)
    maybe_shot(ui, "firstrun-done-home.png")

    stack.restart_discui()
    assert stack.ui.state()["firstrun"] == 0
    assert stack.ui.state()["nav"] == "home"


@pytest.mark.stack(settings={"ui.theme": "opensky-dark"}, env={"DISCUI_FIRSTRUN": "1"})
def test_firstrun_back_dismisses_and_writes_marker(stack, ui):
    marker = os.path.join(stack.data, "ui.welcomed")
    assert ui.state()["firstrun"] == 1
    assert not os.path.exists(marker)

    ui.back()
    assert ui.state()["firstrun"] == 0
    assert ui.state()["nav"] == "home"
    assert os.path.exists(marker)

    stack.restart_discui()
    assert stack.ui.state()["firstrun"] == 0


@pytest.mark.stack(settings={"ui.theme": "opensky-dark"}, env={"DISCUI_FIRSTRUN": "1"})
def test_firstrun_skip_button_dismisses_and_writes_marker(stack, ui):
    marker = os.path.join(stack.data, "ui.welcomed")
    assert ui.state()["firstrun"] == 1

    ui.tapt("Skip")
    assert ui.state()["firstrun"] == 0
    assert ui.state()["nav"] == "home"
    assert os.path.exists(marker)


@pytest.mark.stack(settings={"ui.theme": "opensky-dark"}, env={"DISCUI_SPLASH": "1", "DISCUI_FIRSTRUN": "1"})
def test_firstrun_waits_beneath_boot_splash(ui):
    st = ui.state()
    assert st["splash"] == 1
    assert st["firstrun"] == 1

    ui.tap(180, 180)
    st = ui.state()
    assert st["splash"] == 0
    assert st["firstrun"] == 1
    assert "Welcome to Sorane" in ui.texts("top")
