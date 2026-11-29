# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 diskOS contributors
"""Guided ttkbootstrap desktop experience over the shared installer services."""

import os
import threading
import time
import tkinter as tk
from tkinter import ttk

from diskos_installer import gui_theme, service, state, readiness
from diskos_installer.application.simulation import SCENARIOS, run_simulation
from diskos_installer.gui import _LegacyApp, RUNNING, IDLE, SUCCESS, FAILED, error_info, display_sentence, ota_key_available, ota_params


_SIMULATION_OPERATION = object()


def _run_simulation_operation(params, reporter, _confirm):
    """The sole operation allowed through the GUI dispatch boundary in simulation mode."""
    fixture_key = params["fixture"]

    class FixtureReporter:
        def __init__(self, target): self.target = target
        def __getattr__(self, name): return getattr(self.target, name)
        def phase(self, name, destructive=False):
            time.sleep(0.24)
            return self.target.phase(name, destructive=False)

    return run_simulation(fixture_key, FixtureReporter(reporter))


class App(_LegacyApp):
    """One guided page at a time; durable workflow state is separate from Tk widgets."""

    STEPS = ("Welcome", "Connect", "Readiness", "Action", "Prepare", "Review", "Operation", "Finish")
    SCENARIOS = (
        ("Install Sorane successfully", "install-success", "install"),
        ("Update Sorane successfully", "install-success", "update"),
        ("Restore stock firmware successfully", "restore-success", "restore"),
        ("Disc not connected", "disconnected", "install"),
        ("Unsupported firmware", "firmware-mismatch", "install"),
        ("Firmware file is damaged", "corrupt-firmware", "install"),
        ("Installer tool is missing", "missing-tool", "install"),
        ("Recovery backup is invalid", "invalid-backup", "restore"),
        ("Disc disconnects before writing", "disconnect-before-write", "install"),
        ("Write result is unknown", "unknown-write-result", "install"),
        ("Cancelled before writing", "cancelled", "install"),
    )

    def __init__(self, root, run_lock=None, initial_section=None):
        super().__init__(root, run_lock, initial_section)
        self.root.title("Sorane Installer")
        self.root.geometry("1040x720")
        self.root.minsize(800, 600)
        self.theme_preference = "Follow System"
        self.theme_choice.set(self.theme_preference)
        self._apply_theme_preference()
        self.root.bind("<Configure>", self._resize, add="+")
        self.root.bind_all("<Alt-Left>", self._shortcut_back, add="+")
        self.root.bind_all("<Escape>", self._shortcut_back, add="+")

    def _build_style(self):
        self.ttk = ttk
        self.fonts = gui_theme.make_fonts(self.root)
        self.f_title, self.f_h, self.f_b = self.fonts["title"], self.fonts["h"], self.fonts["b"]
        self.f_sub, self.f_btn, self.f_mono = self.fonts["sub"], self.fonts["btn"], self.fonts["mono"]
        gui_theme.apply(self.root, self.fonts, "Follow System")
        self._applied_theme_mode = gui_theme.THEME_MODE

    def _build_widgets(self):
        self.mode = tk.StringVar(master=self.root, value="install")
        self.theme_choice = tk.StringVar(master=self.root, value="Follow System")
        self._selected_action = "install"
        self._page = "welcome"
        self._utility_origin = "welcome"
        self._utility_history = []
        self._utility_return = "welcome"  # compatibility for inherited callbacks
        self._page_generation = 0
        self._ready_worker = None
        self._simulation_entering = False
        self._maintenance = None
        self._maintenance_result_active = False
        self._simulation_scenario = ("install-success", "install", "Install Sorane successfully")
        self._firmware_selection = ""
        self._restore_firmware_selection = ""
        self._restore_from_backup = None
        self._advanced_open = False
        self._variant_selection = "public"
        self._ota_selection = None
        self._pending_review = None
        self._details_open = False
        self._log_lines = []
        self._pending_operation = None
        self._recovery_locked = False
        self._progress_value, self._progress_maximum = 0, 100
        self._progress_mode, self._progress_status = "determinate", ""
        self._progress_title, self._progress_elapsed = "Preparing installation", ""
        self._flash_note_visible = False
        self._probe_bar = None
        self.driver_lbl = self.driver_btn = None
        self._active_section = "overview"
        self._run_view = False
        self._action_btns = {}
        self._scenario_labels = {label: (key, action) for label, key, action in self.SCENARIOS}

        self.shell = ttk.Frame(self.root, style="TFrame")
        self.shell.pack(fill="both", expand=True)
        self.header = ttk.Frame(self.shell, style="TFrame", padding=(32, 18, 32, 0))
        self.header.pack(fill="x")
        top = ttk.Frame(self.header, style="TFrame")
        top.pack(fill="x")
        brand = ttk.Frame(top, style="TFrame")
        brand.pack(side="left", anchor="w")
        ttk.Label(brand, text="Sorane Installer", style="Brand.TLabel").pack(anchor="w")
        ttk.Label(brand, text="Powered by diskOS", style="Sub.TLabel").pack(anchor="w", pady=(1, 0))
        utility = ttk.Frame(top, style="TFrame")
        utility.pack(side="right", anchor="e")
        self.nav_buttons = []
        for label, section in (("Dry Run", "dry-run"), ("Diagnostics", "diagnostics"), ("Settings", "settings")):
            button = ttk.Button(utility, text=label, style="Utility.TButton",
                                command=lambda value=section: self._show_section(value))
            button.pack(side="left", padx=(8, 0))
            self.nav_buttons.append(button)
        self.mode_badge = ttk.Label(self.header, text="REAL DEVICE SESSION", style="RealMode.TLabel", padding=(10, 5))
        self.mode_badge.pack(anchor="w", pady=(12, 9))
        self.stepper = ttk.Frame(self.header, style="TFrame")
        self.stepper.pack(fill="x", pady=(0, 12))
        self._stepper_label = ttk.Label(self.stepper, text="", style="Meta.TLabel")
        self._stepper_label.pack(anchor="w", pady=(0, 5))
        self._stepper_bar = ttk.Progressbar(self.stepper, style="Sorane.Horizontal.TProgressbar", maximum=100)
        self._stepper_bar.pack(fill="x")
        gui_theme.rule(self.shell, gui_theme.DIVIDER).pack(fill="x")
        self.page_host = ttk.Frame(self.shell, style="TFrame", padding=(32, 20, 32, 10))
        self.page_host.pack(fill="both", expand=True)
        self.page_canvas = tk.Canvas(self.page_host, background=gui_theme.BG, highlightthickness=0, bd=0)
        self.page_scrollbar = ttk.Scrollbar(self.page_host, orient="vertical", command=self.page_canvas.yview)
        self.page_canvas.configure(yscrollcommand=self._page_scrolled)
        self.page_canvas.pack(side="left", fill="both", expand=True)
        self.page_content = ttk.Frame(self.page_canvas, style="TFrame")
        self._page_window = self.page_canvas.create_window(0, 0, anchor="n", window=self.page_content)
        self.page_content.bind("<Configure>", self._page_content_changed, add="+")
        self.page_canvas.bind("<Configure>", self._page_canvas_changed, add="+")
        self.page_canvas.bind_all("<MouseWheel>", self._page_mousewheel, add="+")
        self.body = self.page_host
        self.content = self.shell
        self.sidebar = utility
        self.ready_frame = self.page_host
        self.connection_btn = None
        self._canvas = self._vbar = None
        self.prog = self.cfg = self.mode_frame = self.page_host
        gui_theme.rule(self.shell, gui_theme.DIVIDER).pack(fill="x")
        self.footer = ttk.Frame(self.shell, style="TFrame", padding=(32, 11, 32, 17))
        self.footer.pack(fill="x", side="bottom")
        self.back_btn = ttk.Button(self.footer, text="Back", style="Secondary.TButton", command=self._go_back)
        self.secondary_btn = ttk.Button(self.footer, text="", style="Secondary.TButton")
        self.cancel_btn = self.secondary_btn
        self.action_btn = ttk.Button(self.footer, text="Continue", style="Primary.TButton")
        self.foot = self.footer
        self.phase_lbl = self.status_lbl = self.elapsed_lbl = self.bar = self.log = None
        self.logwrap = self.warn_banner = self.lock_lbl = self.details_btn = None
        self._update_mode_badge()
        self._update_stepper("welcome")

    def _update_mode_badge(self):
        if not getattr(self, "mode_badge", None):
            return
        if self._simulation_entering:
            self.mode_badge.configure(text="DRY RUN REQUESTED | WAITING FOR ACTIVE CHECKS",
                                      style="Warning.TLabel")
        else:
            simulated = bool(self._simulation_mode or self._simulation_only)
            self.mode_badge.configure(text="SIMULATION ONLY | NO DEVICE ACCESS" if simulated else "REAL DEVICE MODE | DEVICE CHECKS ACTIVE",
                                      style="SimulationMode.TLabel" if simulated else "RealMode.TLabel")
        for button in getattr(self, "nav_buttons", ()):
            button.configure(state="disabled" if self._simulation_entering or self.state == RUNNING
                             or self.flashing or self._recovery_locked else "normal")

    def _update_stepper(self, page):
        order = {"welcome": 0, "connect": 1, "readiness": 2, "action": 3, "prepare": 4,
                 "review": 5, "progress": 6, "result": 7}
        if page.startswith("utility-"):
            self.stepper.pack_forget()
            return
        if not self.stepper.winfo_manager():
            self.stepper.pack(fill="x", pady=(0, 12))
        index = order.get(page, 0)
        self._stepper_label.configure(text=f"{self.STEPS[min(index, 7)]} - Step {min(index + 1, 8)} of 8")
        self._stepper_bar.configure(value=index / 7 * 100)

    def _clear_page(self):
        self._page_generation += 1
        self._save_page_selections()
        if getattr(self, "_fw_busy", False):
            self._fw_stop()
        if self._probe_bar is not None:
            try:
                self._probe_bar.stop()
            except Exception:
                pass
        self._probe_bar = None
        self.connection_btn = None
        self._connection_canvas = None
        for name in ("fw_get", "fw_browse", "fw_entry", "fw_combo", "fw_state", "fw_err",
                     "_fw_bar", "_fw_cap", "driver_btn", "driver_lbl", "sim_scenario", "sim_scenario_var",
                     "_connection_canvas", "action_choice", "variant_warn_lbl", "ota_cb", "fw_form", "fw_options"):
            setattr(self, name, None)
        self.page_canvas.yview_moveto(0)
        for child in self.page_content.winfo_children():
            child.destroy()
        self.page_canvas.configure(scrollregion=(0, 0, 0, 0))
        self.log = self.logwrap = self.details_btn = None
        self.phase_lbl = self.status_lbl = self.elapsed_lbl = self.bar = None
        self.warn_banner = self.lock_lbl = None

    def _page_heading(self, page, title, description):
        self._clear_page()
        self._page = page
        self._run_view = page in ("progress", "result")
        self._update_stepper(page)
        column = ttk.Frame(self.page_content, style="TFrame", padding=(0, 8, 0, 12))
        column.pack(fill="x", anchor="n")
        self.page_column = column
        self._page_canvas_changed()
        self.page_title = ttk.Label(column, text=title, style="Title.TLabel", wraplength=self._wrap_width())
        self.page_title.pack(anchor="w")
        self.page_title._auto_wrap = True
        self.page_intro = ttk.Label(column, text=description, style="Lede.TLabel", justify="left",
                                    wraplength=self._wrap_width())
        self.page_intro.pack(anchor="w", pady=(8, 16))
        self.page_intro._auto_wrap = True
        self._set_footer()
        self._update_mode_badge()
        return column

    def _set_footer(self, *, back=None, secondary=None, primary=None):
        for button in (self.back_btn, self.secondary_btn, self.action_btn):
            button.pack_forget()
        if back:
            self.back_btn.configure(text=back[0], command=back[1], state="normal")
            self.back_btn.pack(side="left")
        if secondary:
            self.secondary_btn.configure(text=secondary[0], command=secondary[1], state="normal")
            self.secondary_btn.pack(side="right", padx=(0, 10))
        if primary:
            self.action_btn.configure(text=primary[0], command=primary[1], state="normal")
            self.action_btn.pack(side="right")
        self.root.update_idletasks()

    def _wrap_width(self):
        try:
            return max(320, min(700, self.root.winfo_width() - 160))
        except Exception:
            return 640

    def _page_canvas_changed(self, _event=None):
        if not getattr(self, "page_canvas", None): return
        width = max(1, self.page_canvas.winfo_width())
        height = max(1, self.page_canvas.winfo_height())
        column_width = min(720, max(320, width - 36))
        self.page_canvas.coords(self._page_window, width // 2, 0)
        self.page_canvas.itemconfigure(self._page_window, width=column_width)
        self.page_canvas.configure(scrollregion=self.page_canvas.bbox("all"))
        self._update_page_scrollbar()
        self._resize_wraps()

    def _page_content_changed(self, _event=None):
        if getattr(self, "page_canvas", None):
            self.page_canvas.configure(scrollregion=self.page_canvas.bbox("all"))
            self._update_page_scrollbar()

    def _page_scrolled(self, first, last):
        self.page_scrollbar.set(first, last)
        self.page_canvas.yview_moveto(first)
        self._update_page_scrollbar(float(first), float(last))

    def _page_mousewheel(self, event):
        if not self.page_scrollbar.winfo_manager(): return
        self.page_canvas.yview_scroll(-1 if event.delta > 0 else 1, "units")
        return "break"

    def _update_page_scrollbar(self, first=None, last=None):
        if not getattr(self, "page_canvas", None): return
        if first is None:
            first, last = map(float, self.page_canvas.yview())
        if first <= 0 and last >= 1:
            if self.page_scrollbar.winfo_manager(): self.page_scrollbar.pack_forget()
        elif not self.page_scrollbar.winfo_manager():
            self.page_scrollbar.pack(side="right", fill="y")

    def _save_page_selections(self):
        if self._simulation_mode or self._simulation_only:
            return
        try:
            if getattr(self, "fw_combo", None) is not None:
                self._fw_version()
            if getattr(self, "fw_var", None) is not None: self._firmware_selection = self.fw_var.get()
            if getattr(self, "restore_fw_var", None) is not None: self._restore_firmware_selection = self.restore_fw_var.get()
            if getattr(self, "_restore_use_backup", None) is not None: self._restore_from_backup = self._restore_use_backup.get()
            if getattr(self, "variant", None) is not None: self._variant_selection = self.variant.get()
            if getattr(self, "ota_var", None) is not None: self._ota_selection = self.ota_var.get()
        except tk.TclError:
            pass

    def _resize_wraps(self):
        width = self._wrap_width()
        def visit(widget):
            for child in widget.winfo_children():
                if getattr(child, "_auto_wrap", False):
                    try: child.configure(wraplength=width)
                    except tk.TclError: pass
                visit(child)
        if getattr(self, "page_content", None): visit(self.page_content)

    def _text(self, parent, text, style="TLabel", *, pady=(0, 0), wrap=True):
        label = ttk.Label(parent, text=text, style=style, justify="left",
                          wraplength=self._wrap_width() if wrap else 0)
        label.pack(anchor="w", pady=pady)
        if wrap:
            label._auto_wrap = True
        return label

    def _resize(self, event=None):
        if event is not None and event.widget is not self.root:
            return
        if not hasattr(self, "page_host"):
            return
        compact = self.root.winfo_height() <= 640
        self.header.configure(padding=(24, 10, 24, 0) if compact else (32, 18, 32, 0))
        self.page_host.configure(padding=(24, 10, 24, 4) if compact else (32, 20, 32, 10))
        self.footer.configure(padding=(24, 6, 24, 8) if compact else (32, 11, 32, 17))
        self.mode_badge.pack_configure(pady=(5, 4) if compact else (12, 9))
        if self.stepper.winfo_manager():
            self.stepper.pack_configure(pady=(0, 7) if compact else (0, 12))
        canvas = getattr(self, "_connection_canvas", None)
        if canvas is not None:
            try:
                if canvas.winfo_exists():
                    canvas.configure(height=112 if compact else 164)
            except tk.TclError:
                self._connection_canvas = None
        self._page_canvas_changed()

    def _show_connection_start(self):
        self._render_welcome()

    def _render_welcome(self):
        if self._simulation_entering:
            return
        c = self._page_heading("welcome", "Welcome to Sorane Installer",
            "A clear, guided way to install or update Sorane, or restore your Disc to stock firmware.")
        ttk.Label(c, text="What to expect", style="Section.TLabel").pack(anchor="w", pady=(18, 14))
        for title, detail in (("Connect your Disc", "We'll show exactly how to prepare the device."),
                              ("Check before changing anything", "The first check only reads the connection and installer readiness."),
                              ("Choose your task", "Install Sorane, update it, or restore stock firmware.") ):
            row = ttk.Frame(c, style="TFrame")
            row.pack(fill="x", pady=(0, 13))
            ttk.Label(row, text=title, style="H.TLabel", width=29).pack(side="left", anchor="n")
            self._text(row, detail, "Sub.TLabel").pack_configure(side="left", fill="x", expand=True, anchor="n")
        self._set_footer(primary=("Start setup", self._show_connect))

    def _show_connect(self):
        if self._simulation_entering:
            return
        c = self._page_heading("connect", "Connect your Disc",
            "Follow these steps. The screen should stay black while the Disc is in recovery mode.")
        compact = self.root.winfo_height() <= 640
        self._connection_canvas = tk.Canvas(c, height=112 if compact else 164, bg=gui_theme.PANEL,
                                            highlightthickness=0, bd=0)
        self._connection_canvas.pack(fill="x", pady=(5, 18))
        self._connection_canvas.bind("<Configure>", self._draw_connection_guide)
        self._draw_connection_guide()
        for number, detail in (("1", "Power the Disc off."), ("2", "Press and hold Volume Down."),
                               ("3", "While holding it, connect the USB cable to this computer.")):
            row = ttk.Frame(c, style="TFrame")
            row.pack(fill="x", pady=(0, 5 if compact else 8))
            ttk.Label(row, text=number, style="StepNumber.TLabel", width=3).pack(side="left", anchor="n")
            self._text(row, detail, "TLabel")
        self._text(c, "This check does not change your Disc.", "Sub.TLabel", pady=(4 if compact else 6, 0))
        self.connection_btn = self.action_btn
        self._set_footer(back=("Back", self._render_welcome), primary=("Check connection", self._begin_connection_check))

    def _draw_connection_guide(self, event=None):
        canvas = event.widget if event is not None else getattr(self, "_connection_canvas", None)
        if canvas is None:
            return
        canvas.delete("all")
        width = max(420, canvas.winfo_width())
        height = max(112, canvas.winfo_height())
        y = height // 2
        dx, ux = max(110, int(width * .25)), int(width * .70)
        canvas.create_rectangle(dx-77, y-56, dx+77, y+56, outline=gui_theme.DIVIDER,
                                fill=gui_theme.SURFACE, width=2)
        canvas.create_rectangle(dx-54, y-40, dx+54, y-1, outline=gui_theme.SOFT, fill=gui_theme.PANEL)
        canvas.create_text(dx, y-20, text="SNOWSKY DISC", fill=gui_theme.TEXT, font=self.fonts["sub"])
        canvas.create_text(dx, y+27, text="hold Volume Down", fill=gui_theme.SECONDARY, font=self.fonts["sub"])
        canvas.create_line(dx+79, y, ux-53, y, fill=gui_theme.ACCENT, width=3, arrow="last")
        canvas.create_rectangle(ux-46, y-21, ux+46, y+21, outline=gui_theme.DIVIDER,
                                fill=gui_theme.SURFACE, width=2)
        canvas.create_text(ux, y, text="THIS PC", fill=gui_theme.TEXT, font=self.fonts["sub"])
        canvas.create_text(width-20, y, text="USB", fill=gui_theme.ACCENT, font=self.fonts["sub"], anchor="e")

    def _begin_connection_check(self):
        if self._simulation_entering:
            return
        if self._simulation_mode or self._simulation_only:
            self._show_simulated_readiness()
            return
        self._show_readiness(checking=True)
        self._ready_start()

    def _show_readiness(self, checking=False):
        if self._simulation_entering:
            return
        c = self._page_heading("readiness", "Checking readiness" if checking else "Readiness check",
            "This check looks for the Disc and the files needed to prepare the installation. It does not write to the Disc.")
        if checking:
            self._text(c, "Checking this computer and looking for your Disc...", "Section.TLabel", pady=(14, 10))
            self._probe_bar = ttk.Progressbar(c, mode="indeterminate", style="Sorane.Horizontal.TProgressbar")
            self._probe_bar.pack(fill="x", pady=(0, 12))
            self._probe_bar.start(12)
            self._set_footer()
            return
        probe = self._ready_probe or {}
        rows = readiness.evaluate(probe, self.mode.get(), "", False, None)
        for row in (rows[0], rows[1], rows[3]):
            self._readiness_row(c, row)
        if probe.get("count") == 0 or probe.get("count") is None:
            self._text(c, "No Disc in recovery mode was found. You can still choose a task; Sorane will check again before any write.",
                       "Warning.TLabel", pady=(10, 0))
        else:
            self._text(c, "Sorane will repeat its safety checks before it changes the Disc.", "Sub.TLabel", pady=(10, 0))
        self._set_footer(back=("Back", self._show_connect), secondary=("Check again", self._on_ready_refresh),
                         primary=("Choose an action", self._show_actions))

    def _readiness_row(self, parent, row):
        style = "Success.TLabel" if row.get("ok") else "Warning.TLabel" if row.get("ok") is False else "Sub.TLabel"
        line = ttk.Frame(parent, style="TFrame")
        line.pack(fill="x", pady=(0, 9))
        ttk.Label(line, text="OK" if row.get("ok") else "!" if row.get("ok") is False else "-",
                  style=style, width=3).pack(side="left", anchor="n")
        col = ttk.Frame(line, style="TFrame")
        col.pack(side="left", fill="x", expand=True)
        ttk.Label(col, text=row.get("label", "Readiness"), style="H.TLabel").pack(anchor="w")
        self._text(col, row.get("text", "Not checked"), style)
        if row.get("fix"):
            self._text(col, row["fix"], "Sub.TLabel", pady=(2, 0))
        if row.get("action") == "driver":
            self.driver_btn = ttk.Button(line, text="Set up USB access...", style="Secondary.TButton",
                                         command=self._on_driver_setup)
            self.driver_btn.pack(side="right", anchor="n")

    def _show_actions(self):
        if self._simulation_entering:
            return
        c = self._page_heading("action", "What would you like to do?",
            "Choose one task. Sorane will explain what it needs before asking you to continue.")
        if self._simulation_mode:
            scenario = self._scenario_info()
            if scenario:
                self.mode.set("restore" if scenario[1] == "restore" else "install")
                self._selected_action = scenario[1]
                self._text(c, f"This fixture follows the {self._action_title()} journey.", "SimulationMode.TLabel", pady=(0, 12))
                self._set_footer(back=("Back", self._render_readiness), primary=("Continue", self._show_prepare))
                return
        self.action_choice = tk.StringVar(master=self.root, value=self._selected_action)
        self._choice_rows = {}
        choices = (("install", "Install Sorane", "Install Sorane on supported stock firmware."),
                   ("update", "Update Sorane", "Install a newer Sorane build on your Disc."),
                   ("restore", "Restore stock firmware", "Return your Disc to verified FiiO stock firmware."))
        for value, title, detail in choices:
            row = ttk.Frame(c, style="Choice.TFrame", padding=(14, 11))
            row.pack(fill="x", pady=(0, 8))
            radio = ttk.Radiobutton(row, text=title, value=value, variable=self.action_choice,
                                    style="Choice.TRadiobutton", command=self._action_changed)
            radio.pack(anchor="w")
            detail_label = ttk.Label(row, text=detail, style="ChoiceSub.TLabel", wraplength=self._wrap_width())
            detail_label.pack(anchor="w", padx=(29, 0), pady=(2, 0), fill="x")
            for widget in (row, radio, detail_label):
                widget.bind("<Button-1>", lambda _event, selected=value: self._choose_action_row(selected), add="+")
            self._choice_rows[value] = (row, radio, detail_label)
        self._update_choice_rows()
        self._set_footer(back=("Back", self._render_readiness), primary=("Continue", self._action_continue))

    def _choose_action_row(self, value):
        if getattr(self, "action_choice", None) is not None:
            self.action_choice.set(value)
            self._action_changed()
        return "break"

    def _update_choice_rows(self):
        selected = self.action_choice.get() if getattr(self, "action_choice", None) is not None else None
        for value, (row, radio, detail) in getattr(self, "_choice_rows", {}).items():
            try:
                active = value == selected
                row.configure(style="ChoiceSelected.TFrame" if active else "Choice.TFrame")
                radio.configure(style="ChoiceSelected.TRadiobutton" if active else "Choice.TRadiobutton")
                detail.configure(style="ChoiceSelectedSub.TLabel" if active else "ChoiceSub.TLabel")
            except tk.TclError: pass

    def _action_changed(self):
        if self._simulation_entering:
            return
        if self._simulation_mode or self._simulation_only:
            scenario = self._scenario_info()
            if scenario:
                self._selected_action = scenario[1]
                self.mode.set("restore" if scenario[1] == "restore" else "install")
            self._pending_operation = None
            self._pending_review = None
            return
        if getattr(self, "action_choice", None) is None:
            return
        if self.action_choice.get() != self._selected_action:
            self._invalidate_review_inputs(clear_firmware=True)
            self._fw_install_ticket = self._fw_verified = None
            if self._fw_busy: self._fw_stop()
        self._selected_action = self.action_choice.get()
        self.mode.set("restore" if self._selected_action == "restore" else "install")
        self._update_choice_rows()

    def _action_continue(self):
        if self._simulation_entering:
            return
        self._action_changed()
        self._show_prepare()

    def _action_title(self):
        if self._maintenance is not None:
            return "Clear Installer Data"
        return {"install": "Install Sorane", "update": "Update Sorane", "restore": "Restore stock firmware",
                "remove": "Clear installer data"}.get(self._selected_action, "Install Sorane")

    def _prepare_description(self):
        if self._maintenance is not None:
            return "This host-only task removes selected installer files from this computer. It does not change the Disc."
        if self._simulation_mode:
            return "This guided run uses a fixed fixture. It cannot reach USB, the network, your files, or a real Disc."
        return {"install": "Choose official FiiO firmware. Sorane verifies the file and recovery safeguards before writing.",
                "update": "Choose official FiiO firmware for this update. Sorane checks the file and safeguards before writing.",
                "restore": "Use a verified stock backup or choose official FiiO firmware to restore your Disc.",
                "remove": "This clears installer files from this computer only. It does not change the Disc."}.get(self._selected_action, "")

    def _show_prepare(self):
        if self._simulation_entering:
            return
        self._pending_operation = None
        self._pending_review = None
        c = self._page_heading("prepare", self._action_title(), self._prepare_description())
        self._build_config()
        self._set_footer(back=("Back", self._show_actions), primary=("Review", self._on_action))

    def _build_config(self):
        if self.cfg is not self.page_host:
            try: self.cfg.destroy()
            except Exception: pass
        self.cfg = ttk.Frame(self.page_column, style="TFrame")
        self.cfg.pack(fill="x", pady=(2, 0))
        self.fw_get = self.fw_browse = self.fw_entry = self.fw_combo = self.fw_state = None
        self.fw_err = self.ota_cb = None
        self._fw_stop()
        self._fw_verified = self._fw_filled = None
        self._restore_backup_exists = False
        if self._selected_action == "remove":
            self._text(self.cfg, "Saved firmware, recovery images, installer state, and owned logs will be removed from this computer.", "Warning.TLabel")
            return
        if self._simulation_mode:
            ttk.Label(self.cfg, text="Firmware check", style="Section.TLabel").pack(anchor="w", pady=(0, 5))
            self._text(self.cfg, "Verified fixture firmware", "Success.TLabel", pady=(0, 13))
            ttk.Label(self.cfg, text="Recovery protection", style="Section.TLabel").pack(anchor="w", pady=(0, 5))
            self._text(self.cfg, "Backup status comes from the selected scenario.", "Sub.TLabel")
            return
        if self.mode.get() == "install":
            self.fw_var = tk.StringVar(master=self.root, value=self._firmware_selection)
            self.fw_var.trace_add("write", lambda *args: self._fw_changed())
            self.fw_form = ttk.Frame(self.cfg, style="Panel.TFrame", padding=(12, 10))
            self.fw_form.pack(fill="x")
            self._build_fw_section(self.fw_form, self.fw_var, 0)
            ttk.Separator(self.cfg).pack(fill="x", pady=(16, 12))
            self._adv_btn = ttk.Button(self.cfg, text="Advanced options", style="Utility.TButton", command=self._toggle_advanced)
            self._adv_btn.pack(anchor="w")
            self._adv = ttk.Frame(self.cfg, style="TFrame")
            self.variant = tk.StringVar(master=self.root, value=self._variant_selection)
            self.variant.trace_add("write", lambda *_: self._invalidate_review_inputs())
            variants = ttk.Frame(self._adv, style="TFrame")
            variants.pack(anchor="w", pady=(10, 8))
            ttk.Radiobutton(variants, text="Public release (recommended)", value="public", variable=self.variant,
                            style="Action.TRadiobutton", command=self._variant_warn).pack(anchor="w")
            ttk.Radiobutton(variants, text="Developer build", value="dev", variable=self.variant,
                            style="Action.TRadiobutton", command=self._variant_warn).pack(anchor="w", pady=(5, 0))
            self.variant_warn_lbl = ttk.Label(self._adv, text="", style="Warning.TLabel", wraplength=self._wrap_width())
            self.variant_warn_lbl.pack(anchor="w", pady=(0, 7))
            self.ota_key = ota_key_available()
            self.ota_var = tk.BooleanVar(master=self.root, value=self.ota_key if self._ota_selection is None else self._ota_selection)
            self.ota_var.trace_add("write", lambda *_: self._invalidate_review_inputs())
            self.ota_cb = ttk.Checkbutton(self._adv, text="Allow diskOS updates over Wi-Fi", variable=self.ota_var)
            self.ota_cb.pack(anchor="w", pady=(7, 0))
            if not self.ota_key: self.ota_cb.state(["disabled"])
            self._text(self._adv, "This affects updates offered from the Disc itself.", "Sub.TLabel", pady=(3, 0))
            self._adv.pack_forget()
        elif self.mode.get() == "restore":
            try: self._restore_backup_exists = state.stock_image_exists()
            except Exception: self._restore_backup_exists = False
            if self._restore_why:
                self._text(self.cfg, "The saved backup could not be verified. Choose official firmware instead.", "Warning.TLabel", pady=(0, 9))
            use_backup = self._restore_backup_exists if self._restore_from_backup is None else bool(self._restore_from_backup)
            if not self._restore_backup_exists:
                use_backup = False
            self._restore_from_backup = use_backup
            self._restore_use_backup = tk.BooleanVar(master=self.root, value=use_backup)
            if self._restore_backup_exists:
                ttk.Radiobutton(self.cfg, text="Use saved stock backup (Sorane verifies it first)",
                                variable=self._restore_use_backup, value=True, style="Action.TRadiobutton",
                                command=self._restore_source_changed).pack(anchor="w", pady=(0, 8))
                ttk.Radiobutton(self.cfg, text="Choose official FiiO firmware", variable=self._restore_use_backup,
                                value=False, style="Action.TRadiobutton", command=self._restore_source_changed).pack(anchor="w", pady=(0, 8))
            self.restore_fw_var = tk.StringVar(master=self.root, value=self._restore_firmware_selection)
            self.restore_fw_var.trace_add("write", lambda *args: self._fw_changed())
            self.fw_options = ttk.Frame(self.cfg, style="Panel.TFrame", padding=(12, 10))
            self._build_fw_section(self.fw_options, self.restore_fw_var, 0)
            if use_backup: self.fw_options.pack_forget()
            else: self.fw_options.pack(fill="x")
        self.cfg.columnconfigure(0, weight=1)

    def _restore_source_changed(self):
        if self._simulation_mode or self._simulation_entering: return
        self._invalidate_review_inputs(clear_firmware=True)
        self._restore_from_backup = self._restore_use_backup.get()
        self.fw_options.pack_forget() if self._restore_use_backup.get() else self.fw_options.pack(fill="x")

    def _toggle_advanced(self, show=None):
        if getattr(self, "_adv", None) is None: return
        self._advanced_open = not self._advanced_open if show is None else bool(show)
        if getattr(self, "_adv_btn", None) is not None:
            self._adv_btn.configure(text="Hide advanced options" if self._advanced_open else "Advanced options")
        self._adv.pack(fill="x", pady=(4, 0)) if self._advanced_open else self._adv.pack_forget()

    def _invalidate_review_inputs(self, clear_firmware=False):
        self._pending_review = None
        if self._maintenance is None:
            self._pending_operation = None
        if clear_firmware:
            self._fw_install_ticket = None
            self._fw_verified = None

    def _set_reviewed_operation(self, function, params, *, source, version=None, options=None, action=None):
        payload = {
            "action": action or self._selected_action,
            "operation": function,
            "params": dict(params),
            "source": dict(source),
            "version": version,
            "options": dict(options or {}),
        }
        self._pending_operation = (function, dict(params))
        self._pending_review = payload
        return payload

    def _on_action(self):
        if self._simulation_entering or self.state == RUNNING or self._fw_busy:
            return
        if self._page != "prepare":
            self._show_prepare()
            return
        if self._simulation_mode:
            scenario = self._scenario_info()
            if not scenario: return
            self._set_reviewed_operation(
                _SIMULATION_OPERATION, {"fixture": scenario[0]},
                source={"kind": "deterministic fixture", "fixture": scenario[0], "label": scenario[2]},
                options={}, action=self._selected_action)
            self._show_review()
            return
        self._pending_operation = None
        self._pending_review = None
        if self.mode.get() == "install":
            firmware = self.fw_var.get().strip()
            if not self._fw_gate(firmware): return
            version = self._fw_version()
            params = {"firmware": firmware, "variant": self.variant.get()}
            params.update(ota_params(self.ota_var.get(), self.ota_key))
            source = {"kind": "official-firmware", "path": firmware,
                      "verified": self._fw_verified == firmware}
            options = {key: value for key, value in params.items() if key != "firmware"}
            self._set_reviewed_operation(service.do_install, params, source=source,
                                         version=version, options=options)
        elif self.mode.get() == "restore":
            if self._restore_backup_exists and self._restore_use_backup.get():
                token, ctx = self._fw_begin("plan", [("Checking the saved stock backup...", "text")], None)
                def plan_restore():
                    try:
                        self._fr.plan_restore(None)
                        self._fw_post(token, "plan", ok=True)
                    except Exception as exc:
                        why = str(getattr(exc, "message", exc))
                        self._fw_post(token, "plan", ok=False, why=why.removeprefix("Cannot restore: "))
                worker = threading.Thread(target=plan_restore, daemon=True)
                ctx["worker"] = worker
                self._start_production_worker(worker, ctx["cancel"])
                return
            firmware = self.restore_fw_var.get().strip()
            if not self._fw_gate(firmware): return
            version = self._fw_version()
            self._set_reviewed_operation(
                service.do_restore, {"firmware": firmware},
                source={"kind": "official-firmware", "path": firmware,
                        "verified": self._fw_verified == firmware},
                version=version)
        else:
            params = {"force": False}
            self._set_reviewed_operation(
                service.do_remove, params,
                source={"kind": "installer-host-data", "verified": True}, action="remove")
        self._show_review()

    def _fw_event(self, event):
        if self._simulation_entering or self._simulation_mode or self._simulation_only:
            return
        if event.get("ev") == "plan" and event.get("tok") == self._fw_tok:
            self._fw_busy, self._fw_ctx = False, None
            self._fw_lock(False)
            if event.get("ok"):
                self._set_reviewed_operation(
                    service.do_restore, {"firmware": None},
                    source={"kind": "saved-stock-backup", "path": None, "verified": True},
                    action="restore")
                self._show_review()
            else:
                self._restore_why = event.get("why", "The saved backup could not be verified.")
                self._show_prepare()
            return
        return super()._fw_event(event)

    def _show_review(self):
        if self._simulation_entering:
            return
        if self._maintenance is not None:
            return self._show_clear_data_review()
        payload = self._pending_review
        if not isinstance(payload, dict):
            self._show_prepare()
            return
        action = payload["action"]
        title = {"install": "Install Sorane", "update": "Update Sorane",
                 "restore": "Restore stock firmware", "remove": "Clear Installer Data"}.get(action, "Review action")
        c = self._page_heading("review", "Review before continuing",
            "Check the task and source. The Disc will not be changed until the installer's final safety confirmation.")
        ttk.Label(c, text=title, style="Section.TLabel").pack(anchor="w", pady=(0, 12))
        if payload["operation"] is _SIMULATION_OPERATION:
            source = payload["source"]
            ttk.Label(c, text="Scenario", style="Section.TLabel").pack(anchor="w", pady=(0, 4))
            self._text(c, source.get("label", "Deterministic fixture"), "TLabel", pady=(0, 12))
            self._text(c, "Simulation only: no Disc, USB, network, elevation, production files, or real writes are available.", "SimulationMode.TLabel")
        elif action in ("install", "update"):
            source = payload["source"]
            ttk.Label(c, text="Firmware", style="Section.TLabel").pack(anchor="w", pady=(0, 4))
            display = "{} firmware\n{}".format(self._fw_name(payload["version"]), source["path"])
            self._text(c, display, "TLabel", pady=(0, 12))
            options = payload["options"]
            self._text(c, "Build: {} | Wi-Fi updates: {}".format(
                "Public release" if options.get("variant") == "public" else "Developer build",
                "allowed" if not options.get("no_ota", True) else "not allowed"), "Sub.TLabel", pady=(0, 8))
            self._text(c, "No device changes have been made. Recovery safeguards are checked before writing.", "Sub.TLabel")
        elif action == "restore":
            source = payload["source"]
            if source["kind"] == "saved-stock-backup":
                display = "Saved stock backup (verified)"
            else:
                display = "Official FiiO firmware - {}\n{}".format(
                    self._fw_name(payload["version"]), source["path"])
            ttk.Label(c, text="Restore source", style="Section.TLabel").pack(anchor="w", pady=(0, 4))
            self._text(c, display, "TLabel", pady=(0, 12))
            self._text(c, "Sorane checks the backup or firmware again before you confirm the restore.", "Sub.TLabel")
        self._set_footer(back=("Back", self._show_prepare), primary=(
            "Run this simulation" if payload["operation"] is _SIMULATION_OPERATION else "Continue to confirmation",
            self._start_reviewed_operation))

    def _review_matches_pending_operation(self, payload):
        pending = self._pending_operation
        return (isinstance(payload, dict) and isinstance(pending, tuple) and len(pending) == 2
                and payload.get("operation") is pending[0]
                and payload.get("params") == pending[1])

    def _start_reviewed_operation(self):
        if self.state == RUNNING:
            return
        if self._maintenance is not None:
            payload = self._maintenance.get("review")
            pending = self._maintenance.get("operation")
            if (not isinstance(payload, dict) or not isinstance(pending, tuple) or len(pending) != 2
                    or payload.get("operation") is not pending[0] or payload.get("params") != pending[1]):
                return
            self._maintenance["running"] = True
            self._maintenance_result_active = False
            self._launch(payload["operation"], dict(payload["params"]))
            return
        payload = self._pending_review
        if not self._review_matches_pending_operation(payload) or self._simulation_entering:
            self._pending_operation = None
            self._pending_review = None
            return
        function, params = payload["operation"], dict(payload["params"])
        if payload["action"] != self._selected_action:
            self._invalidate_review_inputs(clear_firmware=True)
            self._show_prepare()
            return
        if self._simulation_mode or self._simulation_only:
            selected = self._scenario_info()
            if (function is not _SIMULATION_OPERATION or not isinstance(params, dict)
                    or params.get("fixture") not in {scenario[1] for scenario in self.SCENARIOS}
                    or selected is None or params.get("fixture") != selected[0]):
                self._pending_operation = None
                self._pending_review = None
                self._present("err", "Simulation blocked", "This operation is unavailable in Dry Run",
                    body="Only the selected offline fixture can run in a simulation session. No device operation was started.",
                    note="No Disc was accessed or changed.")
                return
            self._launch(_run_simulation_operation, params)
            return
        if function is _SIMULATION_OPERATION:
            self._pending_operation = None
            self._pending_review = None
            return
        if function not in (service.do_install, service.do_restore):
            self._pending_operation = None
            self._pending_review = None
            self._present("err", "Operation blocked", "Sorane could not verify this action",
                body="The reviewed operation is not a supported device installation or restore. No operation was started.")
            return
        source = payload["source"]
        if source.get("kind") == "official-firmware":
            if (not source.get("verified") or source.get("path") != params.get("firmware")
                    or self._fw_verified != source.get("path")
                    or self._fw_version() != payload.get("version")):
                self._invalidate_review_inputs(clear_firmware=True)
                self._show_prepare()
                return
        self._launch(function, params)

    def _scenario_info(self):
        var = getattr(self, "sim_scenario_var", None)
        if var is None: return self._simulation_scenario
        selected = self._scenario_labels.get(var.get())
        return (selected[0], selected[1], var.get()) if selected else self._simulation_scenario

    def _show_section(self, section):
        if self._simulation_entering:
            return
        if self._maintenance is not None and not self._maintenance.get("running"):
            self._cancel_clear_data()
        elif self._maintenance_result_active:
            self._finish_clear_data()
        if section == self._page or self._page == f"utility-{section}": return
        if self.state == RUNNING or self.flashing or self._driver_running or self._recovery_locked:
            return
        if section == "dry-run":
            self._enter_simulation_mode()
            return
        if self._fw_busy:
            return
        if not self._page.startswith("utility-"):
            self._utility_origin = self._page
        self._utility_return = self._utility_origin
        if section == "overview": self._show_connection_start()
        elif section == "settings": self._show_settings()
        elif section == "diagnostics": self._show_diagnostics()

    def _enter_simulation_mode(self):
        if self._simulation_entering:
            return
        if self._simulation_mode and not self._simulation_only:
            self._show_dry_run_selector()
            return
        if self._simulation_mode and self._simulation_only:
            self._show_dry_run_selector()
            return
        if self.state == RUNNING or self.flashing or self._driver_running:
            self._simulation_blocked("Finish the current device operation before starting Dry Run.")
            return
        self._simulation_entering = True
        self._pending_operation = None
        self._pending_review = None
        self._result = None
        self._failure_context = None
        self._fw_install_ticket = None
        self._fw_verified = self._fw_filled = None
        self._fw_row = None
        self._selected_action = "install"
        self.mode.set("install")
        self._firmware_selection = self._restore_firmware_selection = ""
        self._restore_from_backup = None
        self._variant_selection, self._ota_selection = "public", None
        self._advanced_open = False
        self._log_lines = []
        self._details_open = False
        self.state = IDLE
        self._restore_why = None
        self._driver_inventory_text = ""
        self._utility_origin = "utility-dry-run"
        self._utility_history.clear()
        self._utility_return = "utility-dry-run"
        self._fw_stop()
        if self._ready_cancel is not None:
            self._ready_cancel.set()
        self._ready_gen += 1
        self._cancel_production_activity()
        self._ready_probe = None
        self._ready_return_diagnostics = False
        self._pending_section = None
        column = self._page_heading("utility-dry-run", "Preparing an isolated Dry Run",
            "Sorane is waiting for earlier production activity to stop. Simulation has not started yet.")
        self._simulation_wait_status = self._text(
            column, "Closing active firmware, readiness, or other installer work safely...",
            "Warning.TLabel", pady=(8, 0))
        self._set_footer()
        self._set_controls(False)
        self._wait_for_production_workers()

    def _wait_for_production_workers(self):
        if not self._simulation_entering or self._closing:
            return
        workers, handles = self._production_activity_snapshot()
        if workers or handles:
            self._simulation_wait_status.configure(
                text="Waiting for {} production worker(s) and {} download handle(s) to terminate. "
                     "Cancellation is requested; this wait has no timeout.".format(len(workers), len(handles)))
            self.root.after(60, self._wait_for_production_workers)
            return
        self._simulation_mode = self._simulation_only = True
        self._simulation_entering = False
        self._ready_running = self._inventory_running = False
        self._ready_cancel = None
        self._simulation_wait_status = None
        self._update_mode_badge()
        self._set_controls(True)
        self._show_dry_run_selector()

    def _start_simulation_mode(self):
        # Retained for old internal callers; all transitions use the guarded entry path.
        self._enter_simulation_mode()

    def _show_dry_run_selector(self):
        if self._simulation_entering or not (self._simulation_mode or self._simulation_only):
            return
        c = self._page_heading("utility-dry-run", "Dry Run",
            "Walk through the installer with deterministic fixtures. No Disc or device files are used.")
        self._text(c, "SIMULATION ONLY | OFFLINE | NO USB | NO NETWORK | NO REAL WRITES",
                   "SimulationMode.TLabel", pady=(0, 14))
        ttk.Label(c, text="Choose what you want to experience", style="Section.TLabel").pack(anchor="w", pady=(0, 7))
        self.sim_scenario_var = tk.StringVar(master=self.root, value=self._simulation_scenario[2])
        self.sim_scenario = ttk.Combobox(c, textvariable=self.sim_scenario_var, state="readonly",
                                         values=tuple(self._scenario_labels), width=54)
        self.sim_scenario.pack(anchor="w", fill="x", pady=(0, 9))
        self.sim_scenario.bind("<<ComboboxSelected>>", self._scenario_changed)
        self._text(c, "The selected fixture continues through Connect, Readiness, Action, Preparation, and Review before it runs.", "Sub.TLabel")
        self._scenario_changed()
        self._set_footer(back=("Back", self._return_from_utility), primary=("Start guided Dry Run", self._run_selected_simulation))

    def _scenario_changed(self, _event=None):
        if self._simulation_entering:
            return
        scenario = self._scenario_info()
        if scenario:
            if scenario != self._simulation_scenario:
                self._pending_operation = None
                self._pending_review = None
                self._result = None
            self._simulation_scenario = scenario
            self._selected_action = scenario[1]
            self.mode.set("restore" if scenario[1] == "restore" else "install")

    def _run_selected_simulation(self):
        if self._simulation_entering or self.state == RUNNING: return
        self._start_simulation_mode()
        self._scenario_changed()
        self._render_welcome()
        self._set_footer(primary=("Start simulated setup", self._show_connect))

    def _show_settings(self):
        if self._simulation_entering:
            return
        c = self._page_heading("utility-settings", "Settings", "Choose the appearance that is easiest to read on this computer.")
        ttk.Label(c, text="Appearance", style="Section.TLabel").pack(anchor="w", pady=(2, 8))
        choices = ttk.Frame(c, style="TFrame")
        choices.pack(anchor="w", pady=(0, 17))
        for name in ("Light", "Dark", "Follow System"):
            ttk.Radiobutton(choices, text=name, value=name, variable=self.theme_choice,
                            style="Action.TRadiobutton", command=self._apply_theme_preference).pack(side="left", padx=(0, 18))
        ttk.Label(c, text="Advanced", style="Section.TLabel").pack(anchor="w", pady=(12, 6))
        self._text(c, "Firmware files and installer logs stay on this computer.", "Sub.TLabel", pady=(0, 12))
        clear = ttk.Button(c, text="Clear installer data...", style="Secondary.TButton", command=self._prepare_clear_data)
        clear.pack(anchor="w")
        if self._simulation_mode:
            clear.configure(state="disabled")
            self._text(c, "Unavailable in Dry Run: this action removes production installer files on this computer.",
                       "Sub.TLabel", pady=(6, 0))
        self._set_footer(back=("Back to installer", self._return_from_utility))

    def _prepare_clear_data(self):
        if self._simulation_mode or self._simulation_only:
            from tkinter import messagebox
            messagebox.showinfo("Unavailable in Dry Run",
                "Clear Installer Data removes production installer files from this computer. It is disabled during simulation.")
            return
        if self._simulation_entering or self.state == RUNNING or self._maintenance is not None:
            return
        self._maintenance = {"review": None, "operation": None, "running": False}
        self._maintenance_result_active = False
        c = self._page_heading("utility-maintenance-prepare", "Clear Installer Data",
            "This host-only task removes local installer files. It does not change the Disc.")
        self._text(c, "May remove: cached firmware and partial downloads, saved stock recovery images and their records, installer state, and installer-owned logs.", "Warning.TLabel")
        self._text(c, "The Sorane Installer application and unrelated files are kept. Preserve any backup or logs you may need before continuing.", "Sub.TLabel", pady=(10, 0))
        self._set_footer(back=("Cancel", self._cancel_clear_data),
                         primary=("Review", self._review_clear_data))

    def _review_clear_data(self):
        if self._maintenance is None or self._simulation_entering:
            return
        params = {"force": False}
        operation = service.do_remove
        self._maintenance["operation"] = (operation, dict(params))
        self._maintenance["review"] = {
            "action": "remove", "operation": operation, "params": dict(params),
            "source": {"kind": "installer-host-data", "verified": True},
            "version": None, "options": {},
        }
        self._show_clear_data_review()

    def _show_clear_data_review(self):
        if self._maintenance is None:
            return
        payload = self._maintenance.get("review")
        if not isinstance(payload, dict):
            return self._prepare_clear_data()
        c = self._page_heading("utility-maintenance-review", "Review local data removal",
            "Only selected Sorane Installer files on this computer are affected. The Disc will not be changed.")
        self._text(c, "May remove: cached firmware and partial downloads, saved stock recovery images and their records, installer state, and installer-owned logs.", "Warning.TLabel")
        self._text(c, "The Sorane Installer application and unrelated files are kept. Review the selection before confirming.", "Sub.TLabel", pady=(10, 0))
        self._set_footer(back=("Cancel", self._cancel_clear_data),
                         primary=("Clear local installer data", self._start_reviewed_operation))

    def _cancel_clear_data(self):
        if self.state == RUNNING:
            return
        self._maintenance = None
        self._maintenance_result_active = False
        self._show_settings()

    def _invalidate_after_maintenance(self):
        """Discard production verification that local installer data may have changed."""
        self._pending_operation = None
        self._pending_review = None
        self._fw_install_ticket = None
        self._fw_verified = self._fw_filled = None
        self._restore_backup_exists = False
        self._restore_from_backup = None
        self._restore_why = None
        self._firmware_selection = self._restore_firmware_selection = ""
        if self._ready_cancel is not None:
            self._ready_cancel.set()
        self._ready_gen += 1
        self._ready_probe = None
        self._ready_return_diagnostics = False
        self._ready_running = self._inventory_running = False
        self._result = None
        self._failure_context = None

    def _finish_clear_data(self):
        if self.state == RUNNING:
            return
        self._maintenance = None
        self._maintenance_result_active = False
        self.state = IDLE
        self._utility_origin = "connect"
        self._utility_return = "connect"
        self._show_connect()

    def _show_diagnostics(self):
        if self._simulation_entering:
            return
        c = self._page_heading("utility-diagnostics", "Diagnostics", "Check whether this computer can see the Disc and has the installer tools it needs.")
        if self._simulation_mode:
            self._text(c, "Simulation-only session", "SimulationMode.TLabel", pady=(0, 8))
            self._text(c, "Physical device and host probes are disabled for this session.", "Sub.TLabel")
            self._set_footer(back=("Back", self._return_from_utility))
            return
        if self._ready_probe:
            rows = readiness.evaluate(self._ready_probe, "install", "", False, None)
            for row in (rows[0], rows[1], rows[3]): self._readiness_row(c, row)
        else:
            self._text(c, "No readiness check has been run yet.", "Sub.TLabel", pady=(0, 12))
        self._text(c, "This check is read-only. It never starts an installation.", "Sub.TLabel", pady=(8, 0))
        self._set_footer(back=("Back", self._return_from_utility), primary=("Run diagnostics", self._run_diagnostics))

    def _run_diagnostics(self):
        if self._simulation_entering:
            return
        if self._simulation_mode or self._simulation_only:
            self._show_diagnostics()
            return
        self._ready_return_diagnostics = True
        self._show_readiness(checking=True)
        self._ready_start()

    def _return_from_utility(self):
        if self._simulation_entering:
            return
        if self._simulation_mode or self._simulation_only:
            self._utility_history.clear()
            self._render_route(self._utility_origin)
            return
        self._utility_history.clear()
        self._render_route(self._utility_origin)

    def _render_readiness(self):
        if self._simulation_entering:
            return
        if self._simulation_mode or self._simulation_only:
            return self._show_simulated_readiness()
        return self._show_readiness(False)

    def _render_route(self, route):
        if self._simulation_entering and route != "utility-dry-run":
            return
        pages = {"welcome": self._render_welcome, "connect": self._show_connect,
                 "readiness": self._render_readiness, "action": self._show_actions,
                 "prepare": self._show_prepare, "review": self._show_review,
                 "progress": self._render_progress, "result": self._render_result,
                 "utility-settings": self._show_settings, "utility-diagnostics": self._show_diagnostics,
                 "utility-dry-run": self._show_dry_run_selector}
        return pages.get(route, self._render_welcome)()

    def _go_back(self):
        if self._simulation_entering or self.state == RUNNING or self.flashing or self._recovery_locked: return
        if self._maintenance_result_active:
            self._finish_clear_data()
        elif self._maintenance is not None and self._page.startswith("utility-maintenance-"):
            self._cancel_clear_data()
        elif self._page.startswith("utility-"): self._return_from_utility()
        elif self._page == "connect": self._render_welcome()
        elif self._page == "readiness": self._show_connect()
        elif self._page == "action": self._render_readiness()
        elif self._page == "prepare": self._show_actions()
        elif self._page == "review": self._show_prepare()
        elif self._page == "result": self._back_to_start()

    def _shortcut_back(self, _event=None):
        self._go_back()
        return "break"

    def _apply_theme_preference(self):
        preference = self.theme_choice.get() if getattr(self, "theme_choice", None) else "Follow System"
        mode = gui_theme.system_mode() if preference == "Follow System" else preference.lower()
        gui_theme.apply(self.root, self.fonts, mode)
        self._applied_theme_mode = mode
        from diskos_installer import gui as gui_module
        gui_module.ACCENT, gui_module.BG, gui_module.FG, gui_module.SUBFG = (gui_theme.ACCENT, gui_theme.BG, gui_theme.TEXT, gui_theme.SECONDARY)
        gui_module.PANEL, gui_module.WARN, gui_module.OKC, gui_module.ERRC = (gui_theme.PANEL, gui_theme.WARN, gui_theme.OK, gui_theme.ERR)
        if hasattr(self, "page_host"):
            self.page_canvas.configure(background=gui_theme.BG)
            if self.log is not None and self.log.winfo_exists():
                gui_theme.style_log(self.log)
                for _line, colour in self._log_lines:
                    if colour:
                        current = gui_theme.ERR if colour in ("#a93c3c", "#f09b9b") else \
                                  gui_theme.WARN if colour in ("#8a5b13", "#e9bd73") else \
                                  gui_theme.OK if colour in ("#286b50", "#86c7a8") else colour
                        self.log.tag_configure("status_" + colour.lstrip("#"), foreground=current)
            self._resize_wraps()

    def _ready_render(self):
        return

    def _ready_start(self):
        if self._simulation_entering or self._simulation_mode or self._simulation_only:
            return
        return super()._ready_start()

    def _fw_cancel(self):
        if self._simulation_entering:
            return
        if self._simulation_mode or self._simulation_only:
            return self._simulation_blocked("Firmware work is unavailable in Dry Run.")
        return super()._fw_cancel()

    def _fw_get_click(self):
        if self._simulation_entering:
            return False
        if self._simulation_mode or self._simulation_only:
            return self._simulation_blocked("Firmware downloads are unavailable in Dry Run.")
        return super()._fw_get_click()

    def _fw_scan_click(self):
        if self._simulation_entering:
            return False
        if self._simulation_mode or self._simulation_only:
            return self._simulation_blocked("Checking Downloads is unavailable in Dry Run.")
        return super()._fw_scan_click()

    def _fw_open_page(self):
        if self._simulation_entering:
            return False
        if self._simulation_mode or self._simulation_only:
            return self._simulation_blocked("Opening a firmware download page is unavailable in Dry Run.")
        return super()._fw_open_page()

    def _fw_manual(self, then_install=False):
        if self._simulation_entering:
            return False
        if self._simulation_mode or self._simulation_only:
            return self._simulation_blocked("Firmware file access is unavailable in Dry Run.")
        return super()._fw_manual(then_install)

    def _fw_scan_now(self, version, ctx):
        if self._simulation_entering or self._simulation_mode or self._simulation_only:
            return None
        return super()._fw_scan_now(version, ctx)

    def _pick_firmware(self):
        if self._simulation_entering:
            return False
        if self._simulation_mode or self._simulation_only:
            return self._simulation_blocked("Choosing a firmware file is unavailable in Dry Run.")
        return super()._pick_firmware()

    def _simulation_blocked(self, message):
        if getattr(self, "page_column", None) is not None:
            self._text(self.page_column, message, "Warning.TLabel", pady=(8, 0))
        return False

    def _ready_apply(self, payload):
        if self._simulation_entering or self._simulation_mode or self._simulation_only: return
        if payload["gen"] != self._ready_gen: return
        cancelled = self._ready_cancel is not None and self._ready_cancel.is_set()
        self._ready_running = self._inventory_running = False
        self._ready_cancel = None
        self._ready_worker = None
        if cancelled or self._closing or self.state == RUNNING or payload["probe"] is None: return
        self._ready_probe = payload["probe"]
        return_diagnostics = getattr(self, "_ready_return_diagnostics", False)
        self._ready_return_diagnostics = False
        if return_diagnostics and self._page == "readiness":
            self._show_diagnostics()
        elif self._page == "readiness":
            self._show_readiness(False)

    def _on_ready_refresh(self):
        if self.state == RUNNING or self._simulation_mode: return
        self._show_readiness(checking=True)
        self._ready_start()

    def _refresh_state_labels(self):
        return

    def _set_mode(self, mode):
        self._pending_operation = None
        self._pending_review = None
        if self._fw_busy: self._fw_stop()
        self._fw_install_ticket = self._fw_verified = None
        self._selected_action = "restore" if mode == "restore" else "install"
        self.mode.set(mode)
        self._show_prepare()

    def _choose_update(self):
        self._pending_operation = None
        self._pending_review = None
        if self._fw_busy: self._fw_stop()
        self._fw_install_ticket = self._fw_verified = None
        self._selected_action = "update"
        self.mode.set("install")
        self._show_prepare()


    def _show_simulated_readiness(self):
        if self._simulation_entering:
            return
        c = self._page_heading("readiness", "Readiness check", "This step uses fixture results only. It does not inspect your computer or connect to USB.")
        scenario = self._scenario_info()
        if scenario and scenario[0] == "disconnected":
            self._text(c, "Disc connection - Not connected in this scenario", "Warning.TLabel", pady=(8, 8))
        elif scenario and scenario[0] == "missing-tool":
            self._text(c, "Installer requirements - A required tool is missing in this scenario", "Warning.TLabel", pady=(8, 8))
        else:
            self._text(c, "Connection and installer checks - Simulated", "Success.TLabel", pady=(8, 8))
        self._text(c, "Sorane will stop at the fixture's expected point and explain the result.", "Sub.TLabel")
        self._set_footer(back=("Back", self._show_connect), primary=("Choose an action", self._show_actions))

    def _launch(self, function, params):
        if self._simulation_entering:
            return False
        if self._simulation_mode or self._simulation_only:
            selected = self._scenario_info()
            if (function is not _run_simulation_operation or not isinstance(params, dict)
                    or params.get("fixture") not in {s[1] for s in self.SCENARIOS}
                    or selected is None or params.get("fixture") != selected[0]):
                self._pending_operation = None
                return False
        elif function is _run_simulation_operation:
            return False
        self._render_progress()
        return super()._launch(function, params)

    def _set_controls(self, enabled):
        if not hasattr(self, "shell"): return
        state = "normal" if enabled else "disabled"
        for widget in (*self.nav_buttons, self.action_btn, self.secondary_btn, self.back_btn):
            try: widget.configure(state=state)
            except Exception: pass
        def visit(parent):
            for child in parent.winfo_children():
                if child.winfo_class() in ("TButton", "TRadiobutton", "TCheckbutton", "TEntry", "TCombobox"):
                    try: child.configure(state=state)
                    except Exception: pass
                visit(child)
        visit(self.page_host)
        if self.ota_cb is not None and not self.ota_key: self.ota_cb.state(["disabled"])
        self._update_mode_badge()

    def _sync_progress(self):
        return

    def _clear_finish_extra(self):
        self._log_lines = []
        self._details_open = False

    def _enter_run_view(self):
        self._render_progress()

    def _leave_run_view(self):
        self._render_route("action")

    def _render_progress(self):
        if self._simulation_entering:
            return
        operation = "Clearing local installer data" if self._maintenance is not None else {
            "install": "Installing Sorane", "update": "Updating Sorane",
            "restore": "Restoring stock firmware"}.get(self._selected_action, "Preparing installation")
        c = self._page_heading("progress", operation,
            "Sorane checks each step and tells you when it is safe to disconnect.")
        self._progress_title = self._progress_title or "Preparing installation"
        self.phase_lbl = ttk.Label(c, text=self._progress_title, style="Section.TLabel", wraplength=self._wrap_width())
        self.phase_lbl.pack(anchor="w", pady=(9, 6))
        self.phase_lbl._auto_wrap = True
        self.status_lbl = ttk.Label(c, text=self._progress_status, style="Sub.TLabel", wraplength=self._wrap_width(), justify="left")
        self.status_lbl.pack(anchor="w", pady=(0, 11))
        self.status_lbl._auto_wrap = True
        self.bar = ttk.Progressbar(c, style="Sorane.Horizontal.TProgressbar", mode=self._progress_mode,
                                   maximum=self._progress_maximum, value=self._progress_value)
        self.bar.pack(fill="x", pady=(0, 6))
        if self._progress_mode == "indeterminate": self.bar.start(12)
        self.elapsed_lbl = ttk.Label(c, text=self._progress_elapsed, style="Sub.TLabel")
        self.elapsed_lbl.pack(anchor="w", pady=(0, 10))
        self.warn_banner = ttk.Label(c, text="Keep the Disc connected while Sorane writes.", style="Warning.TLabel",
                                     wraplength=self._wrap_width())
        self.lock_lbl = ttk.Label(c, text="Keep this computer awake. Do not close Sorane until the write is checked.",
                                  style="Sub.TLabel", wraplength=self._wrap_width(), justify="left")
        for widget in (self.warn_banner, self.lock_lbl): widget._auto_wrap = True
        if self._flash_note_visible: self._show_flash_ui()
        if self._simulation_mode:
            self._text(c, "SIMULATION ONLY | Fixture progress. No Disc was accessed or changed.",
                       "SimulationMode.TLabel", pady=(8, 0))
        self._build_details(c)
        self._set_footer()

    def _build_details(self, parent):
        row = ttk.Frame(parent, style="TFrame")
        row.pack(fill="x", pady=(16, 4))
        self.details_btn = ttk.Button(row, text="Hide details" if self._details_open else "Show details",
                                      style="Utility.TButton", command=self._toggle_details)
        self.details_btn.pack(anchor="w")
        self.logwrap = ttk.Frame(parent, style="TFrame")
        self.log = self._new_log(self.logwrap)
        if self._details_open: self.logwrap.pack(fill="both", expand=True, pady=(4, 0))

    def _new_log(self, parent):
        row = ttk.Frame(parent, style="TFrame")
        row.pack(fill="both", expand=True)
        widget = tk.Text(row, height=6, wrap="word", relief="flat", font=self.f_mono,
                         borderwidth=0, padx=10, pady=8, undo=False)
        gui_theme.style_log(widget)
        widget.pack(side="left", fill="both", expand=True)
        scroll = ttk.Scrollbar(row, orient="vertical", command=widget.yview)
        scroll.pack(side="right", fill="y")
        widget.configure(yscrollcommand=scroll.set, state="normal")
        for line, colour in self._log_lines: self._insert_log(widget, line, colour)
        widget.see("end")
        widget.configure(state="disabled")
        return widget

    @staticmethod
    def _insert_log(widget, line, colour=None):
        if colour:
            tag = "status_" + colour.lstrip("#")
            widget.tag_configure(tag, foreground=colour)
            widget.insert("end", line + "\n", (tag,))
        else:
            widget.insert("end", line + "\n")

    def _log(self, line, color=None):
        self._log_lines.append((str(line), color))
        if len(self._log_lines) > 500: self._log_lines = self._log_lines[-400:]
        widget = getattr(self, "log", None)
        try:
            if widget is not None and widget.winfo_exists():
                widget.configure(state="normal")
                self._insert_log(widget, str(line), color)
                widget.see("end")
                widget.configure(state="disabled")
        except Exception: pass

    def _toggle_details(self, show=None):
        self._details_open = not self._details_open if show is None else bool(show)
        if self.details_btn is None or self.logwrap is None: return
        self.details_btn.configure(text="Hide details" if self._details_open else "Show details")
        self.logwrap.pack(fill="both", expand=True, pady=(4, 0)) if self._details_open else self.logwrap.pack_forget()

    def _show_flash_ui(self):
        self._flash_note_visible = True
        if self.warn_banner is not None and not self.warn_banner.winfo_manager():
            self.warn_banner.pack(anchor="w", pady=(8, 5), before=self.details_btn.master)
            self.lock_lbl.pack(anchor="w", pady=(0, 7), before=self.details_btn.master)

    def _hide_flash_ui(self):
        self._flash_note_visible = False
        for widget in (self.warn_banner, self.lock_lbl):
            if widget is not None:
                try: widget.pack_forget()
                except Exception: pass

    def _handle_event(self, kind, payload):
        if kind == "driver_inventory":
            if payload.get("gen") == self._ready_gen and not self._closing:
                self._driver_inventory_text = payload.get("text", "")
            return
        if kind == "driver_done":
            self._driver_running = False
            self.state = IDLE
            self._set_controls(True)
            self._show_readiness(False)
            self._text(self.page_column, payload.get("message", "USB setup finished."), "Sub.TLabel", pady=(8, 0))
            return
        return super()._handle_event(kind, payload)

    def _on_driver_setup(self):
        if self._simulation_entering or self.state == RUNNING or self._simulation_mode: return
        self._enter_run_view()
        return super()._on_driver_setup()

    def _present(self, kind, chip, title, body=None, card=None, panel=None, note=None, back=False):
        self._result = {"kind": kind, "chip": chip, "title": title, "body": body,
                        "card": card, "panel": panel, "note": note, "back": back}
        self._render_result()

    def _render_result(self):
        result = self._result
        c = self._page_heading("result", result["title"], result.get("body") or "")
        style = {"ok": "Success.TLabel", "warn": "Warning.TLabel", "err": "Error.TLabel"}.get(result["kind"], "Section.TLabel")
        ttk.Label(c, text=result.get("chip", "Status"), style=style).pack(anchor="w", pady=(0, 8))
        if result.get("panel"):
            heading, message, tone = result["panel"]
            ttk.Label(c, text=heading, style="Section.TLabel").pack(anchor="w", pady=(11, 4))
            self._text(c, message, "Error.TLabel" if tone == "err" else "Warning.TLabel")
        if result.get("card"):
            heading, message = result["card"]
            ttk.Label(c, text=heading, style="Section.TLabel").pack(anchor="w", pady=(11, 4))
            self._text(c, message, "TLabel")
        if result.get("note"): self._text(c, result["note"], "Sub.TLabel", pady=(9, 0))
        self._build_details(c)
        back = None
        primary = None
        if self._maintenance_result_active:
            back = ("Back to Settings", self._finish_clear_data)
        elif self._recovery_locked:
            primary = ("Close Sorane - keep Disc connected", self._close_with_recovery_guidance)
        elif self._simulation_mode:
            back = ("Try another scenario", self._show_dry_run_selector)
            primary = ("Close", self._on_close)
        elif result.get("back"):
            back = ("Back to preparation", self._back_to_start)
        else:
            primary = ("Back to actions", self._back_to_start)
        self._set_footer(back=back, primary=primary)

    def _finish(self, outcome):
        if self._maintenance is not None and self._maintenance.get("running"):
            self.flashing = False
            try:
                if self.bar is not None and str(self.bar["mode"]) == "indeterminate": self.bar.stop()
            except Exception: pass
            self._hide_flash_ui()
            self._set_controls(True)
            self._maintenance["running"] = False
            self._maintenance_result_active = True
            self._invalidate_after_maintenance()
            if outcome.get("aborted"):
                self.state = IDLE
                self._present("warn", "Cancelled", "Local data removal was cancelled",
                    body="Some selected local files may already have been removed. The Disc was not changed.",
                    card=("Next step", "Return to Settings and review the installer files before trying again."))
            elif outcome.get("errors"):
                self.state = FAILED
                self._present("err", "Needs attention", "Some local data could not be removed",
                    body="Review Details before deciding whether to retry. The Disc was not changed.",
                    card=("Next step", "Return to Settings; do not delete unrelated files manually."))
            else:
                self.state = SUCCESS
                self._present("ok", "Complete", "Installer data cleared",
                    body="The selected local installer data was removed. The Disc was NOT changed.",
                    card=("What was kept", "The Sorane Installer application and unrelated files remain on this computer."),
                    note="This host-only maintenance task has no device disconnect step.")
            return
        self.flashing = False
        try:
            if self.bar is not None and str(self.bar["mode"]) == "indeterminate": self.bar.stop()
        except Exception: pass
        self._hide_flash_ui()
        self._set_controls(True)
        if outcome.get("simulated"):
            self.state = SUCCESS if outcome.get("ok") else FAILED
            if outcome.get("ok"):
                self._progress_value = self._progress_maximum = 100
                title = {"install": "Install simulation complete", "update": "Update simulation complete",
                         "restore": "Restore simulation complete"}.get(self._selected_action, "Dry Run complete")
                self._present("ok", "Simulation complete", title,
                    body="The guided workflow finished using deterministic fixtures. No Disc was accessed or changed.",
                    card=("Safe to close", "This simulation made no changes to a device or your files."))
            elif outcome.get("recovery_required"):
                self._present("err", "Recovery scenario", "The fixture stopped at an unknown write outcome",
                    body="This scenario shows the recovery guidance a real user would see. The fixture did not write to a Disc.",
                    panel=("For a real Disc", "Keep it connected and the computer awake for at least 25 minutes after an unknown result. Do not retry or disconnect during that time.", "err"),
                    note="This is a simulation. No real recovery is required.")
            else:
                fixture_messages = {
                    "disconnected": ("No Disc was found", "This scenario could not find a Disc in recovery mode.",
                                    "Connect the Disc in recovery mode, then run Readiness Check again.", "warn"),
                    "firmware-mismatch": ("This firmware is not supported", "The selected firmware does not match a supported Disc version.",
                                           "Check the Disc firmware version and choose the matching official firmware.", "err"),
                    "corrupt-firmware": ("Firmware verification failed", "The firmware fixture did not match its expected checksum.",
                                         "Download the official firmware again, then let Sorane verify it before continuing.", "err"),
                    "missing-tool": ("A required installer tool is unavailable", "This computer is missing a tool Sorane needs for this task.",
                                     "Install the required tool and run Diagnostics before trying again.", "err"),
                    "invalid-backup": ("The saved backup cannot be restored", "Sorane could not verify the recovery backup in this scenario.",
                                       "Choose verified official stock firmware or create a valid backup first.", "err"),
                    "disconnect-before-write": ("The Disc disconnected before writing", "The connection was lost before any device write began.",
                                                "Reconnect the Disc in recovery mode and check readiness again.", "warn"),
                    "cancelled": ("Simulation cancelled before writing", "The task stopped before its simulated write step.",
                                  "You can safely close this simulation or start it again.", "warn"),
                }
                key = outcome.get("scenario", "")
                title, body, next_step, tone = fixture_messages.get(key, (
                    "Simulation stopped before writing", "The fixture stopped during a readiness or validation check.",
                    "Review the selected scenario and try again when ready.", "warn"))
                chip = "Needs attention" if tone == "err" else "No device changes"
                self._present(tone, chip, title, body=body,
                    card=("What to do next", next_step),
                    note="Simulation only. No hardware was accessed and no real writes were possible.", back=True)
            return
        if outcome.get("aborted"):
            self.state = IDLE
            self._present("warn", "Cancelled", "The operation was cancelled before writing",
                body="The Disc was not changed. You can safely disconnect it or return to preparation.",
                card=("Next step", "Review the source and try again when you are ready."), back=True)
        elif outcome.get("errors"):
            self.state = FAILED
            self._present("err", "Needs attention", "The installer finished with a problem",
                body="Some installer data could not be removed. Review Details before trying again.", back=True)
        else:
            self.state = SUCCESS
            title = {"install": "Sorane is installed", "update": "Sorane is updated",
                     "restore": "Stock firmware is restored", "remove": "Installer data is cleared"}.get(self._selected_action, "Installation complete")
            if self._selected_action == "remove":
                self._present("ok", "Complete", "Installer data cleared",
                    body="The selected local installer data was removed. The Disc was NOT changed.",
                    card=("What was kept", "The Sorane Installer application and unrelated files remain on this computer."),
                    note="This host-only maintenance task has no device disconnect step.")
            else:
                self._present("ok", "Complete", title,
                    body="The installer checked the result successfully. The Disc has changed.",
                    card=("Safe to disconnect", "You can disconnect the USB cable and restart the Disc."))
        self._refresh_state_labels()

    def _fail(self, message, info=None):
        if self._maintenance is not None and self._maintenance.get("running"):
            self.flashing = False
            try:
                if self.bar is not None: self.bar.stop()
            except Exception: pass
            self._hide_flash_ui()
            self.state = FAILED
            self._set_controls(True)
            self._maintenance["running"] = False
            self._maintenance_result_active = True
            self._invalidate_after_maintenance()
            self._log("ERROR " + message, gui_theme.ERR)
            self._present("err", "Needs attention", "Local data removal could not finish",
                body="Some selected local files may already have been removed. Review Details before retrying. The Disc was not changed.",
                card=("Next step", "Return to Settings and keep any recovery backup or logs you may need."),
                back=True)
            return
        was_flashing = self.flashing
        self.flashing = False
        try:
            if self.bar is not None: self.bar.stop()
        except Exception: pass
        self._hide_flash_ui()
        self.state = FAILED
        self._set_controls(True)
        error = error_info(message, info, flashing=was_flashing)
        code = error.get("code")
        self._log("ERROR " + message, gui_theme.ERR)
        if error["unknown"]:
            self._recovery_locked = True
            self._present("err", f"Error {code}" if code else "Recovery required",
                "We could not verify whether the write finished",
                body="The Disc may have changed. Keep it connected and leave this computer awake while you follow the recovery wait.",
                panel=("What to do now", "Keep the Disc powered and connected and keep this computer awake for at least 25 minutes after this error. Do not retry or disconnect during the wait. Afterward, power-cycle. If it will not boot, use mask-ROM recovery with the complete matching stock backup; never guess a write location or bypass a refusal.", "err"),
                note="Closing Sorane does not stop a device write. Elapsed time alone does not prove the Disc is safe; follow RECOVERY.txt for the full procedure.")
            return
        title = "The install could not continue" if self._selected_action in ("install", "update") else \
                "The restore could not continue" if self._selected_action == "restore" else "The action could not continue"
        panel = ("What to do next", display_sentence(error["action"]), "warn") if error.get("action") else None
        note = ("The Disc was not changed and it is safe to disconnect." if error["nothing_written"] else
                "Keep the Disc connected until you have followed the recovery guidance.")
        self._present("err", f"Error {code}" if code else "Needs attention", title,
                      body=display_sentence(error["message"]), panel=panel, note=note, back=True)

    def _back_to_start(self):
        if self.state == RUNNING or self.flashing or self._recovery_locked: return
        if self._maintenance_result_active:
            self._finish_clear_data()
            return
        self.state = IDLE
        self._pending_operation = None
        self._details_open = False
        self._progress_value = 0
        self._progress_status = ""
        self._render_route("prepare" if self._result.get("kind") == "err" else "action")

    def _tick_elapsed(self):
        if self.state == RUNNING and self.start_time and self.elapsed_lbl is not None:
            self._progress_elapsed = self._timing_text(time.monotonic())
            self.elapsed_lbl.configure(text=self._progress_elapsed)
        self.root.after(1000, self._tick_elapsed)

    def _on_close(self):
        if self._maintenance is not None and self._maintenance.get("running"):
            from tkinter import messagebox
            messagebox.showwarning("Clear Installer Data", "Wait for local installer data removal to finish before closing Sorane.")
            return
        if self._recovery_locked:
            return self._close_with_recovery_guidance()
        return super()._on_close()

    def _close_with_recovery_guidance(self):
        from tkinter import messagebox
        if messagebox.askokcancel("Recovery required",
                "The write result is unknown. You may close Sorane, but keep the Disc powered and connected and keep this computer awake for at least 25 minutes after the error. Do not retry or disconnect during that wait. Afterward, follow RECOVERY.txt. Elapsed time alone does not prove the Disc is safe.",
                icon="warning"):
            self._closing = True
            self._fw_stop()
            if self._ready_cancel is not None: self._ready_cancel.set()
            self._cancel_after_callbacks()
            self.root.destroy()
