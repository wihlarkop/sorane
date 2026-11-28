# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 diskOS contributors
"""Offline, fixture-backed installer workflow simulation.

This module deliberately imports no production adapter. Scenarios are immutable
fixtures and emit the same Reporter events consumed by the desktop and terminal
frontends. No paths, device APIs, network clients, subprocesses, or host state are
opened here.
"""

from dataclasses import dataclass

SIMULATION_BANNER = "SIMULATION ONLY - OFFLINE - NO USB - NO NETWORK - NO REAL WRITES"


@dataclass(frozen=True)
class Scenario:
    key: str
    label: str
    action: str
    outcome: str
    stop_phase: str = ""
    detail: str = ""


SCENARIOS = (
    Scenario("install-success", "Install completes", "install", "success"),
    Scenario("restore-success", "Restore completes", "restore", "success"),
    Scenario("disconnected", "No device connected", "install", "disconnected", "preflight",
             "No device was detected in this simulation."),
    Scenario("firmware-mismatch", "Firmware version mismatch", "install", "refused", "validation",
             "The fixture firmware does not match a supported device base."),
    Scenario("corrupt-firmware", "Firmware validation fails", "install", "refused", "validation",
             "The fixture firmware hash does not match the verified catalogue."),
    Scenario("missing-tool", "Required tool unavailable", "install", "refused", "preflight",
             "A required installer tool is missing from the simulated host."),
    Scenario("invalid-backup", "Saved backup is invalid", "restore", "refused", "validation",
             "The fixture backup manifest or checksum is invalid."),
    Scenario("disconnect-before-write", "Disconnect before write", "install", "disconnected", "confirmation",
             "The simulated device disconnected before any write began."),
    Scenario("unknown-write-result", "Connection lost during write", "install", "recovery-required", "writing",
             "The simulated write outcome is unknown. Keep the device connected and follow recovery guidance."),
    Scenario("cancelled", "Cancel before write", "install", "cancelled", "confirmation",
             "The simulation was cancelled before any write began."),
)
_BY_KEY = {item.key: item for item in SCENARIOS}
_PHASES = (
    ("preflight", "Check installer requirements"),
    ("validation", "Validate firmware fixture"),
    ("build", "Prepare simulated image"),
    ("backup", "Verify recovery backup"),
    ("confirmation", "Confirm operation"),
    ("writing", "Simulate device write"),
    ("verify", "Verify simulated result"),
)


def scenario(key):
    """Return a known deterministic fixture or raise ValueError."""
    try:
        return _BY_KEY[key]
    except KeyError as exc:
        raise ValueError(f"unknown dry-run scenario: {key}") from exc


def run_simulation(key, rep, *, cancel=None):
    """Emit a deterministic installer workflow using no production adapters."""
    selected = scenario(key)
    cancelled = cancel or (lambda: False)
    rep.status(SIMULATION_BANNER)
    rep.phase("Simulation scenario: " + selected.label)
    rep.log("Fixture: " + selected.key)
    completed = 0
    for phase_key, title in _PHASES:
        if selected.stop_phase == phase_key:
            rep.phase(title)
            if selected.outcome == "recovery-required":
                rep.indeterminate(True, "Possible write in progress", expect_secs=1)
                rep.indeterminate(False)
                rep.warning("Recovery required: the simulated write result is unknown.")
                rep.error(selected.detail)
                return {"ok": False, "recovery_required": True, "simulated": True,
                        "scenario": selected.key, "action": selected.action}
            if selected.outcome == "cancelled":
                rep.warning(selected.detail)
                rep.status("Simulation cancelled. No device was accessed or changed.")
                return {"ok": False, "aborted": True, "simulated": True,
                        "scenario": selected.key, "action": selected.action}
            rep.warning(selected.detail)
            rep.error("Simulated workflow stopped before the device write.")
            return {"ok": False, "simulated": True, "scenario": selected.key,
                    "action": selected.action, "outcome": selected.outcome}
        if phase_key == "writing" and cancelled():
            rep.warning("Simulation cancelled before the simulated write; nothing was written.")
            return {"ok": False, "aborted": True, "simulated": True,
                    "scenario": selected.key, "action": selected.action}
        rep.phase(title, destructive=(phase_key == "writing"))
        completed += 1
        rep.progress(completed, len(_PHASES))
        rep.log("Fixture checkpoint: " + phase_key)
    rep.ok("Simulation completed. No device was accessed or changed.")
    return {"ok": True, "simulated": True, "scenario": selected.key,
            "action": selected.action, "outcome": "success"}
