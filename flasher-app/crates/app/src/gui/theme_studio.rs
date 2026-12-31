use super::*;

use discfw_flasher_core::ssh::theme_studio::{
    self as studio, COLOR_KEYS, ContrastGrade, GEOMETRY_KEYS, Rgb, STARTERS, ThemeTokens,
    UploadedTheme,
};

pub(super) struct ThemeEditor {
    id: String,
    tokens: ThemeTokens,
    starter: i32,
    colors: Rc<VecModel<StudioField>>,
    geometry: Rc<VecModel<StudioField>>,
    contrast: Rc<VecModel<StudioContrast>>,
    dialog_open: bool,
    pub(super) uploaded: Option<(String, UploadedTheme)>,
}

impl ThemeEditor {
    pub(super) fn new() -> Self {
        let mut editor = Self {
            id: "my-theme".into(),
            tokens: STARTERS[0].tokens,
            starter: 1,
            colors: Rc::new(VecModel::default()),
            geometry: Rc::new(VecModel::default()),
            contrast: Rc::new(VecModel::default()),
            dialog_open: false,
            uploaded: None,
        };
        editor.refresh_fields();
        editor
    }

    fn refresh_fields(&mut self) {
        self.refresh_colors();
        self.geometry.set_vec(
            GEOMETRY_KEYS.iter().zip(self.tokens.geometry()).map(|(key, value)| StudioField {
                key: (*key).into(), value: value.to_string().into(), valid: true,
                ..Default::default()
            }).collect::<Vec<_>>(),
        );
    }

    fn refresh_colors(&mut self) {
        self.colors.set_vec(
            COLOR_KEYS.iter().zip(self.tokens.colors()).map(|(key, color)| StudioField {
                key: (*key).into(), value: color.to_string().into(),
                swatch: slint_color(color), valid: true,
            }).collect::<Vec<_>>(),
        );
        self.refresh_contrast();
    }

    fn refresh_contrast(&self) {
        self.contrast.set_vec(self.tokens.contrast_checks().map(|check| {
            let (status, tone) = match check.grade() {
                ContrastGrade::Pass => ("PASS", Tone::Ok),
                ContrastGrade::Warn => ("WARN", Tone::Warn),
                ContrastGrade::Fail => ("FAIL", Tone::Danger),
            };
            // Truncate for display so a ratio just below 4.5 never reads as passing.
            let display = (check.ratio * 100.0).floor() / 100.0;
            StudioContrast {
                pair: format!("{} on {}", check.foreground, check.background).into(),
                ratio: format!("{display:.2}:1").into(),
                status: status.into(),
                tone,
            }
        }).collect::<Vec<_>>());
    }

    fn edit_field(&mut self, geometry: bool, index: i32, value: SharedString) {
        let rows = if geometry { &self.geometry } else { &self.colors };
        let Some(mut row) = rows.row_data(index as usize) else { return };
        row.valid = self.tokens.set_field(row.key.as_str(), value.as_str()).is_ok();
        row.value = value;
        if row.valid && !geometry {
            row.swatch = slint_color(self.tokens.colors()[index as usize]);
        }
        rows.set_row_data(index as usize, row);
        if !geometry {
            self.refresh_contrast();
        }
    }

    fn select_starter(&mut self, index: i32) {
        if let Some(starter) = index.checked_sub(1).and_then(|i| STARTERS.get(i as usize)) {
            self.tokens = starter.tokens;
            self.starter = index;
            self.refresh_fields();
        }
    }

    fn fields_valid(rows: &VecModel<StudioField>) -> bool {
        rows.iter().all(|row| row.valid)
    }

    fn contrast_valid(&self) -> bool {
        self.tokens.contrast_checks().all(|check| check.grade() == ContrastGrade::Pass)
    }

    fn validation_message(&self) -> Option<&'static str> {
        if studio::validate_id(&self.id).is_err() {
            Some("Use 1–32 lowercase letters, digits, underscores, or hyphens for the theme ID.")
        } else if !Self::fields_valid(&self.colors) {
            Some("Enter colors as #RRGGBB. The preview shows each field’s last valid color.")
        } else if !Self::fields_valid(&self.geometry) {
            Some("Enter signed 32-bit decimal integers for geometry.")
        } else if !self.contrast_valid() {
            Some("Each contrast pair must reach 4.50:1 before export or upload.")
        } else {
            None
        }
    }

    pub(super) fn status(&self, host: &str) -> (String, Tone, bool) {
        if let Some(message) = self.validation_message() {
            return (message.into(), Tone::Warn, false);
        }
        if host.trim().is_empty() {
            return ("Enter the Disc’s Wi-Fi address or use Scan.".into(), Tone::Muted, false);
        }
        match ssh::parse_host(host) {
            Ok(_) => (String::new(), Tone::Muted, true),
            Err(e) => (e.to_string(), Tone::Danger, false),
        }
    }

    fn activation(&self, host: &str) -> Option<&UploadedTheme> {
        let (target, uploaded) = self.uploaded.as_ref()?;
        (target == host.trim() && uploaded.matches(&self.id, &self.tokens)).then_some(uploaded)
    }

    pub(super) fn sync_preview(&self, ui: &AppWindow) {
        let t = &self.tokens;
        ui.set_studio_preview(StudioPreview {
            bg: slint_color(t.bg), bg_grad_top: slint_color(t.bg_grad_top),
            surface: slint_color(t.surface), surface_alt: slint_color(t.surface_alt),
            border: slint_color(t.border), text_primary: slint_color(t.text_primary),
            text_muted: slint_color(t.text_muted), text_faint: slint_color(t.text_faint),
            accent: slint_color(t.accent), accent_soft: slint_color(t.accent_soft),
            on_accent: slint_color(t.on_accent), danger: slint_color(t.danger),
            warning: slint_color(t.warning), ok: slint_color(t.ok),
        });
    }

    pub(super) fn sync(&self, ui: &AppWindow, host: &str) {
        if ui.get_studio_id().as_str() != self.id {
            ui.set_studio_id(self.id.as_str().into());
        }
        ui.set_studio_starter(self.starter);
        ui.set_studio_colors(self.colors.clone().into());
        ui.set_studio_geometry(self.geometry.clone().into());
        ui.set_studio_contrast(self.contrast.clone().into());
        ui.set_studio_dark(self.tokens.is_dark);
        ui.set_studio_accent_override(self.tokens.allow_accent_override);
        ui.set_studio_dialog(self.dialog_open);
        ui.set_studio_problem(self.validation_message().unwrap_or_default().into());
        ui.set_studio_can_fix(Self::fields_valid(&self.colors) && !self.contrast_valid());
        ui.set_studio_can_activate(self.validation_message().is_none() && self.activation(host).is_some());
        self.sync_preview(ui);
    }
}

fn slint_color(Rgb([r, g, b]): Rgb) -> slint::Color {
    slint::Color::from_rgb_u8(r, g, b)
}

pub(super) fn starter_model() -> slint::ModelRc<SharedString> {
    Rc::new(VecModel::from(
        std::iter::once("Choose a starter")
            .chain(STARTERS.iter().map(|s| s.name))
            .map(SharedString::from)
            .collect::<Vec<_>>(),
    )).into()
}

impl Flasher {
    pub(super) fn open_theme_studio(&mut self) {
        self.reset_companion_progress();
        if self.wifi_host.trim().is_empty() && let Some(host) = &self.profile.host {
            self.wifi_host = host.clone();
        }
        self.go(Screen::ThemeStudio);
    }

    pub(super) fn theme_studio_locked(&self) -> bool {
        self.companion_running || self.theme_studio.dialog_open
    }

    fn start_theme_job(&mut self, activate: bool) {
        if self.screen != Screen::ThemeStudio || self.theme_studio_locked() || !self.connect_status().2 {
            return;
        }
        let host = self.wifi_host.trim().to_owned();
        let uploaded = if activate {
            let Some(receipt) = self.theme_studio.activation(&host) else { return };
            Some(receipt.clone())
        } else {
            self.theme_studio.uploaded = None;
            None
        };
        let id = self.theme_studio.id.clone();
        let tokens = self.theme_studio.tokens;
        let (rep, _) = self.begin_companion_job();
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let (result, receipt) = if let Some(uploaded) = uploaded {
                let result = studio::activate_over_ssh(&host, &uploaded, &rep).map(|outcome| {
                    match outcome {
                        studio::Activation::Applied => format!("Selected {} (SD) on {host}.", uploaded.id()),
                        studio::Activation::AlreadySelected => format!(
                            "{} (SD) is already selected on {host}. Switch to another theme and back in Settings > Display > Theme to reload its colors.",
                            uploaded.id()
                        ),
                    }
                });
                (result, None)
            } else {
                match studio::upload_over_ssh(&host, &id, &tokens, &rep) {
                    Ok(uploaded) => (Ok(format!(
                        "Verified upload to {}/{id}.theme on {host}.",
                        studio::SD_THEME_DIR
                    )), Some((host, uploaded))),
                    Err(e) => (Err(e), None),
                }
            };
            let mut sh = shared.lock().unwrap();
            sh.theme_uploaded = receipt;
            sh.companion_finished = Some(result.map(|summary| CompanionOutput {
                summary, descriptor: None,
            }).map_err(|e| e.to_string()));
        });
    }
}

fn dialog_handler(ui: &AppWindow, app: &App, save: bool) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        let Some(ui) = weak.upgrade() else { return };
        let mut fl = app.borrow_mut();
        if fl.screen != Screen::ThemeStudio || fl.theme_studio_locked()
            || (save && fl.theme_studio.validation_message().is_some())
        {
            return;
        }
        let mut dialog = rfd::AsyncFileDialog::new().add_filter("Sorane SD theme", &["theme"]);
        if save {
            dialog = dialog.set_file_name(format!("{}.theme", fl.theme_studio.id));
        }
        fl.theme_studio.dialog_open = true;
        fl.sync(&ui);
        drop(fl);
        let (app, weak) = (app.clone(), weak.clone());
        let _ = slint::spawn_local(async move {
            let file = if save { dialog.save_file().await } else { dialog.pick_file().await };
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.theme_studio.dialog_open = false;
            if let Some(file) = file {
                let path = file.path();
                let result = if save {
                    studio::export_file(path, &fl.theme_studio.tokens)
                        .map(|()| format!("Exported {}.", path.display()))
                } else {
                    studio::import_file(path).map(|(id, tokens)| {
                        fl.theme_studio.id = id;
                        fl.theme_studio.tokens = tokens;
                        fl.theme_studio.starter = 0;
                        fl.theme_studio.refresh_fields();
                        format!("Imported {}.", path.display())
                    })
                };
                fl.note = Some(match result {
                    Ok(message) => (message, Tone::Ok),
                    Err(e) => (e.to_string(), Tone::Danger),
                });
            }
            fl.sync(&ui);
        });
    }
}

pub(super) fn bind(ui: &AppWindow, app: &App) {
    ui.set_studio_starters(starter_model());
    ui.on_open_theme_studio(handler(ui, app, Flasher::open_theme_studio));
    ui.on_studio_export(dialog_handler(ui, app, true));
    ui.on_studio_import(dialog_handler(ui, app, false));
    ui.on_studio_send(handler(ui, app, |fl| fl.start_theme_job(false)));
    ui.on_studio_activate(handler(ui, app, |fl| fl.start_theme_job(true)));
    ui.on_studio_auto_fix(handler(ui, app, |fl| {
        if !fl.theme_studio_locked() && ThemeEditor::fields_valid(&fl.theme_studio.colors) {
            fl.theme_studio.tokens.auto_fix_contrast();
            fl.theme_studio.refresh_colors();
        }
    }));
    ui.on_studio_id_changed({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |id| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if !fl.theme_studio_locked() {
                fl.theme_studio.id = id.to_string();
                fl.sync(&ui);
            }
        }
    });
    ui.on_studio_starter_changed({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |index| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if !fl.theme_studio_locked() {
                fl.theme_studio.select_starter(index);
                fl.sync(&ui);
            }
        }
    });
    ui.on_studio_field_changed({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |geometry, index, value| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if !fl.theme_studio_locked() {
                fl.theme_studio.edit_field(geometry, index, value);
                fl.sync(&ui);
            }
        }
    });
    ui.on_studio_flags_changed({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |dark, override_accent| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if !fl.theme_studio_locked() {
                fl.theme_studio.tokens.is_dark = dark;
                fl.theme_studio.tokens.allow_accent_override = override_accent;
                fl.sync(&ui);
            }
        }
    });
}
