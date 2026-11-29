# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 diskOS contributors
"""Keyboard-only terminal wizard for Sorane Installer.

The terminal frontend submits work to the shared installer services. Simulation
uses deterministic fixtures and never inspects production state or hardware.
"""

from __future__ import annotations

import asyncio
import queue
import threading
import traceback

from rich.text import Text
from textual.app import App, ComposeResult
from textual.containers import Container, Vertical
from textual.screen import ModalScreen
from textual.theme import Theme
from textual.widgets import Footer, Header, Input, Label, OptionList, RichLog, Static

from diskos_installer import flasher, readiness, service, state
from diskos_installer.application.simulation import SCENARIOS, SIMULATION_BANNER, run_simulation
from diskos_installer.reporter import QueueReporter

THEME_DARK = Theme(name="sorane-dark", primary="#a9d66a", secondary="#8ca688", accent="#e9bd68",
                   foreground="#e5ece6", background="#111714", surface="#1b231e", panel="#202a23",
                   success="#a9d66a", warning="#e9bd68", error="#ed8d82", dark=True)
THEME_LIGHT = Theme(name="sorane-light", primary="#557a3b", secondary="#53745c", accent="#9a6a12",
                    foreground="#222a24", background="#f3f5ef", surface="#ffffff", panel="#e8ede5",
                    success="#477331", warning="#8b5c0c", error="#a13932", dark=False)


class ConfirmScreen(ModalScreen[bool]):
    """The engine's destructive confirmation, presented as a keyboard list."""

    BINDINGS = [("escape", "cancel", "Back")]

    def __init__(self, summary: dict):
        super().__init__()
        self.summary = summary

    def compose(self) -> ComposeResult:
        keys = ("action", "variant", "image", "ota", "duration", "consequence", "requires")
        summary = "\n\n".join(f"{key.replace('_', ' ').title()}: {self.summary[key]}"
                              for key in keys if self.summary.get(key))
        yield Container(Label("Review before proceeding", id="confirm-title"),
                        Static(summary, id="confirm-copy"),
                        OptionList("Go back", "I understand — continue", id="confirm-actions"),
                        id="confirm-card")

    def on_option_list_option_selected(self, event: OptionList.OptionSelected) -> None:
        self.dismiss(event.option_index == 1)

    def action_cancel(self) -> None:
        self.dismiss(False)


class SoraneInstallerTUI(App[None]):
    """A compact, mouse-disabled wizard shared with the desktop services."""

    TITLE = "Sorane Installer"
    SUB_TITLE = "Powered by diskOS"
    ENABLE_COMMAND_PALETTE = False
    BINDINGS = [
        ("escape", "back", "Back"), ("q", "request_quit", "Quit"),
        ("ctrl+q", "request_quit", "Quit"), ("ctrl+c", "request_quit", "Quit"),
        ("ctrl+l", "toggle_logs", "Details"),
    ]
    CSS = """
    Screen { background: $background; color: $foreground; }
    Header { height: 1; background: $background; }
    Footer { height: 1; }
    #shell { width: 100%; height: 1fr; padding: 0 1; }
    #mode-banner { height: 2; padding: 0 1; content-align: left middle; text-style: bold; }
    #mode-banner.simulation { color: $warning; background: $panel; }
    #mode-banner.real { color: $primary; background: $panel; }
    #step { height: 1; color: $text-muted; padding: 0 1; }
    #content { height: 1fr; padding: 0 1; }
    .title { color: $primary; text-style: bold; margin: 0 0 1 0; }
    .copy { height: auto; max-height: 5; margin: 0 0 1 0; }
    .muted { color: $text-muted; }
    .warning { color: $warning; }
    .error { color: $error; }
    .good { color: $success; }
    Input { margin: 0 0 1 0; }
    OptionList { height: 1fr; min-height: 3; border: none; background: $background; padding: 0; }
    OptionList > .option-list--option { padding: 0 1; }
    #event-log { height: 8; border: round $secondary; margin: 0 1 1 1; }
    #event-log.closed { display: none; }
    #confirm-card { width: 90%; max-width: 80; height: auto; max-height: 90%; padding: 1; border: round $warning; background: $surface; }
    #confirm-title { color: $warning; text-style: bold; margin-bottom: 1; }
    #confirm-copy { height: auto; max-height: 1fr; margin-bottom: 1; }
    #confirm-actions { height: 4; }
    """

    def __init__(self, run_lock=None, initial_page="overview"):
        super().__init__()
        self.run_lock = run_lock
        self._simulation_only = initial_page == "dry-run"
        self._events: queue.Queue = queue.Queue()
        self._reporter = QueueReporter(self._events)
        self._operation_running = False
        self._real_workflow_active = False
        from diskos_installer.gui_theme import system_mode
        self._system_dark = system_mode() == "dark"
        self._current_page = initial_page
        self._readiness = None
        self._theme_choice = "Follow System"
        self._action = "install"
        self._logs_open = False
        self._scenario_key = SCENARIOS[0].key
        self._result_copy = "The shared installer service reports the result."
        self._has_outcome = False
        self._render_lock = asyncio.Lock()

    async def on_mount(self) -> None:
        self.register_theme(THEME_DARK)
        self.register_theme(THEME_LIGHT)
        self.theme = "sorane-dark" if self._theme_choice == "Dark" else (
            "sorane-dark" if self._system_dark else "sorane-light")
        self.set_interval(0.08, self._drain_events)
        await self._show_page(self._current_page)

    def compose(self) -> ComposeResult:
        yield Header(show_clock=False)
        with Vertical(id="shell"):
            banner = SIMULATION_BANNER if self._simulation_only else "REAL DEVICE · Not checked yet"
            yield Static(banner, id="mode-banner", classes="simulation" if self._simulation_only else "real")
            yield Static("", id="step")
            yield Vertical(id="content")
            yield RichLog(id="event-log", wrap=True, highlight=True, markup=False, classes="closed")
        yield Footer()

    async def _render(self, title: str, copy: str, options: list[str], *, inputs: tuple[str, ...] = ()) -> None:
        async with self._render_lock:
            content = self.query_one("#content", Vertical)
            await content.remove_children()
            await content.mount(Label(title, classes="title"), Static(copy, classes="copy", id="page-copy"))
            for index, placeholder in enumerate(inputs):
                await content.mount(Input(placeholder=placeholder, id=f"field-{index}"))
            await content.mount(OptionList(*options, id="choices"))
            self.query_one("#choices", OptionList).focus()

    async def _show_page(self, page: str) -> None:
        if self._simulation_only and page not in ("dry-run", "settings", "progress", "result"):
            return
        self._current_page = page
        step = self.query_one("#step", Static)
        if page == "overview":
            if self._readiness is None:
                step.update("Welcome · 1/2 · ↑↓ choose · Enter select · Esc back")
                await self._render("Connect your Disc", "We’ll check that your computer can see the Disc before showing the safe next steps. Turn it off, then connect it by USB in recovery mode.",
                                   ["Show connection steps", "Settings", "Quit"])
            else:
                count = self._readiness.get("count", 0)
                state_text = "No Disc found yet" if count == 0 else "Disc detected" if count == 1 else f"{count} devices detected"
                step.update("Overview · 2/2 · ↑↓ choose · Enter select · Esc back")
                await self._render("Device Overview", f"{state_text}. Installed firmware details are not reported by this recovery-mode check. Choose what you want to do next.",
                                   ["Install Sorane", "Update Sorane", "Restore stock firmware", "Check connection again", "Diagnostics", "Settings"])
        elif page == "connection":
            step.update("Connection · 1/2 · ↑↓ choose · Enter select · Esc back")
            await self._render("Put the Disc in recovery mode", "1. Turn the Disc off.\n2. Hold Volume Down.\n3. While holding it, connect the USB cable to this computer.\n\nWe will only check whether the recovery device is visible. Nothing will be written.",
                               ["Check connection", "Back", "Quit"])
        elif page == "install":
            step.update("Firmware · Tab fields · Enter continue · Esc back")
            await self._render("Choose the official firmware file", "Select a firmware ZIP you already downloaded from FiiO. Sorane verifies its contents and compatibility before any write. You can leave the advanced system image empty.",
                               ["Continue to preflight", "Back", "Quit"],
                               inputs=("Path to official firmware ZIP", "Advanced: optional stock rootfs.squashfs"))
        elif page == "restore":
            have_backup = False if self._simulation_only else state.have_stock_image()
            backup_text = "A saved stock backup is available." if have_backup else "No saved stock backup was found. You can choose an official FiiO firmware ZIP instead."
            step.update("Restore · Tab fields · Enter continue · Esc back")
            await self._render("Restore the Disc", backup_text + " The engine checks the backup and firmware before it can write.",
                               ["Continue to preflight", "Back", "Quit"], inputs=("Optional official firmware ZIP",))
        elif page == "diagnostics":
            step.update("Help · ↑↓ choose · Enter select · Esc back")
            count = self._readiness.get("count") if self._readiness else None
            detail = "No readiness check has run." if count is None else ("No recovery device was detected." if count == 0 else f"Detected device count: {count}.")
            await self._render("Connection help", detail + " A failed check does not write to the Disc. Check the cable, recovery mode, and supported USB driver, then try again.",
                               ["Check connection", "Back", "Quit"])
        elif page == "dry-run":
            step.update("Offline simulation · ↑↓ choose · Enter select · Esc back")
            choices = [f"{item.label} · {item.key}" for item in SCENARIOS]
            await self._render("Dry Run", SIMULATION_BANNER + "\nChoose a deterministic fixture. No USB, network, elevation, production state or real writes are used.",
                               choices + ["Back", "Quit"])
        elif page == "settings":
            step.update("Settings · ↑↓ choose · Enter select · Esc back")
            await self._render("Appearance", f"Current theme: {self._theme_choice}. Select a theme.",
                               ["Light", "Dark", "Follow System", "Back", "Quit"])
        elif page in ("progress", "result"):
            step.update("Installation · in progress" if page == "progress" else "Installation · result")
            copy = ("The shared installer service reports every step. Keep the Disc connected during a real write.\nPress Ctrl+L to expand or hide detailed logs."
                    if page == "progress" else self._result_copy + "\nPress Ctrl+L to review detailed steps.")
            await self._render("Working…" if page == "progress" else "Result", copy,
                               ["Show detailed logs", "Quit"])

    async def on_option_list_option_selected(self, event: OptionList.OptionSelected) -> None:
        if event.option_list.id == "confirm-actions":
            return
        choice = str(event.option.prompt)
        if choice == "Quit":
            self.action_request_quit(); return
        if choice == "Back":
            await self.action_back(); return
        if choice == "Settings":
            await self._show_page("settings"); return
        if choice == "Diagnostics":
            await self._show_page("diagnostics"); return
        if choice == "Show connection steps":
            await self._show_page("connection"); return
        if choice == "Check connection" or choice == "Check connection again":
            self._run_readiness(); return
        if choice == "Install Sorane" or choice == "Update Sorane":
            self._action = "install" if choice.startswith("Install") else "update"
            await self._show_page("install"); return
        if choice == "Restore stock firmware":
            self._action = "restore"; await self._show_page("restore"); return
        if choice == "Continue to preflight":
            if self._current_page == "install": self._start_install()
            else: self._start_restore()
            return
        if choice == "Show detailed logs":
            self.action_toggle_logs(); return
        if self._current_page == "dry-run":
            if choice in ("Back", "Quit"): return
            selected = next((item for item in SCENARIOS if item.key in choice), None)
            if selected:
                self._scenario_key = selected.key
                self._start_simulation()
            return
        if self._current_page == "settings":
            if choice in ("Light", "Dark", "Follow System"):
                self._theme_choice = choice
                self.theme = "sorane-dark" if choice == "Dark" or (choice == "Follow System" and self._system_dark) else "sorane-light"
                await self._show_page("settings")

    async def on_input_submitted(self, event: Input.Submitted) -> None:
        if self._current_page == "install": self._start_install()
        elif self._current_page == "restore": self._start_restore()

    def _field_value(self, index: int) -> str:
        fields = list(self.query("Input"))
        return fields[index].value.strip() if index < len(fields) else ""

    async def action_back(self) -> None:
        if self._logs_open:
            self.action_toggle_logs()
            choices = self.query("#choices")
            if choices: choices.first().focus()
            return
        if self._operation_running:
            return
        if self._current_page == "connection": await self._show_page("overview")
        elif self._current_page in ("install", "restore"): await self._show_page("overview")
        elif self._current_page in ("settings", "diagnostics"): await self._show_page("overview")
        elif self._current_page == "dry-run": self.exit()
        elif self._current_page == "result":
            if self._simulation_only:
                await self._show_page("dry-run")
            elif "Recovery required" not in self._result_copy:
                await self._show_page("overview")

    def action_toggle_logs(self) -> None:
        self._logs_open = not self._logs_open
        self.query_one("#event-log", RichLog).set_class(not self._logs_open, "closed")
        if self._logs_open: self.query_one("#event-log", RichLog).focus()
        else:
            choices = self.query("#choices")
            if choices: choices.first().focus()

    def action_request_quit(self) -> None:
        if self._real_workflow_active:
            self._reporter.warning("A real installer workflow is active. Keep this terminal open until the service reports a safe result.")
            return
        self.exit()

    def _start_simulation(self) -> None:
        if self._operation_running: return
        self._has_outcome = False
        self._operation_running = True
        self._reporter.status(SIMULATION_BANNER)
        self._run_worker(lambda: run_simulation(self._scenario_key, self._reporter), label="simulation")

    def _start_install(self) -> None:
        if self._simulation_only or self._operation_running: return
        self._has_outcome = False
        firmware, stock = self._field_value(0) or None, self._field_value(1) or None
        if not firmware and not stock:
            self._reporter.error("Choose an official firmware ZIP or stock rootfs file before continuing."); return
        if not flasher.flash_eligible():
            self._reporter.error(f"[E101] unsupported host {flasher.platform_probe.host_tag()} - {flasher.platform_probe.host_status()}"); return
        params = {"firmware": firmware, "stock": stock, "variant": "public", "ui_binary": None}
        self._operation_running = self._real_workflow_active = True
        self._run_worker(lambda: service.do_install(params, self._reporter, self._confirm_from_worker), label="install")

    def _start_restore(self) -> None:
        if self._simulation_only or self._operation_running: return
        self._has_outcome = False
        firmware = self._field_value(0) or None
        if not flasher.flash_eligible():
            self._reporter.error(f"[E101] unsupported host {flasher.platform_probe.host_tag()} - {flasher.platform_probe.host_status()}"); return
        self._operation_running = self._real_workflow_active = True
        self._run_worker(lambda: service.do_restore({"firmware": firmware}, self._reporter, self._confirm_from_worker), label="restore")

    def _confirm_from_worker(self, summary: dict) -> bool:
        ready = threading.Event(); answer = {"value": False}
        self.call_from_thread(lambda: self.push_screen(ConfirmScreen(summary),
            lambda value: (answer.update(value=bool(value)), ready.set())))
        ready.wait()
        return answer["value"]

    def _run_worker(self, callback, *, label: str) -> None:
        def run() -> None:
            try:
                if self.run_lock is not None or label == "simulation": outcome = callback()
                else:
                    from diskos_installer.__main__ import _Lock
                    with _Lock(): outcome = callback()
                self._events.put(("outcome", {"label": label, "result": outcome}))
            except Exception as exc:
                self._reporter.error(str(exc)); self._reporter.log(traceback.format_exc())
            finally: self._events.put(("finished", {"label": label}))
        threading.Thread(target=run, name=f"sorane-tui-{label}", daemon=True).start()
        self.call_after_refresh(lambda: self._set_progress_page())

    def _set_progress_page(self) -> None:
        self._current_page = "progress"
        self.run_worker(self._show_page("progress"))

    def _run_readiness(self) -> None:
        if self._simulation_only or self._operation_running: return
        self._operation_running = True
        def run() -> None:
            try: self._events.put(("readiness", readiness.probe()))
            except Exception as exc: self._reporter.error(f"Readiness probe failed: {exc}")
            finally: self._events.put(("finished", {"label": "readiness"}))
        threading.Thread(target=run, name="sorane-tui-readiness", daemon=True).start()

    def _drain_events(self) -> None:
        log = self.query_one("#event-log", RichLog)
        changed = False
        while True:
            try: kind, payload = self._events.get_nowait()
            except queue.Empty: break
            changed = True
            if kind == "finished":
                self._operation_running = False; self._real_workflow_active = False
                log.write("Step complete · choose the next action above")
                if payload.get("label") == "readiness": self.run_worker(self._show_page("overview"))
                else:
                    if not self._has_outcome:
                        self._result_copy = ("The simulation stopped with an error. Review the details for recovery guidance."
                                             if payload.get("label") == "simulation" else
                                             "The installer service reported an error. Review details and recovery guidance.")
                    self.run_worker(self._show_page("result"))
                continue
            if kind == "readiness":
                self._readiness = payload
                count = payload.get("count", 0)
                log.write("REAL DEVICE · " + ("No Disc detected" if count == 0 else f"{count} device(s) detected"))
                continue
            if kind == "outcome":
                self._has_outcome = True
                result = payload.get("result") or {}
                if result.get("recovery_required"):
                    self._result_copy = ("Recovery required in this fixture: the write result is unknown. "
                                         "This is simulated, not a device report. Do not retry an unknown real write.")
                elif result.get("ok"):
                    action = result.get("action")
                    label = "restore" if action == "restore" else "install"
                    self._result_copy = (f"Simulation complete: {label} workflow succeeded in this fixture. "
                                         "No physical Disc was accessed.")
                elif result.get("aborted"):
                    self._result_copy = "Simulation cancelled before writing. No physical Disc was accessed or changed."
                else:
                    self._result_copy = ("The simulation stopped before writing. Review the reason in Details. "
                                         "No physical Disc was accessed.")
                copies = self.query("#page-copy")
                if copies:
                    copies.first().update(self._result_copy + "\nPress Ctrl+L to review detailed steps.")
                continue
            message = payload.get("message") or payload.get("name") or payload.get("line") or ""
            if kind == "progress": message = f"Progress: {payload.get('completed', 0)} / {payload.get('total') or 0}"
            elif kind == "phase": message = "Step: " + str(message)
            style = {"warning": "yellow", "error": "red", "ok": "green"}.get(kind)
            if message: log.write(Text(str(message), style=style) if style else str(message))
            if message and self._current_page == "progress":
                copies = self.query("#page-copy")
                if copies:
                    copies.first().update(str(message) + "\nCtrl+L opens detailed logs.")
        if changed and self._current_page == "progress":
            self.query_one("#step", Static).update("Working · Ctrl+L for details")


def main(run_lock=None, initial_page="overview") -> int:
    """Launch the interactive TUI, optionally locked to its offline simulation page."""
    try: SoraneInstallerTUI(run_lock=run_lock, initial_page=initial_page).run(mouse=False)
    except KeyboardInterrupt: return 130
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
