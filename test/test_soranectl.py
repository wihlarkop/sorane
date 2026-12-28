"""soranectl against the real stack: what each command prints and how it exits."""

import json
import os
import signal
import subprocess
import time

import pytest

from harness.stack import BIN
from harness.util import until

pytestmark = [pytest.mark.sys, pytest.mark.stack(discui=False)]

DONE, FAILED, UNKNOWN, PARTIAL = 0, 1, 2, 3


def ctl(stack, *args, timeout=20):
    return subprocess.run([f"{BIN}/soranectl/soranectl", *args], env=stack.env(), capture_output=True, text=True,
                          timeout=timeout)


def test_status_reports_the_running_player(stack, dsys):
    dsys.cmd("vol", "37")
    r = ctl(stack, "status", "--json")
    assert r.returncode == DONE, r.stderr
    st = json.loads(r.stdout)
    assert (st["exit_status"], st["hello_mode"]) == ("DONE", "plain")
    assert st["discsys"]["connected"] and st["discsys"]["state"]["vol"] == "37"
    assert st["sockets"]["mpd"]["reachable"] and not st["sockets"]["discui"]["reachable"]

    r = ctl(stack, "status")
    assert r.returncode == DONE and "vol=37" in r.stdout and "status: DONE (0)" in r.stdout


def test_status_and_doctor_fail_without_discsys(stack):
    gone = os.path.join(stack.run, "nothing.sock")
    r = ctl(stack, "status", "--json", "--sock", gone)
    assert r.returncode == FAILED
    st = json.loads(r.stdout)
    assert not st["discsys"]["connected"] and "connect" in st["discsys"]["error"]
    r = ctl(stack, "doctor", "--sock", gone)
    assert r.returncode == FAILED and "result: FAILED (1)" in r.stdout


def test_doctor_warns_about_the_missing_audio_daemon(stack):
    r = ctl(stack, "doctor")
    assert r.returncode == PARTIAL, r.stdout
    assert "OK mode=player mpd=1" in r.stdout
    assert any("discd" in x and "[MISSING]" in x for x in r.stdout.splitlines())


def test_caps_lists_modes_and_settings(stack):
    r = ctl(stack, "caps", "--json")
    assert r.returncode == DONE, r.stderr
    caps = json.loads(r.stdout)
    assert caps["mode"] == "player" and caps["mpd_connected"] and caps["modes"]["player"]
    assert caps["settings_schema"]["total"] > 20
    r = ctl(stack, "caps")
    assert r.returncode == DONE and "[active]" in r.stdout


def test_a_silent_discsys_is_unknown_not_failed(stack):
    pid = stack.procs["discsys"].p.pid
    os.kill(pid, signal.SIGSTOP)
    try:
        r = ctl(stack, "status", "--timeout", "500")
        assert r.returncode == UNKNOWN, r.stdout
        r = ctl(stack, "caps", "--timeout", "500")
        assert r.returncode == UNKNOWN and "UNKNOWN" in r.stderr
    finally:
        os.kill(pid, signal.SIGCONT)


@pytest.mark.parametrize("end, code", [("signal", DONE), ("discsys", UNKNOWN)])
def test_watch_streams_events(stack, dsys, end, code, tmp_path):
    log = tmp_path / "watch.log"
    with open(log, "w") as out:
        p = subprocess.Popen([f"{BIN}/soranectl/soranectl", "watch"], env=stack.env(), stdout=out,
                             stderr=subprocess.STDOUT)
    try:
        time.sleep(0.5)
        dsys.cmd("vol", "23")
        until(lambda: "!vol" in log.read_text(), "a volume event")
        if end == "signal":
            p.send_signal(signal.SIGINT)
        else:
            stack.stop_discsys()
        assert p.wait(10) == code, log.read_text()
    finally:
        if p.poll() is None:
            p.kill()


@pytest.mark.parametrize("args, code", [([], FAILED), (["help"], DONE), (["status", "-h"], DONE),
                                        (["nope"], FAILED), (["status", "--nope"], FAILED)])
def test_usage_exit_codes(stack, args, code):
    r = ctl(stack, *args)
    assert r.returncode == code and "usage: soranectl" in r.stderr
