import os
import time

import pytest

from harness.util import until

pytestmark = pytest.mark.ui


def trigger_shutdown(stack, ui, cmd, timeout=5.0):
    stack.expect_exit["discsys"] = True
    mark = stack.watch.mark()
    stack.sys.cmd(cmd)
    stack.watch.wait("shutdown", since=mark)
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        st = ui.state()
        if st["shutdown"] == 1:
            return st
        time.sleep(0.01)
    raise TimeoutError("timed out waiting for shutdown overlay")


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

    for ms, label in [(0, "0000ms"), (150, "0150ms"), (400, "0400ms"), (900, "0900ms"), (1500, "1500ms")]:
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


@pytest.mark.stack(settings={"ui.theme": "opensky-dark"})
def test_opensky_shutdown_animates_and_holds_dark(stack, ui):
    shots_dir = os.environ.get("SHUTDOWN_SHOTS_DIR")
    if shots_dir:
        os.makedirs(shots_dir, exist_ok=True)

    st = trigger_shutdown(stack, ui, "poweroff")
    t0 = time.monotonic()
    assert st["splash"] == 0
    assert "Powering off…" in ui.texts("top")
    if shots_dir:
        ui.cmd("shot", os.path.join(shots_dir, "shutdown-0000ms.png"))

    for ms, label in [(500, "0500ms"), (1000, "1000ms"), (1400, "1400ms")]:
        dt = t0 + ms / 1000.0 - time.monotonic()
        if dt > 0:
            time.sleep(dt)
        if shots_dir:
            ui.cmd("shot", os.path.join(shots_dir, f"shutdown-{label}.png"))

    st = ui.state()
    assert st["shutdown"] == 1
    assert st["splash"] == 0
    assert "Powering off…" not in ui.texts("top")
    assert stack.procs["discsys"].p.wait(10) == 0


@pytest.mark.stack(settings={"ui.theme": "opensky-dark"})
def test_opensky_reboot_shows_restarting_label(stack, ui):
    shots_dir = os.environ.get("SHUTDOWN_SHOTS_DIR")
    if shots_dir:
        os.makedirs(shots_dir, exist_ok=True)

    st = trigger_shutdown(stack, ui, "reboot")
    assert st["splash"] == 0
    assert "Restarting…" in ui.texts("top")
    if shots_dir:
        ui.cmd("shot", os.path.join(shots_dir, "reboot-0000ms.png"))
    assert stack.procs["discsys"].p.wait(10) == 0


@pytest.mark.stack(settings={"ui.theme": "discfw-dark"})
def test_discfw_shutdown_keeps_original_overlay(stack, ui):
    shots_dir = os.environ.get("SHUTDOWN_SHOTS_DIR")
    if shots_dir:
        os.makedirs(shots_dir, exist_ok=True)

    st = trigger_shutdown(stack, ui, "poweroff")
    assert st["splash"] == 0
    assert "Powering off…" in ui.texts("top")
    time.sleep(1.4)
    assert "Powering off…" in ui.texts("top")
    if shots_dir:
        ui.cmd("shot", os.path.join(shots_dir, "discfw-dark-shutdown.png"))
    assert stack.procs["discsys"].p.wait(10) == 0


@pytest.mark.stack(settings={"ui.theme": "opensky-dark"}, env={"DISCUI_SPLASH": "1"})
def test_opensky_shutdown_replaces_active_boot_splash(stack, ui):
    assert ui.state()["splash"] == 1
    st = trigger_shutdown(stack, ui, "poweroff")
    assert st["splash"] == 0
    assert "Powering off…" in ui.texts("top")
    assert stack.procs["discsys"].p.wait(10) == 0
