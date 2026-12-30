"""Fault-injection and protocol safety tests for Sorane Next / discfw.

Uses the real host test harness (test/harness/stack.py) with discui=False.
Only registered markers from test/pytest.ini are used (strict-markers is on).

Slow watchdog-window tests (~25 s) are gated by SORANE_SLOW_TESTS=1.
"""

import os
import signal
import time

import pytest

from harness.clients import Mpd, MpdError
from harness.proto import LineClient
from harness.util import until

SYS = {"discui": False}
pytestmark = [pytest.mark.sys, pytest.mark.stack(**SYS)]

ALBUM = "Alpha Band/First Light"
LONG_TRACK = "Long/Long Song.flac"
SLOW_TESTS = os.environ.get("SORANE_SLOW_TESTS") == "1"


def play_album(mpd, track=ALBUM):
    mpd.cmd("clear")
    mpd.cmd(f'add "{track}"')
    mpd.cmd("play 0")
    return mpd.wait(lambda s: s["state"] == "play", what="playing")


def restart_mpd_proc(stack):
    """Restart the stack's MPD process in place after an intentional kill."""
    p = stack.procs["mpd"]
    p.start()
    with open(os.path.join(stack.run, "mpd.pid"), "w") as f:
        f.write(f"{p.p.pid}\n")
    stack.mpd.close()
    stack.mpd = Mpd(os.path.join(stack.run, "mpd.sock"))
    stack.mpd.connect(wait=20)
    return stack.mpd


def test_plain_hello_never_triggers_ui_watchdog(stack):
    """A plain 'hello' client must receive !state and never receive !ping."""
    c = LineClient(os.path.join(stack.run, "discsys.sock"), timeout=2.0)
    c.connect(wait=10.0)
    try:
        c.sock.sendall(b"hello\n")
        ok_line = c.readline(timeout=3.0)
        assert ok_line == "ok", f"expected ok, got {ok_line!r}"
        state_line = c.readline(timeout=3.0)
        assert state_line.startswith("!state"), f"expected !state, got {state_line!r}"

        # Wait past one full PING_S=5 interval from src/discsys/main.c.
        deadline = time.monotonic() + 6.5
        seen = []
        while time.monotonic() < deadline:
            try:
                line = c.readline(timeout=0.5)
            except TimeoutError:
                continue
            seen.append(line)
        assert not any(line.startswith("!ping") for line in seen), f"plain hello received !ping: {seen}"
        assert stack.procs["discsys"].alive()
    finally:
        c.close()


def test_discsys_restart_recovery_and_state_continuity(stack, dsys, mpd):
    """discsys restart preserves settings, restores volume, and keeps MPD playing."""
    dsys.set("bt.abs_volume", "0")
    dsys.set("audio.vol_step", "5")
    dsys.set("play.order", "single")
    dsys.cmd("vol", "42")
    mpd.wait(lambda s: s.get("volume") == "42", what="MPD volume 42")

    play_album(mpd, LONG_TRACK)
    elapsed_before = float(mpd.status().get("elapsed", 0))

    stack.stop_discsys()
    # Perturb MPD volume while discsys is down to verify restoration on reconnect.
    mpd.cmd("setvol 77")
    mpd.wait(lambda s: s.get("volume") == "77", what="MPD volume 77")
    assert mpd.status()["state"] == "play", "MPD playback should survive discsys downtime"

    stack.start_discsys()
    assert stack.sys.get("audio.vol_step") == "5"
    assert stack.sys.get("play.order") == "single"
    assert stack.sys.state()["vol"] == "42"
    mpd.wait(lambda s: s.get("volume") == "42", what="MPD volume restored to 42")

    st = mpd.status()
    assert st["state"] == "play"
    assert float(st.get("elapsed", 0)) >= elapsed_before


def test_mpd_sigstop_short_stall_timeout_contract(stack, dsys, mpd):
    """Short MPD SIGSTOP causes client timeout (UNKNOWN contract) and recovers on SIGCONT."""
    play_album(mpd, LONG_TRACK)
    mpd_pid = stack.procs["mpd"].p.pid
    probe = Mpd(os.path.join(stack.run, "mpd.sock"), timeout=0.6)
    probe.connect(wait=5.0)

    try:
        os.kill(mpd_pid, signal.SIGSTOP)
        t0 = time.monotonic()
        with pytest.raises((TimeoutError, OSError)):
            probe.status()
        dt = time.monotonic() - t0
        assert dt >= 0.5, f"timeout fired too early: {dt:.3f}s"
        # discsys must remain alive while MPD is paused by SIGSTOP.
        assert stack.procs["discsys"].alive()
    finally:
        probe.close()
        os.kill(mpd_pid, signal.SIGCONT)

    # Confirm recovery after SIGCONT.
    st = mpd.wait(lambda s: s.get("state") == "play", timeout=10.0, what="MPD resumed after SIGCONT")
    assert st["state"] == "play"
    assert dsys.state()["mpd"] == "1"


@pytest.mark.skipif(not SLOW_TESTS, reason="set SORANE_SLOW_TESTS=1 to run 25 s watchdog-window SIGSTOP test")
def test_mpd_sigstop_watchdog_window_slow(stack, dsys, mpd):
    """Hold MPD in SIGSTOP for 25 s (past the ~20 s PING_S=5 / UI_MISSES=3 window).

    Documents behavior from Report C section 3.3 without attaching a UI client.
    """
    play_album(mpd, LONG_TRACK)
    mpd_pid = stack.procs["mpd"].p.pid
    stall_s = 25.0

    try:
        os.kill(mpd_pid, signal.SIGSTOP)
        time.sleep(stall_s)
        assert stack.procs["discsys"].alive(), "discsys exited during MPD SIGSTOP stall"
    finally:
        os.kill(mpd_pid, signal.SIGCONT)

    mpd.wait(lambda s: s.get("state") in ("play", "pause", "stop"), timeout=15.0, what="MPD alive after 25 s stall")
    until(lambda: stack.sys.state().get("mpd") == "1", what="discsys reports mpd=1", timeout=15.0)


def test_mpd_kill_during_playback_and_reconnect(stack, dsys, mpd):
    """SIGKILLing MPD during playback is tolerated by discsys, which reconnects cleanly."""
    play_album(mpd, LONG_TRACK)
    killed_pid = stack.procs["mpd"].p.pid

    # Mark exit expected BEFORE killing so Stack._supervise() does not fail teardown.
    stack.expect_exit["mpd"] = True
    os.kill(killed_pid, signal.SIGKILL)
    stack.procs["mpd"].p.wait(timeout=10.0)

    assert stack.procs["discsys"].alive(), "discsys died when MPD was killed"
    until(lambda: dsys.state().get("mpd") == "0", what="discsys observes mpd=0", timeout=10.0)

    # Restart MPD; clear expect_exit only after the new live Popen replaces the killed one.
    new_mpd = restart_mpd_proc(stack)
    stack.expect_exit.pop("mpd", None)

    until(lambda: stack.sys.state().get("mpd") == "1", what="discsys reconnects to MPD", timeout=15.0)
    play_album(new_mpd, ALBUM)
    assert new_mpd.status()["state"] == "play"


def test_large_queue_partial_failure_contract(mpd):
    """Observe MPD command-list partial failure (ACK stops list; prior items stay applied)
    and verify adding a larger valid batch reports the exact resulting queue length.
    """
    mpd.cmd("clear")
    first_valid = "Alpha Band/First Light/01 Dawn.flac"
    missing_uri = "DoesNotExist/Missing/00 Nope.flac"
    trailing_valid = "Alpha Band/First Light/02 Morning Road.flac"

    with pytest.raises(MpdError):
        mpd.pairs(
            "command_list_begin\n"
            f'add "{first_valid}"\n'
            f'add "{missing_uri}"\n'
            f'add "{trailing_valid}"\n'
            "command_list_end"
        )

    # MPD command lists are NOT atomic transactions: the valid add before the ACK stayed applied.
    files = mpd.queue_files()
    assert files == [first_valid], f"expected partial queue {[first_valid]!r}, got {files!r}"

    # Larger valid batch: add 100 entries and verify exact queue length.
    mpd.cmd("clear")
    batch = [f'add "{first_valid}"' for _ in range(100)]
    mpd.pairs("command_list_begin\n" + "\n".join(batch) + "\ncommand_list_end")
    assert int(mpd.status().get("playlistlength", "0")) == 100
