use std::path::PathBuf;
use std::sync::Arc;
use std::sync::mpsc::{self, Receiver, TryRecvError};
use std::time::Duration;

use discfw_flasher_core::gif_studio::{
    self, BudgetGrade, FitMode, OptimizeOptions, OptimizedAsset, SourceAsset, format_kib,
};
use discfw_flasher_core::ssh::{self, client::PasswordSource};
use slint::{ComponentHandle, Image as SlintImage, Rgba8Pixel, SharedPixelBuffer, Timer, TimerMode};

use super::{App, AppWindow, CompanionOutput, Flasher, Screen, Tone, handler};

enum GifJob {
    Loaded {
        seq: u64,
        suggested_name: String,
        result: discfw_flasher_core::Result<(SourceAsset, OptimizedAsset)>,
    },
    Optimized {
        seq: u64,
        result: discfw_flasher_core::Result<OptimizedAsset>,
    },
}

pub(super) struct GifStudio {
    source: Option<Arc<SourceAsset>>,
    opts: OptimizeOptions,
    filename: String,
    optimized: Option<OptimizedAsset>,
    preview_frames: Vec<SlintImage>,
    frame_index: usize,
    playing: bool,
    show_clock: bool,
    pub(super) dialog_open: bool,
    job: Option<Receiver<GifJob>>,
    job_seq: u64,
    anim_timer: Timer,
}

impl GifStudio {
    pub(super) fn new() -> Self {
        Self {
            source: None,
            opts: OptimizeOptions::default(),
            filename: "custom-cover.gif".into(),
            optimized: None,
            preview_frames: Vec::new(),
            frame_index: 0,
            playing: true,
            show_clock: false,
            dialog_open: false,
            job: None,
            job_seq: 0,
            anim_timer: Timer::default(),
        }
    }

    pub(super) fn busy(&self) -> bool {
        self.job.is_some()
    }

    pub(super) fn stop_timer(&self) {
        self.anim_timer.stop();
    }

    pub(super) fn should_animate(&self, screen: Screen, companion_running: bool) -> bool {
        screen == Screen::GifStudio
            && self.playing
            && !companion_running
            && !self.dialog_open
            && self.preview_frames.len() > 1
    }

    fn current_delay_ms(&self) -> u64 {
        self.optimized
            .as_ref()
            .and_then(|o| o.frames.get(self.frame_index))
            .map(|f| u64::from(f.delay_ms.max(gif_studio::DISC_MIN_DELAY_MS)))
            .unwrap_or(100)
    }

    fn schedule_next_tick(&self, ui: &AppWindow, app: &App) {
        let delay = Duration::from_millis(self.current_delay_ms());
        let (weak, app) = (ui.as_weak(), app.clone());
        self.anim_timer.start(TimerMode::SingleShot, delay, move || {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if !fl.gif_studio.should_animate(fl.screen, fl.companion_running) {
                fl.gif_studio.stop_timer();
                return;
            }
            let count = fl.gif_studio.preview_frames.len();
            if count > 1 {
                fl.gif_studio.frame_index = (fl.gif_studio.frame_index + 1) % count;
                fl.gif_studio.sync_frame_only(&ui);
                fl.gif_studio.schedule_next_tick(&ui, &app);
            } else {
                fl.gif_studio.stop_timer();
            }
        });
    }

    pub(super) fn update_timer(&self, ui: &AppWindow, app: &App, screen: Screen, companion_running: bool) {
        if self.should_animate(screen, companion_running) {
            if !self.anim_timer.running() {
                self.schedule_next_tick(ui, app);
            }
        } else {
            self.stop_timer();
        }
    }

    pub(super) fn load_file(&mut self, path: PathBuf) {
        self.stop_timer();
        self.job_seq = self.job_seq.wrapping_add(1);
        let seq = self.job_seq;
        let suggested_name = gif_studio::suggest_gif_filename(&path);
        let opts = self.opts.clone();
        let (tx, rx) = mpsc::channel();
        self.job = Some(rx);
        std::thread::spawn(move || {
            let result = (|| {
                let src = gif_studio::inspect_source_file(&path)?;
                let opt = gif_studio::optimize_asset(&src, &opts)?;
                Ok((src, opt))
            })();
            let _ = tx.send(GifJob::Loaded {
                seq,
                suggested_name,
                result,
            });
        });
    }

    fn reoptimize(&mut self) {
        let Some(source) = self.source.clone() else {
            return;
        };
        self.stop_timer();
        self.job_seq = self.job_seq.wrapping_add(1);
        let seq = self.job_seq;
        let opts = self.opts.clone();
        let (tx, rx) = mpsc::channel();
        self.job = Some(rx);
        std::thread::spawn(move || {
            let result = gif_studio::optimize_asset(&source, &opts);
            let _ = tx.send(GifJob::Optimized { seq, result });
        });
    }

    pub(super) fn tick(&mut self, note: &mut Option<(String, Tone)>) -> bool {
        let Some(rx) = &self.job else {
            return false;
        };
        let msg = match rx.try_recv() {
            Ok(msg) => msg,
            Err(TryRecvError::Empty) => return false,
            Err(TryRecvError::Disconnected) => {
                self.job = None;
                *note = Some(("GIF optimization worker stopped unexpectedly.".into(), Tone::Danger));
                return true;
            }
        };
        self.job = None;
        match msg {
            GifJob::Loaded {
                seq,
                suggested_name,
                result,
            } => {
                if seq != self.job_seq {
                    return true;
                }
                match result {
                    Ok((src, opt)) => {
                        self.source = Some(Arc::new(src));
                        self.filename = suggested_name;
                        self.apply_optimized(opt);
                        *note = None;
                    }
                    Err(e) => {
                        *note = Some((e.to_string(), Tone::Danger));
                    }
                }
            }
            GifJob::Optimized { seq, result } => {
                if seq != self.job_seq {
                    return true;
                }
                match result {
                    Ok(opt) => {
                        self.apply_optimized(opt);
                        *note = None;
                    }
                    Err(e) => {
                        *note = Some((e.to_string(), Tone::Danger));
                    }
                }
            }
        }
        true
    }

    fn apply_optimized(&mut self, opt: OptimizedAsset) {
        self.preview_frames = opt
            .frames
            .iter()
            .map(|frame| {
                let buf = SharedPixelBuffer::<Rgba8Pixel>::clone_from_slice(
                    &frame.rgba,
                    frame.width,
                    frame.height,
                );
                SlintImage::from_rgba8(buf)
            })
            .collect();
        self.frame_index = 0;
        self.playing = opt.frames.len() > 1;
        self.optimized = Some(opt);
    }

    fn validation_problem(&self) -> Option<String> {
        let Some(opt) = &self.optimized else {
            return None;
        };
        if let Err(e) = gif_studio::validate_gif_filename(&self.filename) {
            return Some(e.to_string());
        }
        if opt.grade == BudgetGrade::Red {
            return Some(opt.status_summary.clone());
        }
        None
    }

    pub(super) fn status(&self, host: &str) -> (String, Tone, bool) {
        if self.busy() {
            return ("Optimizing GIF for Disc 360×360…".into(), Tone::Muted, false);
        }
        if self.optimized.is_none() {
            return ("Choose a GIF, PNG, or JPEG file to begin.".into(), Tone::Muted, false);
        }
        if let Some(problem) = self.validation_problem() {
            return (problem, Tone::Warn, false);
        }
        if host.trim().is_empty() {
            return (
                "Enter the Disc Wi-Fi address (or click Scan) to send to /media/sd/CustomCover/.".into(),
                Tone::Muted,
                false,
            );
        }
        match ssh::parse_host(host) {
            Ok(_) => (
                format!(
                    "Ready to upload {} to {}/ on {}.",
                    self.filename,
                    gif_studio::REMOTE_CUSTOM_COVER_DIR,
                    host.trim()
                ),
                Tone::Ok,
                true,
            ),
            Err(e) => (e.to_string(), Tone::Danger, false),
        }
    }

    fn frame_info_text(&self) -> String {
        let Some(opt) = &self.optimized else {
            return "No frames".into();
        };
        if opt.frames.len() <= 1 {
            return format!("Static · {}×{}", opt.width, opt.height);
        }
        let delay = opt
            .frames
            .get(self.frame_index)
            .map(|f| f.delay_ms)
            .unwrap_or(0);
        format!(
            "Frame {}/{} · {} ms ({:.1} fps)",
            self.frame_index + 1,
            opt.frames.len(),
            delay,
            opt.effective_fps
        )
    }

    fn sync_frame_only(&self, ui: &AppWindow) {
        if let Some(img) = self.preview_frames.get(self.frame_index) {
            ui.set_gif_preview_frame(img.clone());
        }
        ui.set_gif_frame_index(self.frame_index as i32);
        ui.set_gif_frame_info(self.frame_info_text().into());
    }

    pub(super) fn sync(&self, ui: &AppWindow, host: &str) {
        if ui.get_gif_filename().as_str() != self.filename {
            ui.set_gif_filename(self.filename.as_str().into());
        }
        ui.set_gif_fit_cover(self.opts.fit_mode == FitMode::Cover);
        ui.set_gif_target_side(self.opts.target_side as i32);
        ui.set_gif_max_frames(self.opts.max_frames as i32);
        ui.set_gif_palette_colors(self.opts.max_colors as i32);
        ui.set_gif_auto_budget(self.opts.auto_scale_to_budget);
        ui.set_gif_show_clock(self.show_clock);
        ui.set_gif_busy(self.busy());
        ui.set_gif_dialog(self.dialog_open);
        ui.set_gif_playing(self.playing);
        ui.set_gif_source_summary(
            self.source
                .as_ref()
                .map(|s| s.describe())
                .unwrap_or_default()
                .into(),
        );

        if let Some(opt) = &self.optimized {
            ui.set_gif_has_image(true);
            if let Some(img) = self.preview_frames.get(self.frame_index) {
                ui.set_gif_preview_frame(img.clone());
            } else {
                ui.set_gif_preview_frame(SlintImage::default());
            }
            ui.set_gif_frame_index(self.frame_index as i32);
            ui.set_gif_frame_count(opt.frames.len() as i32);
            ui.set_gif_frame_info(self.frame_info_text().into());

            let (badge, tone) = match opt.grade {
                BudgetGrade::Green => (
                    format!(
                        "{} GIF · ~{} RAM",
                        format_kib(opt.gif_bytes.len()),
                        format_kib(opt.ram.total_ram_bytes)
                    ),
                    Tone::Ok,
                ),
                BudgetGrade::Amber => (
                    format!(
                        "Amber · {} GIF · ~{} RAM",
                        format_kib(opt.gif_bytes.len()),
                        format_kib(opt.ram.total_ram_bytes)
                    ),
                    Tone::Warn,
                ),
                BudgetGrade::Red => (
                    format!(
                        "Over Budget · {} GIF",
                        format_kib(opt.gif_bytes.len())
                    ),
                    Tone::Danger,
                ),
            };
            ui.set_gif_budget_badge(badge.into());
            ui.set_gif_budget_tone(tone);
            ui.set_gif_budget_detail(
                format!(
                    "{} · max frame {} / 256 KiB · worst-case w/ rotate ~{}",
                    opt.status_summary,
                    format_kib(opt.max_frame_bytes),
                    format_kib(opt.ram.worst_case_ram_bytes)
                )
                .into(),
            );
            ui.set_gif_auto_note(opt.auto_adjusted_note.as_deref().unwrap_or_default().into());
            let problem = self.validation_problem().unwrap_or_default();
            let can_export = !self.busy() && !self.dialog_open && problem.is_empty();
            let can_send = can_export && !host.trim().is_empty() && ssh::parse_host(host).is_ok();
            ui.set_gif_problem(problem.into());
            ui.set_gif_can_export(can_export);
            ui.set_gif_can_send(can_send);
        } else {
            ui.set_gif_has_image(false);
            ui.set_gif_preview_frame(SlintImage::default());
            ui.set_gif_frame_index(0);
            ui.set_gif_frame_count(0);
            ui.set_gif_frame_info("No image loaded".into());
            ui.set_gif_budget_badge("No asset".into());
            ui.set_gif_budget_tone(Tone::Muted);
            ui.set_gif_budget_detail(
                "Target: <= 360×360, <= 256 KiB/frame, <= 820 KiB Disc RAM, ~800 KiB recommended GIF."
                    .into(),
            );
            ui.set_gif_auto_note("".into());
            ui.set_gif_problem("".into());
            ui.set_gif_can_export(false);
            ui.set_gif_can_send(false);
        }
    }
}

impl Flasher {
    pub(super) fn open_gif_studio(&mut self) {
        self.reset_companion_progress();
        if self.wifi_host.trim().is_empty()
            && let Some(host) = &self.profile.host
        {
            self.wifi_host = host.clone();
        }
        self.go(Screen::GifStudio);
    }

    pub(super) fn gif_studio_locked(&self) -> bool {
        self.companion_running || self.gif_studio.busy() || self.gif_studio.dialog_open
    }

    fn start_gif_upload(&mut self) {
        if self.screen != Screen::GifStudio || self.gif_studio_locked() || !self.connect_status().2 {
            return;
        }
        let Some(opt) = &self.gif_studio.optimized else {
            return;
        };
        let filename = match gif_studio::validate_gif_filename(&self.gif_studio.filename) {
            Ok(name) => name,
            Err(e) => {
                self.note = Some((e.to_string(), Tone::Danger));
                return;
            }
        };
        let gif_bytes = opt.gif_bytes.clone();
        self.gif_studio.stop_timer();
        let (host, _) = self.record_wifi_target_to_profile();
        let (rep, mut password) = self.begin_companion_job();
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let res = gif_studio::upload_gif_over_ssh(
                &host,
                PasswordSource::Provided(password.as_deref()),
                &filename,
                &gif_bytes,
                &rep,
            );
            if let Some(p) = &mut password {
                p.clear();
            }
            let out = match res {
                Ok(uploaded) => Ok(CompanionOutput {
                    summary: uploaded.describe(),
                    descriptor: None,
                }),
                Err(e) => Err(e.to_string()),
            };
            shared.lock().unwrap().companion_finished = Some(out);
        });
    }
}

fn pick_source_dialog(ui: &AppWindow, app: &App) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        let Some(ui) = weak.upgrade() else { return };
        let mut fl = app.borrow_mut();
        if fl.screen != Screen::GifStudio || fl.gif_studio_locked() {
            return;
        }
        let dialog = rfd::AsyncFileDialog::new()
            .set_title("Choose GIF, PNG, or JPEG")
            .add_filter("GIF, PNG, or JPEG", &["gif", "png", "jpg", "jpeg"]);
        fl.gif_studio.dialog_open = true;
        fl.gif_studio.stop_timer();
        fl.sync(&ui);
        drop(fl);
        let (weak, app) = (weak.clone(), app.clone());
        let _ = slint::spawn_local(async move {
            let file = dialog.pick_file().await;
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.gif_studio.dialog_open = false;
            if let Some(file) = file {
                fl.gif_studio.load_file(file.path().to_path_buf());
            }
            fl.sync(&ui);
            fl.gif_studio
                .update_timer(&ui, &app, fl.screen, fl.companion_running);
        });
    }
}

fn export_gif_dialog(ui: &AppWindow, app: &App) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        let Some(ui) = weak.upgrade() else { return };
        let mut fl = app.borrow_mut();
        if fl.screen != Screen::GifStudio
            || fl.gif_studio_locked()
            || fl.gif_studio.optimized.is_none()
            || fl.gif_studio.validation_problem().is_some()
        {
            return;
        }
        let file_name = gif_studio::validate_gif_filename(&fl.gif_studio.filename)
            .unwrap_or_else(|_| "custom-cover.gif".into());
        let dialog = rfd::AsyncFileDialog::new()
            .set_title("Export Disc-ready GIF")
            .set_file_name(&file_name)
            .add_filter("GIF animation", &["gif"]);
        fl.gif_studio.dialog_open = true;
        fl.gif_studio.stop_timer();
        fl.sync(&ui);
        drop(fl);
        let (weak, app) = (weak.clone(), app.clone());
        let _ = slint::spawn_local(async move {
            let file = dialog.save_file().await;
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.gif_studio.dialog_open = false;
            if let Some(file) = file
                && let Some(opt) = &fl.gif_studio.optimized
            {
                let path = file.path();
                fl.note = Some(match gif_studio::save_gif_atomic(path, &opt.gif_bytes) {
                    Ok(()) => (
                        format!(
                            "Exported {} ({}).",
                            path.display(),
                            format_kib(opt.gif_bytes.len())
                        ),
                        Tone::Ok,
                    ),
                    Err(e) => (e.to_string(), Tone::Danger),
                });
            }
            fl.sync(&ui);
            fl.gif_studio
                .update_timer(&ui, &app, fl.screen, fl.companion_running);
        });
    }
}

fn gif_handler(
    ui: &AppWindow,
    app: &App,
    f: impl Fn(&mut Flasher) + 'static,
) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        let Some(ui) = weak.upgrade() else { return };
        let mut fl = app.borrow_mut();
        f(&mut fl);
        fl.sync(&ui);
        fl.gif_studio
            .update_timer(&ui, &app, fl.screen, fl.companion_running);
    }
}

pub(super) fn bind(ui: &AppWindow, app: &App) {
    ui.on_open_gif_studio(gif_handler(ui, app, Flasher::open_gif_studio));
    ui.on_gif_pick_source(pick_source_dialog(ui, app));
    ui.on_gif_export(export_gif_dialog(ui, app));
    ui.on_gif_send(gif_handler(ui, app, Flasher::start_gif_upload));

    ui.on_gif_toggle_play(gif_handler(ui, app, |fl| {
        if !fl.companion_running && fl.gif_studio.preview_frames.len() > 1 {
            fl.gif_studio.playing = !fl.gif_studio.playing;
        }
    }));

    ui.on_gif_scrub_frame({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |val| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if !fl.gif_studio_locked() && !fl.gif_studio.preview_frames.is_empty() {
                fl.gif_studio.playing = false;
                let max_idx = fl.gif_studio.preview_frames.len() - 1;
                let idx = (val.round().max(0.0) as usize).min(max_idx);
                fl.gif_studio.frame_index = idx;
                fl.gif_studio.sync_frame_only(&ui);
                ui.set_gif_playing(false);
                fl.gif_studio.stop_timer();
            }
        }
    });

    ui.on_gif_step_frame({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |delta| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if !fl.gif_studio_locked() && !fl.gif_studio.preview_frames.is_empty() {
                fl.gif_studio.playing = false;
                let len = fl.gif_studio.preview_frames.len() as isize;
                let cur = fl.gif_studio.frame_index as isize;
                let next = (cur + delta as isize).rem_euclid(len) as usize;
                fl.gif_studio.frame_index = next;
                fl.gif_studio.sync_frame_only(&ui);
                ui.set_gif_playing(false);
                fl.gif_studio.stop_timer();
            }
        }
    });

    ui.on_gif_set_fit_cover({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |cover| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if !fl.gif_studio_locked() {
                let mode = if cover { FitMode::Cover } else { FitMode::Contain };
                if fl.gif_studio.opts.fit_mode != mode {
                    fl.gif_studio.opts.fit_mode = mode;
                    fl.gif_studio.reoptimize();
                }
                fl.sync(&ui);
                fl.gif_studio
                    .update_timer(&ui, &app, fl.screen, fl.companion_running);
            }
        }
    });

    ui.on_gif_set_target_side({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |side| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            let side = (side as u32).clamp(1, gif_studio::DISC_SCREEN_SIDE);
            if !fl.gif_studio_locked() && fl.gif_studio.opts.target_side != side {
                fl.gif_studio.opts.target_side = side;
                fl.gif_studio.reoptimize();
                fl.sync(&ui);
                fl.gif_studio
                    .update_timer(&ui, &app, fl.screen, fl.companion_running);
            }
        }
    });

    ui.on_gif_set_max_frames({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |cap| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            let cap = (cap.max(1) as usize).min(gif_studio::MAX_INPUT_FRAMES);
            if !fl.gif_studio_locked() && fl.gif_studio.opts.max_frames != cap {
                fl.gif_studio.opts.max_frames = cap;
                fl.gif_studio.reoptimize();
                fl.sync(&ui);
                fl.gif_studio
                    .update_timer(&ui, &app, fl.screen, fl.companion_running);
            }
        }
    });

    ui.on_gif_set_palette_colors({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |colors| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            let colors = (colors as usize).clamp(16, 256);
            if !fl.gif_studio_locked() && fl.gif_studio.opts.max_colors != colors {
                fl.gif_studio.opts.max_colors = colors;
                fl.gif_studio.reoptimize();
                fl.sync(&ui);
                fl.gif_studio
                    .update_timer(&ui, &app, fl.screen, fl.companion_running);
            }
        }
    });

    ui.on_gif_set_auto_budget({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |auto_fit| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if !fl.gif_studio_locked() && fl.gif_studio.opts.auto_scale_to_budget != auto_fit {
                fl.gif_studio.opts.auto_scale_to_budget = auto_fit;
                fl.gif_studio.reoptimize();
                fl.sync(&ui);
                fl.gif_studio
                    .update_timer(&ui, &app, fl.screen, fl.companion_running);
            }
        }
    });

    ui.on_gif_set_show_clock({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |show| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.gif_studio.show_clock = show;
            fl.sync(&ui);
        }
    });

    ui.on_gif_filename_changed({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |name| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if !fl.gif_studio_locked() {
                fl.gif_studio.filename = name.to_string();
                fl.sync(&ui);
            }
        }
    });
}
