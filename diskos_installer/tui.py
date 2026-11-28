# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 diskOS contributors
"""Textual frontend for Sorane Installer.

The TUI renders and submits work through the existing installer service. It
does not probe USB on startup. Simulation uses fixture workflows only; production
device discovery is explicit and real operations keep the engine's confirmation,
preflight, backup and recovery safeguards.
"""

from __future__ import annotations

import queue
import threading
import traceback

from textual.app import App, ComposeResult
from textual.events import Resize
from textual.containers import Container, Horizontal, Vertical
from textual.screen import ModalScreen
from textual.theme import Theme
from textual.widgets import Button, Footer, Header, Input, Label, RichLog, Select, Static
from rich.text import Text

from diskos_installer import flasher, readiness, service, state
from diskos_installer.application.simulation import SCENARIOS, SIMULATION_BANNER
from diskos_installer.reporter import QueueReporter


THEME_DARK = Theme(
    name="sorane-dark", primary="#a9d66a", secondary="#8ca688", accent="#e9bd68",
    foreground="#e5ece6", background="#111714", surface="#1b231e", panel="#202a23",
    success="#a9d66a", warning="#e9bd68", error="#ed8d82", dark=True,
)
THEME_LIGHT = Theme(
    name="sorane-light", primary="#557a3b", secondary="#53745c", accent="#9a6a12",
    foreground="#222a24", background="#f3f5ef", surface="#ffffff", panel="#e8ede5",
    success="#477331", warning="#8b5c0c", error="#a13932", dark=False,
)


class ConfirmScreen(ModalScreen[bool]):
    """Explicit final confirmation shown after the engine completes preflight."""

    BINDINGS = [("escape", "cancel", "Cancel")]

    def __init__(self, summary: dict):
        super().__init__()
        self.summary = summary

    def compose(self) -> ComposeResult:
        yield Container(
            Label("Review before proceeding", id="confirm-title"),
            Static(self._summary_text(), id="confirm-copy"),
            Horizontal(
                Button("Go back", id="confirm-cancel", variant="default"),
                Button("I understand — continue", id="confirm-continue", variant="error"),
                id="confirm-actions",
            ),
            id="confirm-card",
        )

    def _summary_text(self) -> str:
        keys = ("action", "variant", "image", "ota", "duration", "consequence", "requires")
        return "\n\n".join(f"{key.replace('_', ' ').title()}: {self.summary[key]}"
                             for key in keys if self.summary.get(key))

    def on_button_pressed(self, event: Button.Pressed) -> None:
        self.dismiss(event.button.id == "confirm-continue")

    def action_cancel(self) -> None:
        self.dismiss(False)


class SoraneInstallerTUI(App[None]):
    """Keyboard-first Textual frontend over the shared service workflows."""

    TITLE = "Sorane Installer"
    SUB_TITLE = "Powered by diskOS"
    BINDINGS = [("q", "request_quit", "Quit"), ("ctrl+q", "request_quit", "Quit"),
                ("ctrl+c", "request_quit", "Quit")]
    CSS = """
    Screen { background: $background; color: $foreground; }
    #shell { width: 100%; height: 1fr; padding: 0 2; }
    #mode-banner { height: 3; border: round $primary; background: $panel; padding: 0 1; margin: 0 0 1 0; content-align: left middle; text-style: bold; }
    #mode-banner.simulation { border: round $warning; color: $warning; background: #302b1e; }
    #mode-banner.real { border: round $primary; color: $primary; }
    #nav { height: auto; min-height: 3; margin-bottom: 1; }
    #nav.narrow { layout: grid; grid-size: 3; grid-columns: 1fr 1fr 1fr; grid-rows: auto auto; height: 6; }
    #nav.narrow Button { width: 1fr; min-width: 1; margin: 0; }
    #nav Button { margin-right: 1; min-width: 11; }
    #content { height: 1fr; border: round $secondary; padding: 1 2; background: $surface; }
    .title { text-style: bold; color: $primary; margin-bottom: 1; }
    .muted { color: $text-muted; }
    .warning { color: $warning; }
    .error { color: $error; }
    .good { color: $success; }
    .field { margin-top: 1; }
    .actions { height: auto; margin-top: 1; }
    .actions Button { margin-right: 1; }
    #event-log { height: 9; border: round $secondary; margin-top: 1; }
    #confirm-card { width: 80%; max-width: 90; height: auto; max-height: 85%; padding: 1 2; border: round $warning; background: $surface; }
    #confirm-title { text-style: bold; color: $warning; margin-bottom: 1; }
    #confirm-copy { height: auto; max-height: 1fr; margin-bottom: 1; }
    #confirm-actions { height: auto; align-horizontal: right; }
    #confirm-actions Button { margin-left: 1; }
    """

    NAV_ITEMS = (
        ("overview", "Overview"), ("install", "Install / Update"),
        ("restore", "Backup / Restore"), ("diagnostics", "Diagnostics"),
        ("dry-run", "Dry Run"), ("settings", "Settings"),
    )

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
        self._mode = "simulation" if self._simulation_only else "real"
        self._readiness = None
        self._theme_choice = "Follow System"

    async def on_mount(self) -> None:
        self.register_theme(THEME_DARK)
        self.register_theme(THEME_LIGHT)
        self.theme = "sorane-dark"
        self.set_interval(0.08, self._drain_events)
        await self._show_page(self._current_page)

    def compose(self) -> ComposeResult:
        yield Header(show_clock=True)
        with Vertical(id="shell"):
            banner = SIMULATION_BANNER if self._simulation_only else "REAL DEVICE MODE | status not checked"
            classes = "simulation" if self._simulation_only else "real"
            yield Static(banner, id="mode-banner", classes=classes)
            with Horizontal(id="nav"):
                for key, title in self.NAV_ITEMS:
                    button = Button(title, id=f"nav-{key}", variant="primary" if key == self._current_page else "default")
                    if self._simulation_only and key not in ("dry-run", "settings"):
                        button.disabled = True
                    yield button
            yield Vertical(id="content")
            yield RichLog(id="event-log", wrap=True, highlight=True, markup=False)
        yield Footer()

    def _set_mode(self, mode: str) -> None:
        if self._simulation_only and mode != "simulation":
            mode = "simulation"
        self._mode = mode
        banner = self.query_one("#mode-banner", Static)
        if mode == "simulation":
            banner.update(SIMULATION_BANNER)
            banner.set_classes("simulation")
        else:
            banner.update("REAL DEVICE MODE · device status is unknown until you choose Check connection")
            banner.set_classes("real")

    def on_resize(self, event: Resize) -> None:
        nav = self.query("#nav")
        if nav:
            nav.first().set_class(event.size.width < 90, "narrow")


    async def _show_page(self, page: str) -> None:
        if self._simulation_only and page not in ("dry-run", "settings"):
            return
        self._current_page = page
        self._set_mode("simulation" if page == "dry-run" else "real")
        content = self.query_one("#content", Vertical)
        await content.remove_children()
        for child in self.query("#nav Button"):
            child.variant = "primary" if child.id == f"nav-{page}" else "default"

        if page == "overview":
            await content.mount(
                Label("Device Overview", classes="title"),
                Static("FiiO SNOWSKY DISC\nConnection: not checked\nInstalled firmware / UI: not reported", id="overview-device"),
                Static("Firmware: choose a local official archive before Install or Update.\nRecovery backup: status is available in Backup / Restore.", classes="muted"),
                Horizontal(
                    Button("Install Sorane", id="overview-install", variant="primary"),
                    Button("Update", id="overview-update"),
                    Button("Restore", id="overview-restore"),
                    Button("Check connection", id="overview-check"),
                    classes="actions",
                ),
                Static("Progress and results are reported by the shared installer service. This screen does not infer a device or firmware version.", classes="muted"),
            )
        elif page == "install":
            await content.mount(
                Label("Install / Update", classes="title"),
                Static("REAL DEVICE WORKFLOW · Existing firmware validation, base gate, backup, preflight, confirmation and recovery rules remain authoritative.", classes="warning"),
                Label("Official FiiO firmware ZIP (required for Install and Update)", classes="field"),
                Input(placeholder="Path to local official firmware .zip", id="install-firmware"),
                Label("Optional stock rootfs.squashfs (advanced)", classes="field"),
                Input(placeholder="Leave empty to use the verified firmware archive", id="install-stock"),
                Horizontal(Button("Install Sorane", id="run-install", variant="primary"),
                           Button("Update", id="run-update"), classes="actions"),
                Static("Update uses the same verified installer workflow as Install and preserves the selected recovery path.", classes="muted"),
            )
        elif page == "restore":
            have_backup = False if self._simulation_only else state.have_stock_image()
            backup_label = "Saved stock backup: available" if have_backup else "Saved stock backup: not found"
            await content.mount(
                Label("Backup & Restore", classes="title"),
                Static(backup_label, classes="good" if have_backup else "warning"),
                Static("Restore can use the validated saved stock backup or a local official FiiO firmware ZIP. The engine checks backup integrity and firmware base before writing."),
                Label("Optional official FiiO firmware ZIP", classes="field"),
                Input(placeholder="Leave empty to use the saved backup", id="restore-firmware"),
                Horizontal(Button("Restore stock firmware", id="run-restore", variant="primary"),
                           Button("Refresh backup status", id="refresh-backup"), classes="actions"),
            )
        elif page == "diagnostics":
            await content.mount(
                Label("Diagnostics", classes="title"),
                Static("No host or USB probe has run. Choose Check host / connection to perform an explicit read-only readiness probe.", classes="muted"),
                Button("Check host / connection", id="diagnostics-check", variant="primary"),
                Static("Readiness checks are advisory. The installer service and flasher preflight remain the final safety gates.", classes="warning"),
            )
        elif page == "dry-run":
            options = [(item.label, item.key) for item in SCENARIOS]
            await content.mount(
                Label("Dry Run · Simulation only", classes="title"),
                Static(SIMULATION_BANNER, classes="warning"),
                Static("Choose a deterministic fixture. Simulation uses no USB, network, elevation, production state or real writes."),
                Select(options, value="install-success", id="scenario-select", allow_blank=False),
                Button("Run scenario", id="run-simulation", variant="primary", classes="actions"),
                Static("Unknown write outcomes stay in Recovery Required; simulated outcomes never become device facts.", classes="muted"),
            )
        elif page == "settings":
            await content.mount(
                Label("Settings", classes="title"),
                Label("Appearance", classes="field"),
                Select([(name, name) for name in ("Light", "Dark", "Follow System")],
                       value=self._theme_choice, id="theme-select", allow_blank=False),
                Static("Light and Dark preserve the Sorane palette. Follow System uses the terminal framework's default dark preference.", classes="muted"),
            )

    async def on_button_pressed(self, event: Button.Pressed) -> None:
        button_id = event.button.id or ""
        if self._simulation_only and button_id not in ("nav-dry-run", "nav-settings", "run-simulation"):
            return
        if button_id.startswith("nav-"):
            await self._show_page(button_id[4:])
            return
        if button_id in ("overview-install", "overview-update"):
            await self._show_page("install")
        elif button_id == "overview-restore":
            await self._show_page("restore")
        elif button_id in ("overview-check", "diagnostics-check"):
            self._run_readiness()
        elif button_id in ("run-install", "run-update"):
            self._start_install()
        elif button_id == "run-restore":
            self._start_restore()
        elif button_id == "refresh-backup":
            await self._show_page("restore")
        elif button_id == "run-simulation":
            self._start_simulation()

    def action_request_quit(self) -> None:
        if self._real_workflow_active:
            self._reporter.warning("A real installer workflow is active. Keep this terminal open until the service reports a safe result.")
            return
        self.exit()


    def on_select_changed(self, event: Select.Changed) -> None:
        if event.select.id == "theme-select" and event.value is not Select.BLANK:
            self._theme_choice = str(event.value)
            themes = {"Light": "sorane-light", "Dark": "sorane-dark"}
            self.theme = themes.get(self._theme_choice,
                                    "sorane-dark" if self._system_dark else "sorane-light")

    def _start_simulation(self) -> None:
        if self._operation_running:
            return
        key = self.query_one("#scenario-select", Select).value
        self._operation_running = True
        self._reporter.status(SIMULATION_BANNER)
        from diskos_installer.application.simulation import run_simulation
        self._run_worker(lambda: run_simulation(str(key), self._reporter), label="simulation")

    def _start_install(self) -> None:
        if self._simulation_only or self._operation_running:
            return
        firmware = self.query_one("#install-firmware", Input).value.strip() or None
        stock = self.query_one("#install-stock", Input).value.strip() or None
        if not firmware and not stock:
            self._reporter.error("Choose an official firmware ZIP or a stock rootfs file before continuing.")
            return
        if not flasher.flash_eligible():
            self._reporter.error(f"[E101] unsupported host {flasher.platform_probe.host_tag()} - {flasher.platform_probe.host_status()}")
            return
        params = {"firmware": firmware, "stock": stock, "variant": "public", "ui_binary": None}
        self._operation_running = True
        self._real_workflow_active = True
        self._run_worker(lambda: service.do_install(params, self._reporter, self._confirm_from_worker), label="install")

    def _start_restore(self) -> None:
        if self._simulation_only or self._operation_running:
            return
        firmware = self.query_one("#restore-firmware", Input).value.strip() or None
        if not flasher.flash_eligible():
            self._reporter.error(f"[E101] unsupported host {flasher.platform_probe.host_tag()} - {flasher.platform_probe.host_status()}")
            return
        self._operation_running = True
        self._real_workflow_active = True
        self._run_worker(lambda: service.do_restore({"firmware": firmware}, self._reporter,
                                                   self._confirm_from_worker), label="restore")

    def _confirm_from_worker(self, summary: dict) -> bool:
        """Marshal the engine's destructive confirmation to the Textual thread."""
        ready = threading.Event()
        answer = {"value": False}

        def show() -> None:
            self.push_screen(ConfirmScreen(summary), lambda value: (answer.update(value=bool(value)), ready.set()))

        self.call_from_thread(show)
        ready.wait()
        return answer["value"]

    def _run_worker(self, callback, *, label: str) -> None:
        def run() -> None:
            try:
                if self.run_lock is not None or label == "simulation":
                    callback()
                else:
                    from diskos_installer.__main__ import _Lock
                    with _Lock():
                        callback()
            except Exception as exc:
                self._reporter.error(str(exc))
                self._reporter.log(traceback.format_exc())
            finally:
                self._events.put(("finished", {"label": label}))

        threading.Thread(target=run, name=f"sorane-tui-{label}", daemon=True).start()

    def _run_readiness(self) -> None:
        if self._simulation_only or self._operation_running:
            return
        self._operation_running = True

        def run() -> None:
            try:
                result = readiness.probe()
                self._events.put(("readiness", result))
            except Exception as exc:
                self._reporter.error(f"Readiness probe failed: {exc}")
            finally:
                self._events.put(("finished", {"label": "readiness"}))

        threading.Thread(target=run, name="sorane-tui-readiness", daemon=True).start()

    def _drain_events(self) -> None:
        event_logs = self.query("#event-log")
        if not event_logs:
            return
        log = event_logs.first(RichLog)
        while True:
            try:
                kind, payload = self._events.get_nowait()
            except queue.Empty:
                break
            if kind == "finished":
                self._operation_running = False
                self._real_workflow_active = False
                log.write("Operation complete · inspect service result above")
                continue
            if kind == "readiness":
                self._readiness = payload
                count = payload.get("count")
                status = "No device detected" if count == 0 else (
                    "One device detected" if count == 1 else f"Device count: {count}")
                missing = payload.get("missing_tools") or []
                log.write(f"REAL DEVICE MODE: {status}")
                if self._current_page == "overview":
                    detail = ("No Disc detected in mask-ROM mode" if count == 0 else
                              "One Disc detected; active UI/firmware version is not reported" if count == 1 else
                              f"Device count: {count}; firmware facts are unavailable")
                    self.query_one("#overview-device", Static).update(
                        f"FiiO SNOWSKY DISC\n{detail}\nFirmware: not reported by the current probe")
                if missing:
                    log.write("Missing tools: " + ", ".join(missing))
                continue
            message = payload.get("message") or payload.get("name") or payload.get("line") or ""
            if kind == "progress":
                total = payload.get("total") or 0
                message = f"Progress: {payload.get('completed', 0)} / {total}"
            elif kind == "indeterminate":
                message = payload.get("note") or ("Operation continuing" if payload.get("active") else "Operation resumed")
            if kind == "phase":
                message = "Phase: " + message
            style = {"warning": "yellow", "error": "red", "ok": "green"}.get(kind)
            if kind == "warning":
                message = "Warning: " + str(message)
            elif kind == "error":
                message = "Error: " + str(message)
            if message:
                log.write(Text(str(message), style=style) if style else str(message))


def main(run_lock=None, initial_page="overview") -> int:
    """Launch the interactive TUI, optionally locked to its offline simulation page."""
    try:
        SoraneInstallerTUI(run_lock=run_lock, initial_page=initial_page).run()
    except KeyboardInterrupt:
        return 130
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
