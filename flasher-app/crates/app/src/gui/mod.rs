use std::cell::RefCell;
use std::collections::VecDeque;
use std::path::PathBuf;
use std::rc::Rc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, mpsc};
use std::time::{Duration, Instant};

use discfw_flasher_core::backup::{self, BackupManifest};
use discfw_flasher_core::discovery::{self, DiscoveredDevice};
use discfw_flasher_core::eta::{self, EtaTracker};
use discfw_flasher_core::image::{self, Flavor, Image};
use discfw_flasher_core::library_doctor::{
    self, CoverResizeApplyOptions, CoverResizeOutcome, CoverResizePlan, DoctorConfig,
    DoctorReport, IssueSeverity,
};
use discfw_flasher_core::maskrom::{session, usb};
use discfw_flasher_core::platform::udev;
use discfw_flasher_core::profile::{self, Profile};
use discfw_flasher_core::release::{self, Release, StudioUpdate};
use discfw_flasher_core::serial::{console, update as usb_update};
use discfw_flasher_core::ssh::client::PasswordSource;
use discfw_flasher_core::ssh::hotreload::{self, DiscuiBinaryInfo};
use discfw_flasher_core::ssh::preset_pack::{self, PackPreview, PresetPack};
use discfw_flasher_core::ssh::settings_backup::{self, SettingsBackupManifest};
use discfw_flasher_core::ssh::sky_preset::{self, SkyPreset};
use discfw_flasher_core::ssh::sync::{self, SyncPlan, format_bytes};
use discfw_flasher_core::ssh::{self, update as wifi_update};
use discfw_flasher_core::{AFTER_FULL_WRITE, Error, Event, Reporter, stock};
use slint::{ComponentHandle, Model, SharedString, Timer, TimerMode, VecModel};
use slint::winit_030::{EventResult, WinitWindowAccessor, winit::event::WindowEvent};

slint::include_modules!();
mod gif_studio;
mod theme_studio;

mod fixer;

const LOG_LINES: usize = 2000;
const SCAN_EVERY: Duration = Duration::from_millis(700);

struct Scan {
    maskrom: usize,
    speed: String,
    ports: Vec<String>,
    #[cfg(windows)]
    driver: discfw_flasher_core::platform::winusb::DriverState,
}

fn scan() -> Scan {
    let devs = usb::devices();
    Scan {
        maskrom: devs.len(),
        speed: devs.first().map(usb::describe).unwrap_or_default(),
        ports: console::find_ports().into_iter().map(|p| p.name).collect(),
        #[cfg(windows)]
        driver: discfw_flasher_core::platform::winusb::driver_state(),
    }
}

fn spawn_scanner(wanted: Arc<AtomicBool>) -> mpsc::Receiver<Scan> {
    let (tx, rx) = mpsc::channel();
    std::thread::spawn(move || {
        loop {
            if wanted.load(Ordering::Relaxed) && tx.send(scan()).is_err() {
                return;
            }
            std::thread::sleep(SCAN_EVERY);
        }
    });
    rx
}

#[derive(Default)]
struct Shared {
    events: VecDeque<Event>,
    finished: Option<Result<JobOutput, (String, bool)>>,
    companion_finished: Option<Result<CompanionOutput, String>>,
    sky_active: Option<SkyPreset>,
    loaded_pack: Option<Result<(PresetPack, PathBuf), Error>>,
    pack_preview: Option<PackPreview>,
    pack_rollback: Option<(PathBuf, Option<String>)>,
    theme_uploaded: Option<(String, discfw_flasher_core::ssh::theme_studio::UploadedTheme)>,
    dropped_sync_plan: Option<Result<SyncPlan, Error>>,
    opened: Option<Result<Image, Error>>,
    inspected_backup: Option<Result<BackupManifest, Error>>,
    inspected_settings: Option<Result<SettingsBackupManifest, Error>>,
    inspected_hotreload: Option<Result<DiscuiBinaryInfo, Error>>,
    fetched: Option<Result<(Release, Image), Error>>,
    udev: Option<Result<(), String>>,
    #[cfg(windows)]
    driver: Option<Result<(), String>>,
    wifi_scan: Option<std::io::Result<Vec<DiscoveredDevice>>>,
    studio_update: Option<Result<Option<StudioUpdate>, Error>>,
    doctor_scan: Option<Result<DoctorReport, Error>>,
    doctor_resize: Option<Result<CoverResizeOutcome, Error>>,
}

#[derive(Clone)]
enum CompanionKind {
    Sync { target_dir: String },
    SettingsBackup { dir: PathBuf },
    SettingsRestore,
    HotReload { sha256: String },
    HotReloadRevert,
    PresetPackExport,
    PresetPackPreview,
    PresetPackApply,
    PresetPackRollback,
}

#[derive(Clone)]
struct PendingCompanionMeta {
    kind: CompanionKind,
    descriptor: String,
    wifi_host: String,
    wifi_label: Option<String>,
}

struct CompanionOutput {
    summary: String,
    descriptor: Option<String>,
}

#[derive(Clone)]
struct PendingJobMeta {
    action: Action,
    action_label: String,
    transport_label: String,
    descriptor: String,
    sha256: String,
    backup_dir: Option<PathBuf>,
    wifi_host: Option<String>,
    wifi_label: Option<String>,
}

struct JobOutput {
    summary: String,
    descriptor: Option<String>,
    sha256: Option<String>,
}

struct Flasher {
    screen: Screen,
    action: Action,
    source: Source,
    channel: Channel,
    update_transport: UpdateTransport,
    backup_before_update: bool,
    wifi_host: String,
    wifi_password: String,
    latest: Option<(Image, Release)>,
    file: Option<Image>,
    unverified_confirmed: bool,
    downgrade_text: String,
    stock_zip: Option<PathBuf>,
    backup_dir: Option<PathBuf>,
    backup_manifest: Option<BackupManifest>,
    restore_text: String,
    note: Option<(String, Tone)>,
    busy: bool,
    udev: udev::State,
    udev_note: Option<String>,
    maskrom: usize,
    maskrom_speed: String,
    ports: Vec<String>,
    #[cfg(windows)]
    driver: discfw_flasher_core::platform::winusb::DriverState,
    stage: String,
    progress: Option<(u64, u64)>,
    eta: EtaTracker,
    last_eta: Option<Duration>,
    log: VecDeque<String>,
    log_added: usize,
    log_model: Rc<VecModel<SharedString>>,
    started: Instant,
    reporter: Option<Reporter>,
    fetching: Option<Reporter>,
    shared: Arc<Mutex<Shared>>,
    result: Option<Result<String, (String, bool)>>,
    pending_job: Option<PendingJobMeta>,
    sync_sources: Vec<PathBuf>,
    sync_plan: Option<SyncPlan>,
    sync_remote_dir: String,
    sky_selected: usize,
    sky_active: Option<SkyPreset>,
    pack_export_name: String,
    pack_export_author: String,
    pack_export_description: String,
    loaded_pack: Option<PresetPack>,
    loaded_pack_path: Option<PathBuf>,
    builtin_pack_selected: Option<usize>,
    pack_preview: Option<PackPreview>,
    pack_preview_dirty: bool,
    pack_backup_before_apply: bool,
    pack_apply_confirmed: bool,
    last_pack_backup: Option<(PathBuf, Option<String>)>,
    theme_studio: theme_studio::ThemeEditor,
    gif_studio: gif_studio::GifStudio,
    settings_mode: SettingsMode,
    settings_dir: Option<PathBuf>,
    settings_manifest: Option<SettingsBackupManifest>,
    settings_restore_confirmed: bool,
    hotreload_binary: Option<DiscuiBinaryInfo>,
    companion_running: bool,
    companion_done: bool,
    pending_companion: Option<PendingCompanionMeta>,
    doctor_root: Option<PathBuf>,
    fixer: fixer::Fixer,
    doctor_running: bool,
    doctor_report: Option<DoctorReport>,
    doctor_resize_plan: Option<CoverResizePlan>,
    doctor_category: DoctorCategory,
    doctor_resize_confirmed: bool,
    doctor_action_note: Option<(String, Tone)>,
    doctor_items_dirty: bool,
    profile: Profile,
    profile_path: Option<PathBuf>,
    profile_dirty: bool,
    wifi_scanning: bool,
    wifi_scan_status: String,
    update_checking: bool,
    update_is_auto: bool,
    update_status: String,
    update_tone: Tone,
    update_release_url: Option<String>,
    update_toast_visible: bool,
    update_toast_version: String,
    discovered_devices: Vec<DiscoveredDevice>,
    discovered_dirty: bool,
    log_copied: bool,
    scans: mpsc::Receiver<Scan>,
    scan_wanted: Arc<AtomicBool>,
    clipboard: Option<arboard::Clipboard>,
}

impl Flasher {
    fn new(log_model: Rc<VecModel<SharedString>>) -> Self {
        let profile_path = profile::default_path().ok();
        let profile = profile_path
            .as_deref()
            .and_then(|p| Profile::load_from(p).ok())
            .unwrap_or_default();
        Self::new_with_profile(log_model, profile, profile_path)
    }

    fn new_with_profile(
        log_model: Rc<VecModel<SharedString>>,
        profile: Profile,
        profile_path: Option<PathBuf>,
    ) -> Self {
        let scan_wanted = Arc::new(AtomicBool::new(true));
        let initial_host = profile.host.clone().unwrap_or_default();
        Flasher {
            screen: Screen::Home,
            action: Action::Install,
            source: Source::Latest,
            channel: Channel::Stable,
            update_transport: UpdateTransport::Usb,
            backup_before_update: false,
            wifi_host: initial_host,
            wifi_password: String::new(),
            latest: None,
            file: None,
            unverified_confirmed: false,
            downgrade_text: String::new(),
            stock_zip: None,
            backup_dir: None,
            backup_manifest: None,
            restore_text: String::new(),
            note: None,
            busy: false,
            udev: udev::state(),
            udev_note: None,
            maskrom: 0,
            maskrom_speed: String::new(),
            ports: Vec::new(),
            #[cfg(windows)]
            driver: discfw_flasher_core::platform::winusb::DriverState::Absent,
            stage: String::new(),
            progress: None,
            eta: EtaTracker::new(),
            last_eta: None,
            log: VecDeque::new(),
            log_added: 0,
            log_model,
            started: Instant::now(),
            reporter: None,
            fetching: None,
            shared: Arc::default(),
            result: None,
            pending_job: None,
            sync_sources: Vec::new(),
            sync_plan: None,
            sync_remote_dir: sync::DEFAULT_REMOTE_MUSIC_DIR.into(),
            sky_selected: 0,
            sky_active: None,
            pack_export_name: "My Sorane Pack".into(),
            pack_export_author: "Sorane User".into(),
            pack_export_description: String::new(),
            loaded_pack: None,
            loaded_pack_path: None,
            builtin_pack_selected: None,
            pack_preview: None,
            pack_preview_dirty: true,
            pack_backup_before_apply: true,
            pack_apply_confirmed: false,
            last_pack_backup: None,
            theme_studio: theme_studio::ThemeEditor::new(),
            gif_studio: gif_studio::GifStudio::new(),
            settings_mode: SettingsMode::Backup,
            settings_dir: None,
            settings_manifest: None,
            settings_restore_confirmed: false,
            hotreload_binary: None,
            companion_running: false,
            companion_done: false,
            pending_companion: None,
            doctor_root: None,
            fixer: fixer::Fixer::default(),
            doctor_running: false,
            doctor_report: None,
            doctor_resize_plan: None,
            doctor_category: DoctorCategory::All,
            doctor_resize_confirmed: false,
            doctor_action_note: None,
            doctor_items_dirty: true,
            profile,
            profile_path,
            profile_dirty: true,
            wifi_scanning: false,
            wifi_scan_status: String::new(),
            update_checking: false,
            update_is_auto: false,
            update_status: String::new(),
            update_tone: Tone::Muted,
            update_release_url: None,
            update_toast_visible: false,
            update_toast_version: String::new(),
            discovered_devices: Vec::new(),
            discovered_dirty: true,
            log_copied: false,
            scans: spawn_scanner(scan_wanted.clone()),
            scan_wanted,
            clipboard: None,
        }
    }

    fn save_profile(&self) {
        if let Some(path) = &self.profile_path {
            let _ = self.profile.save_to(path);
        }
    }

    fn push_log(&mut self, line: String) {
        self.log.push_back(line);
        self.log_added += 1;
    }

    fn tick(&mut self) -> bool {
        let fixer_changed = self.fixer.tick();
        let gif_changed = self.gif_studio.tick(&mut self.note);
        let mut changed = fixer_changed || gif_changed;
        {
            let shared = self.shared.clone();
            let mut sh = shared.lock().unwrap();
            while let Some(e) = sh.events.pop_front() {
                changed = true;
                match e {
                    Event::Stage(s) => {
                        self.push_log(format!("— {s}"));
                        self.stage = s;
                        self.progress = None;
                        self.eta.reset();
                        self.last_eta = None;
                    }
                    Event::Log(s) => self.push_log(s),
                    Event::Progress { done, total } => {
                        self.progress = Some((done, total));
                        self.last_eta = self.eta.update(done, total);
                    }
                }
            }
            if let Some(r) = sh.finished.take() {
                let (ui_res, ok, desc_override, sha_override, summary_text) = match r {
                    Ok(out) => (
                        Ok(out.summary.clone()),
                        true,
                        out.descriptor,
                        out.sha256,
                        out.summary,
                    ),
                    Err((msg, written)) => (
                        Err((msg.clone(), written)),
                        false,
                        None,
                        None,
                        msg,
                    ),
                };
                if let Some(meta) = self.pending_job.take() {
                    let descriptor = desc_override.unwrap_or(meta.descriptor);
                    let sha = sha_override.unwrap_or(meta.sha256);
                    if meta.action == Action::Backup {
                        if let Some(dir) = meta.backup_dir {
                            self.profile.record_backup(&dir, &descriptor, &sha, &summary_text, ok);
                        }
                    } else {
                        self.profile.record_firmware_op(
                            &meta.action_label,
                            &meta.transport_label,
                            &descriptor,
                            &sha,
                            &summary_text,
                            ok,
                            meta.wifi_host.as_deref(),
                            meta.wifi_label.as_deref(),
                        );
                    }
                    self.profile_dirty = true;
                    self.save_profile();
                }
                self.result = Some(ui_res);
                self.reporter = None;
                self.screen = Screen::Done;
                changed = true;
            }
            if let Some(plan) = sh.dropped_sync_plan.take() {
                self.busy = false;
                match plan {
                    Ok(plan) => self.sync_plan = Some(plan),
                    Err(e) => self.note = Some((e.to_string(), Tone::Danger)),
                }
                changed = true;
            }
            if let Some(active) = sh.sky_active.take() {
                self.sky_active = Some(active);
            }
            if let Some(res) = sh.loaded_pack.take() {
                self.busy = false;
                match res {
                    Ok((pack, path)) => {
                        self.loaded_pack = Some(pack);
                        self.loaded_pack_path = Some(path);
                        self.builtin_pack_selected = None;
                        self.pack_preview = None;
                        self.pack_preview_dirty = true;
                        self.pack_apply_confirmed = false;
                        self.note = None;
                    }
                    Err(e) => {
                        self.note = Some((e.to_string(), Tone::Danger));
                    }
                }
                changed = true;
            }
            if let Some(preview) = sh.pack_preview.take() {
                self.pack_preview = Some(preview);
                self.pack_preview_dirty = true;
                self.pack_apply_confirmed = false;
                changed = true;
            }
            if let Some(rb) = sh.pack_rollback.take() {
                self.last_pack_backup = Some(rb);
                changed = true;
            }
            if let Some(uploaded) = sh.theme_uploaded.take() {
                self.theme_studio.uploaded = Some(uploaded);
            }
            if let Some(r) = sh.companion_finished.take() {
                self.companion_running = false;
                self.companion_done = true;
                self.reporter = None;
                let (ui_res, ok, desc_override, summary_text) = match r {
                    Ok(out) => (
                        Ok(out.summary.clone()),
                        true,
                        out.descriptor,
                        out.summary,
                    ),
                    Err(msg) => (Err((msg.clone(), false)), false, None, msg),
                };
                if let Some(meta) = self.pending_companion.take() {
                    let descriptor = desc_override.unwrap_or(meta.descriptor);
                    match meta.kind {
                        CompanionKind::Sync { target_dir } => {
                            self.profile.record_sync(
                                &target_dir,
                                &descriptor,
                                &summary_text,
                                ok,
                                Some(&meta.wifi_host),
                                meta.wifi_label.as_deref(),
                            );
                        }
                        CompanionKind::SettingsBackup { dir } => {
                            self.profile.record_settings_backup(
                                &dir,
                                &descriptor,
                                &summary_text,
                                ok,
                                Some(&meta.wifi_host),
                                meta.wifi_label.as_deref(),
                            );
                        }
                        CompanionKind::SettingsRestore => {
                            self.profile.record_settings_restore(
                                &descriptor,
                                &summary_text,
                                ok,
                                Some(&meta.wifi_host),
                                meta.wifi_label.as_deref(),
                            );
                        }
                        CompanionKind::HotReload { sha256 } => {
                            self.profile.record_hotreload(
                                "Hot-reload UI",
                                &descriptor,
                                &sha256,
                                &summary_text,
                                ok,
                                Some(&meta.wifi_host),
                                meta.wifi_label.as_deref(),
                            );
                        }
                        CompanionKind::HotReloadRevert => {
                            self.profile.record_hotreload(
                                "Revert UI",
                                &descriptor,
                                "",
                                &summary_text,
                                ok,
                                Some(&meta.wifi_host),
                                meta.wifi_label.as_deref(),
                            );
                        }
                        CompanionKind::PresetPackExport => {
                            self.profile.record_preset_pack(
                                "Export preset pack",
                                &descriptor,
                                &summary_text,
                                ok,
                                Some(&meta.wifi_host),
                                meta.wifi_label.as_deref(),
                            );
                        }
                        CompanionKind::PresetPackPreview => {}
                        CompanionKind::PresetPackApply => {
                            self.profile.record_preset_pack(
                                "Apply preset pack",
                                &descriptor,
                                &summary_text,
                                ok,
                                Some(&meta.wifi_host),
                                meta.wifi_label.as_deref(),
                            );
                        }
                        CompanionKind::PresetPackRollback => {
                            self.profile.record_preset_pack(
                                "Rollback preset pack",
                                &descriptor,
                                &summary_text,
                                ok,
                                Some(&meta.wifi_host),
                                meta.wifi_label.as_deref(),
                            );
                        }
                    }
                    self.profile_dirty = true;
                    self.save_profile();
                }
                self.result = Some(ui_res);
                changed = true;
            }
            if let Some(res) = sh.wifi_scan.take() {
                self.wifi_scanning = false;
                self.discovered_dirty = true;
                match res {
                    Ok(devs) => {
                        self.wifi_scan_status = if devs.is_empty() {
                            "No Disc players answered mDNS; enter IP or .local manually.".into()
                        } else {
                            format!(
                                "Found {} Disc player{} — click to fill:",
                                devs.len(),
                                if devs.len() == 1 { "" } else { "s" }
                            )
                        };
                        self.discovered_devices = devs;
                    }
                    Err(e) => {
                        self.wifi_scan_status = format!("Scan failed ({e}); enter IP or .local manually.");
                    }
                }
                changed = true;
            }
            if let Some(res) = sh.studio_update.take() {
                let was_auto = self.update_is_auto;
                self.update_checking = false;
                self.update_is_auto = false;
                match res {
                    Ok(Some(upd)) if upd.is_newer => {
                        self.update_status = format!("Update available: Sorane Studio {}", upd.version);
                        self.update_tone = Tone::Warn;
                        self.update_toast_version = upd.version;
                        self.update_toast_visible = true;
                        self.update_release_url = Some(upd.url);
                    }
                    Ok(_) => {
                        self.update_status = format!("Sorane Studio {} is up to date", env!("CARGO_PKG_VERSION"));
                        self.update_tone = Tone::Ok;
                        self.update_release_url = None;
                        self.update_toast_visible = false;
                    }
                    Err(e) => {
                        if !was_auto {
                            self.update_status = e.to_string();
                            self.update_tone = Tone::Danger;
                            self.update_release_url = None;
                        }
                    }
                }
                changed = true;
            }
            if let Some(img) = sh.opened.take() {
                self.busy = false;
                self.file = self.check(img);
                changed = true;
            }
            if let Some(res) = sh.inspected_backup.take() {
                self.busy = false;
                match res {
                    Ok(m) => {
                        self.backup_manifest = Some(m);
                        self.note = None;
                    }
                    Err(e) => {
                        self.backup_manifest = None;
                        self.note = Some((e.to_string(), Tone::Danger));
                    }
                }
                changed = true;
            }
            if let Some(res) = sh.inspected_settings.take() {
                self.busy = false;
                match res {
                    Ok(m) => {
                        self.settings_manifest = Some(m);
                        self.note = None;
                    }
                    Err(e) => {
                        self.settings_manifest = None;
                        self.note = Some((e.to_string(), Tone::Danger));
                    }
                }
                changed = true;
            }
            if let Some(res) = sh.inspected_hotreload.take() {
                self.busy = false;
                match res {
                    Ok(bin) => {
                        self.hotreload_binary = Some(bin);
                        self.note = None;
                    }
                    Err(e) => {
                        self.hotreload_binary = None;
                        self.note = Some((e.to_string(), Tone::Danger));
                    }
                }
                changed = true;
            }
            if let Some(r) = sh.fetched.take() {
                self.busy = false;
                self.fetching = None;
                match r {
                    Ok((rel, img)) => self.latest = self.check(Ok(img)).map(|img| (img, rel)),
                    Err(Error::Cancelled) => self.note = Some(("Download cancelled".into(), Tone::Muted)),
                    Err(e) => self.note = Some((e.to_string(), Tone::Danger)),
                }
                changed = true;
            }
            if let Some(r) = sh.udev.take() {
                self.udev = udev::state();
                self.udev_note = Some(match r {
                    Ok(()) => "USB access rule installed. Unplug and replug the Disc.".into(),
                    Err(e) => format!("Could not install the rule ({e}). Copy the command and run it in a terminal."),
                });
                changed = true;
            }
            #[cfg(windows)]
            if let Some(r) = sh.driver.take() {
                self.note = Some(match r {
                    Ok(()) => ("WinUSB driver installed.".into(), Tone::Ok),
                    Err(e) => (e, Tone::Danger),
                });
                changed = true;
            }
            if let Some(r) = sh.doctor_scan.take() {
                self.doctor_running = false;
                self.reporter = None;
                self.doctor_resize_confirmed = false;
                match r {
                    Ok(report) => {
                        let plan = library_doctor::plan_cover_resizes(
                            &report,
                            library_doctor::DEFAULT_MAX_COVER_DIM,
                            true,
                        );
                        self.doctor_resize_plan = Some(plan);
                        self.doctor_report = Some(report);
                        self.doctor_items_dirty = true;
                    }
                    Err(Error::Cancelled) => {
                        self.doctor_action_note = Some(("Library scan cancelled.".into(), Tone::Muted));
                    }
                    Err(e) => {
                        self.doctor_action_note = Some((e.to_string(), Tone::Danger));
                    }
                }
                changed = true;
            }
            if let Some(r) = sh.doctor_resize.take() {
                self.doctor_running = false;
                self.reporter = None;
                self.doctor_resize_confirmed = false;
                match r {
                    Ok(outcome) => {
                        let tone = if outcome.failed > 0 { Tone::Warn } else { Tone::Ok };
                        let note = if outcome.resized > 0 {
                            format!("{} Click Run Scan to refresh findings.", outcome.describe())
                        } else {
                            outcome.describe()
                        };
                        self.doctor_action_note = Some((note, tone));
                        self.doctor_resize_plan = None;
                        self.doctor_items_dirty = true;
                    }
                    Err(Error::Cancelled) => {
                        self.doctor_action_note = Some(("Cover resize cancelled.".into(), Tone::Muted));
                    }
                    Err(e) => {
                        self.doctor_action_note = Some((e.to_string(), Tone::Danger));
                    }
                }
                changed = true;
            }
        }
        while self.log.len() > LOG_LINES {
            self.log.pop_front();
        }
        let scanning = matches!(self.screen, Screen::Home | Screen::Connect | Screen::Device);
        self.scan_wanted.store(scanning, Ordering::Relaxed);
        if let Some(s) = self.scans.try_iter().last().filter(|_| scanning) {
            #[cfg(windows)]
            if s.driver != self.driver {
                self.driver = s.driver;
                changed = true;
            }
            if s.maskrom != self.maskrom || s.ports != self.ports || s.speed != self.maskrom_speed {
                self.maskrom = s.maskrom;
                self.maskrom_speed = s.speed;
                self.ports = s.ports;
                changed = true;
            }
        }
        if (self.screen == Screen::Run || self.companion_running || self.doctor_running)
            && let Some((done, total)) = self.progress
        {
            self.last_eta = self.eta.update(done, total);
        }
        changed || self.screen == Screen::Run || self.companion_running || self.doctor_running
    }

    fn go(&mut self, screen: Screen) {
        if screen != Screen::GifStudio {
            self.gif_studio.stop_timer();
        }
        self.screen = screen;
        self.note = None;
        self.log_copied = false;
        self.unverified_confirmed = false;
        self.downgrade_text.clear();
        self.restore_text.clear();
        if !matches!(screen, Screen::Connect | Screen::Sync | Screen::SettingsBackup | Screen::Hotreload | Screen::SkyPresets | Screen::PresetPacks | Screen::GifStudio | Screen::Device) {
            self.wifi_password.clear();
        }
    }

    fn reset_companion_progress(&mut self) {
        self.companion_running = false;
        self.companion_done = false;
        self.pending_companion = None;
        self.result = None;
        self.progress = None;
        self.stage.clear();
        self.eta.reset();
        self.last_eta = None;
        self.log.clear();
        self.log_model.clear();
        self.log_added = 0;
        self.log_copied = false;
    }

    fn open_sync(&mut self) {
        self.reset_companion_progress();
        if self.wifi_host.trim().is_empty()
            && let Some(saved) = &self.profile.host
        {
            self.wifi_host = saved.clone();
        }
        if self.sync_remote_dir.trim().is_empty() {
            self.sync_remote_dir = sync::DEFAULT_REMOTE_MUSIC_DIR.into();
        }
        self.go(Screen::Sync);
    }

    fn open_settings_backup(&mut self) {
        self.reset_companion_progress();
        self.settings_restore_confirmed = false;
        if self.wifi_host.trim().is_empty()
            && let Some(saved) = &self.profile.host
        {
            self.wifi_host = saved.clone();
        }
        self.go(Screen::SettingsBackup);
    }

    fn open_sky_presets(&mut self) {
        self.reset_companion_progress();
        if self.wifi_host.trim().is_empty()
            && let Some(saved) = &self.profile.host
        {
            self.wifi_host = saved.clone();
        }
        self.sky_active = None;
        self.go(Screen::SkyPresets);
    }

    fn open_preset_packs(&mut self) {
        self.reset_companion_progress();
        if self.wifi_host.trim().is_empty()
            && let Some(saved) = &self.profile.host
        {
            self.wifi_host = saved.clone();
        }
        self.pack_apply_confirmed = false;
        self.pack_preview_dirty = true;
        self.go(Screen::PresetPacks);
    }

    fn set_wifi_host(&mut self, host: String) {
        if self.wifi_host.trim() != host.trim() {
            self.sky_active = None;
            if matches!(self.screen, Screen::SkyPresets | Screen::ThemeStudio | Screen::GifStudio) && !self.companion_running {
                self.reset_companion_progress();
            }
            if self.screen == Screen::PresetPacks {
                self.pack_preview = None;
                self.pack_preview_dirty = true;
                self.pack_apply_confirmed = false;
                self.reset_companion_progress();
            }
        }
        self.wifi_host = host;
    }

    fn open_hotreload(&mut self) {
        self.reset_companion_progress();
        if self.wifi_host.trim().is_empty()
            && let Some(saved) = &self.profile.host
        {
            self.wifi_host = saved.clone();
        }
        self.go(Screen::Hotreload);
    }

    fn open_device(&mut self) {
        if self.wifi_host.trim().is_empty()
            && let Some(saved) = &self.profile.host
        {
            self.wifi_host = saved.clone();
        }
        self.go(Screen::Device);
    }

    fn open_settings(&mut self) {
        self.go(Screen::Settings);
    }

    fn set_light_theme(&mut self, light: bool) {
        if self.profile.light_theme != light {
            self.profile.light_theme = light;
            self.save_profile();
        }
    }

    fn open_library_doctor(&mut self) {
        self.doctor_action_note = None;
        self.doctor_resize_confirmed = false;
        self.doctor_items_dirty = true;
        self.go(Screen::LibraryDoctor);
    }

    fn set_doctor_folder(&mut self, dir: PathBuf) {
        if self.doctor_running {
            return;
        }
        self.doctor_root = Some(dir);
        self.doctor_report = None;
        self.doctor_resize_plan = None;
        self.doctor_resize_confirmed = false;
        self.doctor_action_note = None;
        self.doctor_items_dirty = true;
    }

    fn start_doctor_scan(&mut self) {
        if self.doctor_running || self.companion_running {
            return;
        }
        let Some(root) = self.doctor_root.clone() else {
            return;
        };
        self.doctor_running = true;
        self.doctor_report = None;
        self.doctor_resize_plan = None;
        self.doctor_resize_confirmed = false;
        self.doctor_action_note = None;
        self.doctor_items_dirty = true;
        self.progress = None;
        self.eta.reset();
        self.last_eta = None;
        self.started = Instant::now();
        self.stage = "Starting library scan".into();

        let shared = self.shared.clone();
        *shared.lock().unwrap() = Shared::default();
        let sink = shared.clone();
        let rep = Reporter::new(move |e| sink.lock().unwrap().events.push_back(e));
        self.reporter = Some(rep.clone());

        std::thread::spawn(move || {
            let res = library_doctor::scan_library(&root, &DoctorConfig::default(), &rep);
            shared.lock().unwrap().doctor_scan = Some(res);
        });
    }

    fn set_doctor_category(&mut self, cat: DoctorCategory) {
        if self.doctor_category != cat {
            self.doctor_category = cat;
            self.doctor_items_dirty = true;
        }
    }

    fn export_doctor_report(&mut self, dest: PathBuf, csv: bool) {
        let Some(report) = &self.doctor_report else {
            return;
        };
        let res = if csv {
            library_doctor::export_report_csv(report, &dest)
        } else {
            library_doctor::export_report_json(report, &dest)
        };
        self.doctor_action_note = Some(match res {
            Ok(()) => (format!("Exported report to {}", dest.display()), Tone::Ok),
            Err(e) => (format!("Export failed: {e}"), Tone::Danger),
        });
    }

    fn start_doctor_resize(&mut self) {
        if self.doctor_running || self.companion_running || !self.doctor_resize_confirmed {
            return;
        }
        let (Some(root), Some(plan)) = (self.doctor_root.clone(), self.doctor_resize_plan.clone()) else {
            return;
        };
        if plan.items.is_empty() {
            return;
        }
        self.doctor_running = true;
        self.doctor_action_note = None;
        self.progress = None;
        self.eta.reset();
        self.last_eta = None;
        self.started = Instant::now();
        self.stage = "Resizing oversized cover art".into();

        let shared = self.shared.clone();
        *shared.lock().unwrap() = Shared::default();
        let sink = shared.clone();
        let rep = Reporter::new(move |e| sink.lock().unwrap().events.push_back(e));
        self.reporter = Some(rep.clone());

        std::thread::spawn(move || {
            let opts = CoverResizeApplyOptions {
                confirm_apply: true,
                create_backup: true,
                max_dim: library_doctor::DEFAULT_MAX_COVER_DIM,
            };
            let res = library_doctor::apply_cover_resizes(&root, &plan, &opts, &rep);
            shared.lock().unwrap().doctor_resize = Some(res);
        });
    }

    fn choose(&mut self, action: Action) {
        self.action = action;
        self.backup_before_update = false;
        self.source = Source::Latest;
        self.latest = None;
        self.file = None;
        self.stock_zip = None;
        self.backup_dir = None;
        self.backup_manifest = None;
        if action == Action::Update && self.wifi_host.trim().is_empty()
            && let Some(saved) = &self.profile.host
        {
            self.wifi_host = saved.clone();
        }
        self.go(Screen::Source);
    }

    fn back(&mut self) {
        if self.companion_running || self.doctor_running || self.fixer.busy()
            || (self.screen == Screen::Sync && self.busy)
            || (self.screen == Screen::ThemeStudio && self.theme_studio_locked())
            || (self.screen == Screen::GifStudio && self.gif_studio_locked())
        {
            return;
        }
        match self.screen {
            Screen::Connect => self.go(Screen::Source),
            Screen::TagCoverFixer if self.fixer.from_doctor => self.go(Screen::LibraryDoctor),
            Screen::Sync | Screen::SettingsBackup | Screen::Hotreload | Screen::SkyPresets | Screen::PresetPacks | Screen::ThemeStudio | Screen::GifStudio | Screen::LibraryDoctor | Screen::Device | Screen::Settings => {
                self.wifi_password.clear();
                self.go(Screen::Home);
            }
            _ if self.fetching.is_none() => self.go(Screen::Home),
            _ => {}
        }
    }

    fn set_sync_sources(&mut self, sources: Vec<PathBuf>) {
        self.sync_sources = sources;
        self.sync_plan = None;
        self.note = None;
        if self.sync_sources.is_empty() {
            return;
        }
        match sync::build_sync_plan(&self.sync_sources) {
            Ok(plan) => self.sync_plan = Some(plan),
            Err(e) => self.note = Some((e.to_string(), Tone::Danger)),
        }
    }

    fn drop_sync_sources(&mut self, paths: Vec<PathBuf>) {
        if self.busy || self.companion_running || self.doctor_running || self.fetching.is_some()
            || matches!(self.screen, Screen::Run | Screen::TagCoverFixer)
            || (self.screen == Screen::ThemeStudio && self.theme_studio_locked())
            || (self.screen == Screen::GifStudio && self.gif_studio_locked())
        {
            return;
        }
        if self.screen == Screen::GifStudio
            && paths.len() == 1
            && let Some(ext) = paths[0].extension().and_then(|e| e.to_str())
            && matches!(ext.to_ascii_lowercase().as_str(), "gif" | "png" | "jpg" | "jpeg")
        {
            let Ok(mut normalized) = sync::normalize_dropped_sources(paths) else {
                self.note = Some(("Refusing unsafe dropped image path.".into(), Tone::Danger));
                return;
            };
            if let Some(path) = normalized.pop() {
                self.gif_studio.load_file(path);
            }
            return;
        }
        self.open_sync();
        self.sync_sources.clear();
        self.sync_plan = None;
        let paths = match sync::normalize_dropped_sources(paths) {
            Ok(paths) => paths,
            Err(e) => {
                self.note = Some((e.to_string(), Tone::Danger));
                return;
            }
        };
        self.sync_sources = paths.clone();
        self.busy = true;
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let plan = sync::build_sync_plan(&paths);
            shared.lock().unwrap().dropped_sync_plan = Some(plan);
        });
    }

    fn set_settings_mode(&mut self, mode: SettingsMode) {
        if !self.busy && !self.companion_running && mode != self.settings_mode {
            self.settings_mode = mode;
            self.settings_restore_confirmed = false;
            self.note = None;
            if let Some(dir) = self.settings_dir.clone() {
                self.inspect_settings_dir(dir);
            }
        }
    }

    fn inspect_settings_dir(&mut self, dir: PathBuf) {
        self.settings_dir = Some(dir.clone());
        self.settings_manifest = None;
        self.settings_restore_confirmed = false;
        if self.settings_mode == SettingsMode::Backup {
            if dir.join(settings_backup::MANIFEST_FILE).exists()
                || dir.join(settings_backup::FILES_DIR).exists()
            {
                self.note = Some((
                    "This folder already contains a settings backup; choose an empty folder.".into(),
                    Tone::Danger,
                ));
            } else {
                self.note = None;
            }
            return;
        }
        self.busy = true;
        self.note = None;
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let res = settings_backup::inspect_settings_backup(&dir);
            shared.lock().unwrap().inspected_settings = Some(res);
        });
    }

    fn set_source(&mut self, source: Source) {
        if !self.busy && source != self.source {
            self.source = source;
            self.note = None;
        }
    }

    fn set_channel(&mut self, channel: Channel) {
        if !self.busy && channel != self.channel {
            self.channel = channel;
            self.latest = None;
            self.note = None;
        }
    }

    fn set_update_transport(&mut self, transport: UpdateTransport) {
        if transport != self.update_transport {
            self.update_transport = transport;
            self.note = None;
            if transport == UpdateTransport::Wifi && self.wifi_host.trim().is_empty()
                && let Some(saved) = &self.profile.host
            {
                self.wifi_host = saved.clone();
            }
        }
    }

    fn check_studio_update(&mut self) {
        self.start_studio_update_check(false);
    }

    fn start_studio_update_check(&mut self, auto: bool) {
        if self.update_checking {
            return;
        }
        self.update_checking = true;
        self.update_is_auto = auto;
        if !auto {
            self.update_status = "Checking for updates…".into();
            self.update_tone = Tone::Muted;
            self.update_release_url = None;
        }
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let res = release::check_studio_update(env!("CARGO_PKG_VERSION"));
            shared.lock().unwrap().studio_update = Some(res);
        });
    }

    fn scan_wifi(&mut self) {
        if self.wifi_scanning {
            return;
        }
        self.wifi_scanning = true;
        self.wifi_scan_status = "Scanning local network for Disc players…".into();
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let res = discovery::scan_disc_devices(None);
            shared.lock().unwrap().wifi_scan = Some(res);
        });
    }

    fn select_discovered_wifi(&mut self, index: usize) {
        let Some(dev) = self.discovered_devices.get(index).cloned() else {
            return;
        };
        let target = dev.connect_target();
        self.set_wifi_host(target.clone());
        self.profile.set_wifi_host(&target, Some(&dev.name));
        self.profile_dirty = true;
        self.save_profile();
    }

    fn image(&self) -> Option<&Image> {
        match self.source {
            Source::Latest => self.latest.as_ref().map(|(img, _)| img),
            Source::File => self.file.as_ref(),
        }
    }

    fn can_next(&self) -> bool {
        if self.busy {
            return false;
        }
        match self.action {
            Action::Restore => self.source == Source::Latest || self.stock_zip.is_some(),
            Action::Backup => self.backup_dir.is_some() && self.note.is_none(),
            Action::RestoreBackup => self.backup_dir.is_some() && self.backup_manifest.is_some(),
            Action::Install | Action::Update => self.image().is_some(),
        }
    }

    fn next(&mut self) {
        if self.can_next() {
            self.go(Screen::Connect);
        }
    }

    fn check(&mut self, img: Result<Image, Error>) -> Option<Image> {
        let refusal = match &img {
            Ok(i) if self.action == Action::Update && !i.has_discflash => {
                Some("This image has no /usr/sbin/discflash, so it cannot update over USB or Wi-Fi; use Install.".into())
            }
            Ok(i) if self.action == Action::Update && matches!(i.flavor, Flavor::Stock(_)) => Some("The stock firmware goes back with Restore stock, not Update.".into()),
            Ok(_) => None,
            Err(e) => Some(e.to_string()),
        };
        self.note = refusal.map(|n| (n, Tone::Danger));
        img.ok().filter(|_| self.note.is_none())
    }

    fn download_latest(&mut self) {
        if self.busy {
            return;
        }
        let shared = self.shared.clone();
        *shared.lock().unwrap() = Shared::default();
        let sink = shared.clone();
        let rep = Reporter::new(move |e| sink.lock().unwrap().events.push_back(e));
        self.fetching = Some(rep.clone());
        self.busy = true;
        self.latest = None;
        self.note = None;
        let channel = match self.channel {
            Channel::Stable => release::Channel::Stable,
            Channel::Nightly => release::Channel::Nightly,
        };
        self.stage = format!("Looking up the newest {} Sorane image", channel.name());
        self.progress = None;
        std::thread::spawn(move || {
            let r = (|| {
                let rel = release::latest(channel)?;
                let path = release::download(&rel, &rep)?;
                let img = image::open(&path)?;
                release::check_image(&rel, &img)?;
                Ok::<_, Error>((rel, img))
            })();
            shared.lock().unwrap().fetched = Some(r);
        });
    }

    fn inspect_backup(&mut self, dir: PathBuf) {
        self.backup_dir = Some(dir.clone());
        self.backup_manifest = None;
        if self.action == Action::Backup {
            if dir.join(backup::MANIFEST_FILE).exists() || dir.join(backup::IMAGE_FILE).exists() {
                self.note = Some(("This folder already contains a backup; choose an empty folder.".into(), Tone::Danger));
            } else {
                self.note = None;
            }
            return;
        }
        self.busy = true;
        self.note = None;
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let res = backup::inspect(&dir);
            shared.lock().unwrap().inspected_backup = Some(res);
        });
    }

    fn open_image(&mut self, path: PathBuf) {
        self.unverified_confirmed = false;
        self.busy = true;
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let img = image::open(&path);
            shared.lock().unwrap().opened = Some(img);
        });
    }

    fn install_udev(&mut self) {
        self.udev_note = Some("Asking for the administrator password…".into());
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let r = udev::install_with_pkexec().map_err(|e| e.to_string());
            shared.lock().unwrap().udev = Some(r);
        });
    }

    #[cfg(windows)]
    fn bind_driver(&mut self) {
        self.note = Some(("Waiting for the administrator prompt…".into(), Tone::Muted));
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let r = discfw_flasher_core::platform::winusb::elevate_and_bind().map_err(|e| e.to_string());
            shared.lock().unwrap().driver = Some(r);
        });
    }

    fn copy(&mut self, text: String) -> Result<(), String> {
        if self.clipboard.is_none() {
            self.clipboard = Some(arboard::Clipboard::new().map_err(|e| e.to_string())?);
        }
        self.clipboard.as_mut().unwrap().set_text(text).map_err(|e| e.to_string())
    }

    fn copy_udev(&mut self) {
        self.udev_note = Some(match self.copy(udev::install_command()) {
            Ok(()) => "Command copied. Paste it into a terminal.".into(),
            Err(e) => format!("Could not copy ({e}). The command: {}", udev::install_command()),
        });
    }

    fn start(&mut self) {
        if self.action == Action::Install && self.source == Source::Latest {
            if let Some((_, r)) = &mut self.latest {
                match release::highest(r.channel) {
                    Ok(highest) if highest > r.previous_seq => {
                        r.previous_seq = highest;
                        self.downgrade_text.clear();
                    }
                    Ok(_) => {},
                    Err(e) => {
                        self.note = Some((e.to_string(), Tone::Danger));
                        return;
                    }
                }
            }
        }
        if self.action == Action::Install && self.source == Source::Latest
            && self.latest.as_ref().is_some_and(|(_, r)| r.seq < r.previous_seq)
            && self.downgrade_text != "downgrade" {
            return;
        }
        if matches!(self.action, Action::Install | Action::Update) && self.source == Source::File && !self.unverified_confirmed {
            return;
        }
        if self.action == Action::RestoreBackup && self.restore_text != "flash" {
            return;
        }
        let ready = match self.action {
            Action::Update if self.update_transport == UpdateTransport::Wifi => {
                !self.wifi_host.trim().is_empty() && ssh::parse_host(&self.wifi_host).is_ok()
            }
            Action::Update => self.ports.len() == 1,
            _ => self.maskrom == 1,
        };
        if !ready {
            return;
        }
        let shared = self.shared.clone();
        *shared.lock().unwrap() = Shared::default();
        let sink = shared.clone();
        let rep = Reporter::new(move |e| sink.lock().unwrap().events.push_back(e));
        self.reporter = Some(rep.clone());
        self.log.clear();
        self.log_model.clear();
        self.log_added = 0;
        self.stage = "Starting".into();
        self.progress = None;
        self.eta.reset();
        self.last_eta = None;
        self.result = None;
        self.log_copied = false;
        self.started = Instant::now();
        let action = self.action;
        let image = self.image().cloned();
        let zip = if self.source == Source::File { self.stock_zip.clone() } else { None };
        let backup_dir = self.backup_dir.clone();
        let (action_label, transport_label) = match action {
            Action::Install => ("Install", "Mask-ROM"),
            Action::Update if self.update_transport == UpdateTransport::Wifi => ("Update", "Wi-Fi"),
            Action::Update => ("Update", "USB"),
            Action::Restore => ("Restore stock", "Mask-ROM"),
            Action::Backup => ("Backup", "Mask-ROM"),
            Action::RestoreBackup => ("Restore backup", "Mask-ROM"),
        };
        let (meta_desc, meta_sha) = if let Some(img) = &image {
            (img.describe(), img.sha256.clone())
        } else if let Some(m) = &self.backup_manifest {
            (m.describe(), m.sha256.clone())
        } else if let Some(z) = &zip {
            (
                z.file_name()
                    .map(|n| n.to_string_lossy().into_owned())
                    .unwrap_or_else(|| "FiiO stock zip".into()),
                String::new(),
            )
        } else if action == Action::Restore {
            ("FiiO stock firmware".into(), String::new())
        } else if let Some(d) = &backup_dir {
            (d.display().to_string(), String::new())
        } else {
            (action_label.into(), String::new())
        };
        let (wifi_host_meta, wifi_label_meta) =
            if action == Action::Update && self.update_transport == UpdateTransport::Wifi {
                let host = self.wifi_host.trim().to_string();
                let label = self
                    .discovered_devices
                    .iter()
                    .find(|d| d.connect_target() == host || d.host == host)
                    .map(|d| d.name.clone());
                self.profile.set_wifi_host(&host, label.as_deref());
                self.profile_dirty = true;
                self.save_profile();
                (Some(host), label)
            } else {
                (None, None)
            };
        self.pending_job = Some(PendingJobMeta {
            action,
            action_label: action_label.into(),
            transport_label: transport_label.into(),
            descriptor: meta_desc,
            sha256: meta_sha,
            backup_dir: backup_dir.clone(),
            wifi_host: wifi_host_meta,
            wifi_label: wifi_label_meta,
        });
        let update_target = if action == Action::Update && self.update_transport == UpdateTransport::Wifi {
            let pw = std::mem::take(&mut self.wifi_password);
            UpdateTarget::Wifi {
                host: self.wifi_host.trim().to_string(),
                password: (!pw.is_empty()).then_some(pw),
                backup_settings: self.backup_before_update,
            }
        } else {
            UpdateTarget::Usb
        };
        self.screen = Screen::Run;
        std::thread::spawn(move || {
            let r = run_job(action, image, zip, backup_dir, update_target, &rep);
            let done = match r {
                Ok(out) => Ok(out),
                Err(e) => {
                    let written = matches!(e, Error::Device { written: true, .. });
                    Err((e.to_string(), written))
                }
            };
            shared.lock().unwrap().finished = Some(done);
        });
    }

    fn connect_status(&self) -> (String, Tone, bool) {
        if self.screen == Screen::ThemeStudio {
            return self.theme_studio.status(&self.wifi_host);
        }
        if self.screen == Screen::GifStudio {
            return self.gif_studio.status(&self.wifi_host);
        }
        if self.screen == Screen::Sync {
            return self.sync_status();
        }
        if self.screen == Screen::SettingsBackup {
            return self.settings_backup_status();
        }
        if self.screen == Screen::Hotreload {
            return self.hotreload_status();
        }
        if self.screen == Screen::SkyPresets {
            if self.wifi_host.trim().is_empty() {
                return ("Enter the player's IP address or .local name.".into(), Tone::Muted, false);
            }
            return match ssh::parse_host(&self.wifi_host) {
                Ok(_) => (String::new(), Tone::Muted, true),
                Err(e) => (e.to_string(), Tone::Danger, false),
            };
        }
        if self.screen == Screen::PresetPacks {
            return self.preset_pack_status();
        }
        if self.action == Action::Update {
            if self.update_transport == UpdateTransport::Wifi {
                let h = self.wifi_host.trim();
                if h.is_empty() {
                    return ("Enter the player's IP address or .local name.".into(), Tone::Muted, false);
                }
                if let Err(e) = ssh::parse_host(h) {
                    return (e.to_string(), Tone::Danger, false);
                }
                return (format!("Ready to connect to {h}."), Tone::Ok, true);
            }
            return match self.ports.len() {
                0 => ("Waiting for the Sorane USB console…".into(), Tone::Muted, false),
                1 => (format!("Found the player on {}", self.ports[0]), Tone::Ok, true),
                n => (format!("{n} players connected; connect only one"), Tone::Danger, false),
            };
        }
        match self.maskrom {
            0 => ("Waiting for the Disc in mask-ROM mode…".into(), Tone::Muted, false),
            1 => (format!("Found: {}", self.maskrom_speed), Tone::Ok, true),
            n => (format!("{n} devices in mask-ROM mode; connect only one"), Tone::Danger, false),
        }
    }

    fn sync_status(&self) -> (String, Tone, bool) {
        if self.busy {
            return ("Scanning dropped music and lyrics…".into(), Tone::Muted, false);
        }
        let Some(plan) = &self.sync_plan else {
            return (String::new(), Tone::Muted, false);
        };
        let target_dir = match sync::validate_remote_music_dir(&self.sync_remote_dir) {
            Ok(d) => d,
            Err(e) => return (e.to_string(), Tone::Danger, false),
        };
        let h = self.wifi_host.trim();
        if h.is_empty() {
            return ("Enter the player's IP address or .local name (or click Scan).".into(), Tone::Muted, false);
        }
        if let Err(e) = ssh::parse_host(h) {
            return (e.to_string(), Tone::Danger, false);
        }
        (
            format!("Ready to sync {} to {target_dir} on {h}.", plan.describe()),
            Tone::Ok,
            true,
        )
    }

    fn settings_backup_status(&self) -> (String, Tone, bool) {
        let Some(dir) = &self.settings_dir else {
            return ("Choose a local folder for the settings backup.".into(), Tone::Muted, false);
        };
        if self.settings_mode == SettingsMode::Backup {
            if self.note.is_some() {
                return ("Choose an empty folder for the new settings backup.".into(), Tone::Danger, false);
            }
        } else {
            if self.busy {
                return ("Inspecting settings backup…".into(), Tone::Muted, false);
            }
            if self.settings_manifest.is_none() {
                return ("Choose a valid settings backup folder containing manifest.json.".into(), Tone::Muted, false);
            }
            if !self.settings_restore_confirmed {
                return ("Confirm above before restoring settings to the Disc.".into(), Tone::Warn, false);
            }
        }
        let h = self.wifi_host.trim();
        if h.is_empty() {
            return ("Enter the player's IP address or .local name (or click Scan).".into(), Tone::Muted, false);
        }
        if let Err(e) = ssh::parse_host(h) {
            return (e.to_string(), Tone::Danger, false);
        }
        let verb = if self.settings_mode == SettingsMode::Backup {
            format!("Ready to back up settings from {h} to {}.", dir.display())
        } else {
            format!("Ready to restore settings from {} to {h}.", dir.display())
        };
        (verb, Tone::Ok, true)
    }

    fn hotreload_host_ready(&self) -> bool {
        let h = self.wifi_host.trim();
        !h.is_empty() && ssh::parse_host(h).is_ok()
    }

    fn preset_pack_status(&self) -> (String, Tone, bool) {
        let h = self.wifi_host.trim();
        if h.is_empty() {
            return ("Enter the player's IP address or .local name (or click Scan).".into(), Tone::Muted, false);
        }
        if let Err(e) = ssh::parse_host(h) {
            return (e.to_string(), Tone::Danger, false);
        }
        if self.busy {
            return ("Validating .sorane-pack file…".into(), Tone::Muted, false);
        }
        if self.loaded_pack.is_none() {
            return (
                format!("Import a .sorane-pack, pick a sample pack, or export from {h}."),
                Tone::Muted,
                false,
            );
        }
        let Some(preview) = &self.pack_preview else {
            return (
                format!("Click Preview diff to inspect changes against {h}."),
                Tone::Muted,
                true,
            );
        };
        if !self.pack_apply_confirmed {
            return (
                format!("{} — confirm above before applying to {h}.", preview.describe()),
                Tone::Warn,
                false,
            );
        }
        (
            format!("Ready to apply \"{}\" to {h}.", preview.pack.name),
            Tone::Ok,
            true,
        )
    }

    fn select_builtin_pack(&mut self, index: usize) {
        if self.companion_running || self.busy {
            return;
        }
        let packs = preset_pack::builtin_packs();
        let Some(pack) = packs.into_iter().nth(index) else {
            return;
        };
        self.loaded_pack = Some(pack);
        self.loaded_pack_path = None;
        self.builtin_pack_selected = Some(index);
        self.pack_preview = None;
        self.pack_preview_dirty = true;
        self.pack_apply_confirmed = false;
        self.note = None;
    }

    fn inspect_import_pack(&mut self, path: PathBuf) {
        self.busy = true;
        self.note = None;
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let res = preset_pack::load_pack_from_file(&path).map(|pack| (pack, path));
            shared.lock().unwrap().loaded_pack = Some(res);
        });
    }

    fn start_export_pack(&mut self, out_path: PathBuf) {
        if self.companion_running || self.busy || !self.hotreload_host_ready() {
            return;
        }
        let name = self.pack_export_name.trim().to_string();
        let author = self.pack_export_author.trim().to_string();
        let description = self.pack_export_description.trim().to_string();
        let (host, label) = self.record_wifi_target_to_profile();
        let (rep, mut password) = self.begin_companion_job();
        let descriptor = out_path
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or("preset.sorane-pack")
            .to_string();
        self.pending_companion = Some(PendingCompanionMeta {
            kind: CompanionKind::PresetPackExport,
            descriptor: descriptor.clone(),
            wifi_host: host.clone(),
            wifi_label: label,
        });
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let res = preset_pack::export_preset_pack_over_ssh(
                &host,
                PasswordSource::Provided(password.as_deref()),
                &name,
                &author,
                &description,
                &out_path,
                &rep,
            );
            if let Some(p) = &mut password {
                p.clear();
            }
            let out = match res {
                Ok(pack) => Ok(CompanionOutput {
                    summary: format!(
                        "Exported {} to {}\n\nOnly allowlisted non-secret settings and Sky preset metadata were included.",
                        pack.describe(),
                        out_path.display()
                    ),
                    descriptor: Some(pack.describe()),
                }),
                Err(e) => Err(e.to_string()),
            };
            shared.lock().unwrap().companion_finished = Some(out);
        });
    }

    fn start_preview_pack(&mut self) {
        if self.companion_running || self.busy || !self.hotreload_host_ready() {
            return;
        }
        let Some(pack) = self.loaded_pack.clone() else {
            return;
        };
        let (host, label) = self.record_wifi_target_to_profile();
        let (rep, mut password) = self.begin_companion_job();
        self.pending_companion = Some(PendingCompanionMeta {
            kind: CompanionKind::PresetPackPreview,
            descriptor: pack.describe(),
            wifi_host: host.clone(),
            wifi_label: label,
        });
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let res = preset_pack::preview_preset_pack_over_ssh(
                &host,
                PasswordSource::Provided(password.as_deref()),
                &pack,
                &rep,
            );
            if let Some(p) = &mut password {
                p.clear();
            }
            let mut sh = shared.lock().unwrap();
            let out = match res {
                Ok(preview) => {
                    let msg = format!(
                        "Previewed \"{}\" against {}: {}.",
                        preview.pack.name,
                        host,
                        preview.describe()
                    );
                    sh.pack_preview = Some(preview);
                    Ok(CompanionOutput {
                        summary: msg,
                        descriptor: None,
                    })
                }
                Err(e) => Err(e.to_string()),
            };
            sh.companion_finished = Some(out);
        });
    }

    fn start_apply_pack(&mut self) {
        if self.companion_running || self.busy || !self.hotreload_host_ready() {
            return;
        }
        if self.pack_preview.is_none() || !self.pack_apply_confirmed {
            return;
        }
        let Some(pack) = self.loaded_pack.clone() else {
            return;
        };
        let backup_before_apply = self.pack_backup_before_apply;
        let (host, label) = self.record_wifi_target_to_profile();
        let (rep, mut password) = self.begin_companion_job();
        let desc = pack.describe();
        self.pending_companion = Some(PendingCompanionMeta {
            kind: CompanionKind::PresetPackApply,
            descriptor: desc.clone(),
            wifi_host: host.clone(),
            wifi_label: label.clone(),
        });
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let res = preset_pack::apply_preset_pack_over_ssh(
                &host,
                PasswordSource::Provided(password.as_deref()),
                &pack,
                label.as_deref(),
                backup_before_apply,
                &rep,
            );
            if let Some(p) = &mut password {
                p.clear();
            }
            let mut sh = shared.lock().unwrap();
            let out = match res {
                Ok(summary) => {
                    if let Some(dir) = &summary.backup_dir {
                        sh.pack_rollback = Some((dir.clone(), summary.previous_sky.clone()));
                    }
                    if summary.failed_count > 0 && summary.applied_count == 0 {
                        Err(summary.describe())
                    } else {
                        Ok(CompanionOutput {
                            summary: summary.describe(),
                            descriptor: Some(desc),
                        })
                    }
                }
                Err(e) => Err(e.to_string()),
            };
            sh.companion_finished = Some(out);
        });
    }

    fn start_rollback_pack(&mut self) {
        if self.companion_running || self.busy || !self.hotreload_host_ready() {
            return;
        }
        let Some((backup_dir, prev_sky)) = self.last_pack_backup.clone() else {
            return;
        };
        let (host, label) = self.record_wifi_target_to_profile();
        let (rep, mut password) = self.begin_companion_job();
        let desc = backup_dir.display().to_string();
        self.pending_companion = Some(PendingCompanionMeta {
            kind: CompanionKind::PresetPackRollback,
            descriptor: desc.clone(),
            wifi_host: host.clone(),
            wifi_label: label,
        });
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let res = preset_pack::rollback_preset_pack_over_ssh(
                &host,
                PasswordSource::Provided(password.as_deref()),
                &backup_dir,
                prev_sky.as_deref(),
                &rep,
            );
            if let Some(p) = &mut password {
                p.clear();
            }
            let out = match res {
                Ok(summary) => Ok(CompanionOutput {
                    summary,
                    descriptor: Some(desc),
                }),
                Err(e) => Err(e.to_string()),
            };
            shared.lock().unwrap().companion_finished = Some(out);
        });
    }

    fn hotreload_status(&self) -> (String, Tone, bool) {
        let h = self.wifi_host.trim();
        if h.is_empty() {
            return ("Enter the player's IP address or .local name (or click Scan).".into(), Tone::Muted, false);
        }
        if let Err(e) = ssh::parse_host(h) {
            return (e.to_string(), Tone::Danger, false);
        }
        if self.busy {
            return ("Validating discui ELF binary…".into(), Tone::Muted, false);
        }
        let Some(bin) = &self.hotreload_binary else {
            return (
                format!("Choose a discui ELF binary to hot-reload, or click Revert to flashed UI on {h}."),
                Tone::Muted,
                false,
            );
        };
        (
            format!("Ready to hot-reload {} onto /usr/bin/discui on {h}.", bin.describe()),
            Tone::Ok,
            true,
        )
    }

    fn inspect_hotreload_binary(&mut self, path: PathBuf) {
        self.hotreload_binary = None;
        self.busy = true;
        self.note = None;
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let res = hotreload::validate_discui_binary(&path);
            shared.lock().unwrap().inspected_hotreload = Some(res);
        });
    }

    fn start_hotreload(&mut self) {
        if self.companion_running || self.busy {
            return;
        }
        let (_, _, ready) = self.hotreload_status();
        if !ready {
            return;
        }
        let Some(bin) = self.hotreload_binary.clone() else { return };
        let (host, label) = self.record_wifi_target_to_profile();
        let (rep, mut password) = self.begin_companion_job();
        self.pending_companion = Some(PendingCompanionMeta {
            kind: CompanionKind::HotReload {
                sha256: bin.sha256.clone(),
            },
            descriptor: bin.describe(),
            wifi_host: host.clone(),
            wifi_label: label,
        });
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let res = hotreload::hotreload_over_ssh(
                &bin.path,
                &host,
                PasswordSource::Provided(password.as_deref()),
                &rep,
            );
            if let Some(p) = &mut password {
                p.clear();
            }
            let out = match res {
                Ok(s) => Ok(CompanionOutput {
                    summary: s.describe(),
                    descriptor: Some(bin.describe()),
                }),
                Err(e) => Err(e.to_string()),
            };
            shared.lock().unwrap().companion_finished = Some(out);
        });
    }

    fn start_hotreload_revert(&mut self) {
        if self.companion_running || self.busy || !self.hotreload_host_ready() {
            return;
        }
        let (host, label) = self.record_wifi_target_to_profile();
        let (rep, mut password) = self.begin_companion_job();
        let descriptor = "/usr/bin/discui (flashed)".to_string();
        self.pending_companion = Some(PendingCompanionMeta {
            kind: CompanionKind::HotReloadRevert,
            descriptor: descriptor.clone(),
            wifi_host: host.clone(),
            wifi_label: label,
        });
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let res = hotreload::revert_over_ssh(
                &host,
                PasswordSource::Provided(password.as_deref()),
                &rep,
            );
            if let Some(p) = &mut password {
                p.clear();
            }
            let out = match res {
                Ok(s) => Ok(CompanionOutput {
                    summary: s.describe(),
                    descriptor: Some(descriptor),
                }),
                Err(e) => Err(e.to_string()),
            };
            shared.lock().unwrap().companion_finished = Some(out);
        });
    }

    fn record_wifi_target_to_profile(&mut self) -> (String, Option<String>) {
        let host = self.wifi_host.trim().to_string();
        let label = self
            .discovered_devices
            .iter()
            .find(|d| d.connect_target() == host || d.host == host)
            .map(|d| d.name.clone());
        self.profile.set_wifi_host(&host, label.as_deref());
        self.profile_dirty = true;
        self.save_profile();
        (host, label)
    }

    fn begin_companion_job(&mut self) -> (Reporter, Option<String>) {
        self.reset_companion_progress();
        self.note = None;
        self.companion_running = true;
        self.started = Instant::now();
        self.stage = "Connecting to the Disc over Wi-Fi".into();
        let shared = self.shared.clone();
        *shared.lock().unwrap() = Shared::default();
        let sink = shared.clone();
        let rep = Reporter::new(move |e| sink.lock().unwrap().events.push_back(e));
        self.reporter = Some(rep.clone());
        let pw = std::mem::take(&mut self.wifi_password);
        (rep, (!pw.is_empty()).then_some(pw))
    }

    fn start_sky_job(&mut self, apply: bool) {
        if self.companion_running || self.busy || !self.connect_status().2 {
            return;
        }
        let (host, _) = self.record_wifi_target_to_profile();
        let selected = sky_preset::PRESETS[self.sky_selected];
        let (rep, mut password) = self.begin_companion_job();
        self.sky_active = None;
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let auth = PasswordSource::Provided(password.as_deref());
            let result = if apply {
                sky_preset::apply_sky_preset_over_ssh(&host, auth, selected.id, &rep)
            } else {
                sky_preset::read_sky_preset_over_ssh(&host, auth, &rep)
            };
            if let Some(pw) = &mut password {
                pw.clear();
            }
            let mut sh = shared.lock().unwrap();
            sh.sky_active = result.as_ref().ok().copied();
            sh.companion_finished = Some(result.map(|preset| {
                let summary = if apply {
                    format!("Applied {} on {host}.", preset.name)
                } else {
                    format!("{} is active on {host}.", preset.name)
                };
                CompanionOutput { summary, descriptor: None }
            }).map_err(|e| e.to_string()));
        });
    }

    fn start_sync(&mut self) {
        if self.companion_running || self.busy {
            return;
        }
        let (_, _, ready) = self.sync_status();
        if !ready {
            return;
        }
        let Some(plan) = self.sync_plan.clone() else { return };
        let sources = self.sync_sources.clone();
        let remote_dir = match sync::validate_remote_music_dir(&self.sync_remote_dir) {
            Ok(d) => d,
            Err(e) => {
                self.note = Some((e.to_string(), Tone::Danger));
                return;
            }
        };
        let (host, label) = self.record_wifi_target_to_profile();
        let (rep, mut password) = self.begin_companion_job();
        self.pending_companion = Some(PendingCompanionMeta {
            kind: CompanionKind::Sync {
                target_dir: remote_dir.clone(),
            },
            descriptor: plan.describe(),
            wifi_host: host.clone(),
            wifi_label: label,
        });
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let res = sync::sync_over_ssh(
                &sources,
                &remote_dir,
                &host,
                PasswordSource::Provided(password.as_deref()),
                &rep,
            );
            if let Some(p) = &mut password {
                p.clear();
            }
            let out = match res {
                Ok(s) => Ok(CompanionOutput {
                    summary: s.describe(),
                    descriptor: Some(plan.describe()),
                }),
                Err(e) => Err(e.to_string()),
            };
            shared.lock().unwrap().companion_finished = Some(out);
        });
    }

    fn start_settings_job(&mut self) {
        if self.companion_running || self.busy {
            return;
        }
        let (_, _, ready) = self.settings_backup_status();
        if !ready {
            return;
        }
        let Some(dir) = self.settings_dir.clone() else { return };
        let mode = self.settings_mode;
        let descriptor = self
            .settings_manifest
            .as_ref()
            .map(|m| m.describe())
            .unwrap_or_else(|| dir.display().to_string());
        let (host, label) = self.record_wifi_target_to_profile();
        let (rep, mut password) = self.begin_companion_job();
        let kind = match mode {
            SettingsMode::Backup => CompanionKind::SettingsBackup { dir: dir.clone() },
            SettingsMode::Restore => CompanionKind::SettingsRestore,
        };
        self.pending_companion = Some(PendingCompanionMeta {
            kind,
            descriptor: descriptor.clone(),
            wifi_host: host.clone(),
            wifi_label: label.clone(),
        });
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let out = match mode {
                SettingsMode::Backup => {
                    let res = settings_backup::backup_settings_over_ssh(
                        &dir,
                        &host,
                        label.as_deref(),
                        PasswordSource::Provided(password.as_deref()),
                        &rep,
                    );
                    if let Some(p) = &mut password {
                        p.clear();
                    }
                    match res {
                        Ok(m) => Ok(CompanionOutput {
                            summary: format!(
                                "Saved {} to {}\n\nSSH keys, Wi-Fi passwords, and login passwords were excluded.",
                                m.describe(),
                                dir.display()
                            ),
                            descriptor: Some(m.describe()),
                        }),
                        Err(e) => Err(e.to_string()),
                    }
                }
                SettingsMode::Restore => {
                    let res = settings_backup::restore_settings_over_ssh(
                        &dir,
                        &host,
                        PasswordSource::Provided(password.as_deref()),
                        &rep,
                    );
                    if let Some(p) = &mut password {
                        p.clear();
                    }
                    match res {
                        Ok(s) => Ok(CompanionOutput {
                            summary: s.describe(),
                            descriptor: Some(descriptor),
                        }),
                        Err(e) => Err(e.to_string()),
                    }
                }
            };
            shared.lock().unwrap().companion_finished = Some(out);
        });
    }

    fn sync(&mut self, ui: &AppWindow) {
        ui.set_screen(self.screen);
        if self.screen == Screen::TagCoverFixer {
            self.fixer.sync(ui);
        }
        ui.set_action(self.action);
        ui.set_udev_banner(matches!(self.udev, udev::State::Missing | udev::State::MaskRomOnly));
        ui.set_udev_msg(
            if self.udev == udev::State::Missing {
                "Linux needs a udev rule before this program may talk to the Disc without root."
            } else {
                "The installed rule covers mask-ROM only; Update also needs access to the Sorane serial console."
            }
            .into(),
        );
        ui.set_udev_note(self.udev_note.as_deref().unwrap_or_default().into());
        ui.set_source(self.source);
        ui.set_channel(self.channel);
        ui.set_update_transport(self.update_transport);
        ui.set_backup_before_update(self.backup_before_update);
        if ui.get_wifi_host().as_str() != self.wifi_host {
            ui.set_wifi_host(self.wifi_host.as_str().into());
        }
        if ui.get_wifi_password().as_str() != self.wifi_password {
            ui.set_wifi_password(self.wifi_password.as_str().into());
        }
        ui.set_zip_path(self.stock_zip.as_ref().map(|p| p.display().to_string()).unwrap_or_default().into());
        ui.set_backup_dir(self.backup_dir.as_ref().map(|p| p.display().to_string()).unwrap_or_default().into());
        ui.set_backup_info(backup_info(self.backup_manifest.as_ref(), self.backup_dir.as_deref()));
        ui.set_restore_confirmed(self.restore_text == "flash");
        ui.set_latest_image(image_info(self.latest.as_ref().map(|(img, rel)| (img, rel.name.as_str()))));
        ui.set_file_image(image_info(self.file.as_ref().map(|img| (img, ""))));
        ui.set_unverified_confirmed(self.unverified_confirmed);
        let downgrade = if self.action == Action::Install && self.source == Source::Latest {
            self.latest.as_ref().filter(|(_, r)| r.seq < r.previous_seq)
                .map(|(_, r)| format!("Downgrade from previously verified {} sequence {} to {}. Type downgrade to continue.", r.channel.name(), r.previous_seq, r.seq))
                .unwrap_or_default()
        } else { String::new() };
        ui.set_downgrade_warning(downgrade.into());
        ui.set_downgrade_confirmed(self.downgrade_text == "downgrade");
        ui.set_fetching(self.fetching.is_some());
        ui.set_busy(self.busy);
        ui.set_can_next(self.can_next());
        let (note, tone) = self.note.clone().unwrap_or((String::new(), Tone::Text));
        ui.set_note(note.into());
        ui.set_note_tone(tone);
        let (status, tone, ready) = self.connect_status();
        ui.set_status(status.into());
        ui.set_status_tone(tone);
        ui.set_ready(ready);
        ui.set_companion_ready(ready);
        ui.set_companion_running(self.companion_running);
        ui.set_companion_done(self.companion_done);
        ui.set_sky_selected(self.sky_selected as i32);
        ui.set_sky_active(self.sky_active.map(|p| p.name).unwrap_or("").into());
        if self.screen == Screen::ThemeStudio {
            self.theme_studio.sync(ui, &self.wifi_host);
        } else if self.screen == Screen::GifStudio {
            self.theme_studio.sync_preview(ui);
            self.gif_studio.sync(ui, &self.wifi_host);
        }
        ui.set_settings_mode(self.settings_mode);
        let (sync_summary, sync_detail) = match (&self.sync_plan, self.sync_sources.first()) {
            (Some(plan), Some(first)) => {
                let detail = if self.sync_sources.len() == 1 {
                    first.display().to_string()
                } else {
                    format!("{} (+{} more)", first.display(), self.sync_sources.len() - 1)
                };
                (plan.describe(), detail)
            }
            _ => (String::new(), String::new()),
        };
        ui.set_sync_source_summary(sync_summary.into());
        ui.set_sync_source_detail(sync_detail.into());
        if ui.get_sync_remote_dir().as_str() != self.sync_remote_dir {
            ui.set_sync_remote_dir(self.sync_remote_dir.as_str().into());
        }
        ui.set_settings_dir(
            self.settings_dir
                .as_ref()
                .map(|p| p.display().to_string())
                .unwrap_or_default()
                .into(),
        );
        ui.set_settings_backup_info(settings_backup_info(
            self.settings_manifest.as_ref(),
            self.settings_dir.as_deref(),
        ));
        ui.set_settings_restore_confirmed(self.settings_restore_confirmed);
        ui.set_hotreload_info(hotreload_info(self.hotreload_binary.as_ref()));
        ui.set_hotreload_host_ready(self.hotreload_host_ready());
        ui.set_doctor_root(
            self.doctor_root
                .as_ref()
                .map(|p| p.display().to_string())
                .unwrap_or_default()
                .into(),
        );
        ui.set_doctor_running(self.doctor_running);
        ui.set_doctor_has_report(self.doctor_report.is_some());
        ui.set_doctor_category(self.doctor_category);
        ui.set_doctor_resize_confirmed(self.doctor_resize_confirmed);
        let (d_note, d_tone) = self
            .doctor_action_note
            .clone()
            .unwrap_or((String::new(), Tone::Text));
        ui.set_doctor_action_note(d_note.into());
        ui.set_doctor_action_tone(d_tone);
        if let Some(report) = &self.doctor_report {
            ui.set_doctor_summary_line(report.describe().into());
            ui.set_doctor_tracks_count(report.summary.audio_files_scanned as i32);
            ui.set_doctor_covers_count(report.summary.oversized_cover_count as i32);
            ui.set_doctor_tags_count(report.summary.tag_path_issue_count as i32);
            ui.set_doctor_dups_count(
                (report.summary.exact_duplicate_groups + report.summary.candidate_duplicate_groups)
                    as i32,
            );
            ui.set_doctor_lyrics_count(report.summary.tracks_missing_lrc as i32);
            ui.set_doctor_truncation_note(doctor_truncation_note(report).into());
        } else {
            ui.set_doctor_summary_line(String::new().into());
            ui.set_doctor_tracks_count(0);
            ui.set_doctor_covers_count(0);
            ui.set_doctor_tags_count(0);
            ui.set_doctor_dups_count(0);
            ui.set_doctor_lyrics_count(0);
            ui.set_doctor_truncation_note(String::new().into());
        }
        if self.doctor_items_dirty {
            self.doctor_items_dirty = false;
            ui.set_doctor_items(doctor_items_model(
                self.doctor_report.as_ref(),
                self.doctor_category,
            ));
            if let Some(plan) = &self.doctor_resize_plan {
                ui.set_doctor_resize_count(plan.items.len() as i32);
                ui.set_doctor_resize_summary(plan.describe().into());
                ui.set_doctor_resize_previews(doctor_resize_previews_model(plan));
            } else {
                ui.set_doctor_resize_count(0);
                ui.set_doctor_resize_summary(String::new().into());
                ui.set_doctor_resize_previews(Rc::new(VecModel::<SharedString>::default()).into());
            }
        }
        if ui.get_pack_export_name().as_str() != self.pack_export_name {
            ui.set_pack_export_name(self.pack_export_name.as_str().into());
        }
        if ui.get_pack_export_author().as_str() != self.pack_export_author {
            ui.set_pack_export_author(self.pack_export_author.as_str().into());
        }
        if ui.get_pack_export_description().as_str() != self.pack_export_description {
            ui.set_pack_export_description(self.pack_export_description.as_str().into());
        }
        ui.set_preset_pack_info(preset_pack_info(
            self.loaded_pack.as_ref(),
            self.loaded_pack_path.as_deref(),
        ));
        ui.set_builtin_pack_selected(
            self.builtin_pack_selected
                .map(|i| i as i32)
                .unwrap_or(-1),
        );
        ui.set_preset_pack_has_preview(self.pack_preview.is_some());
        ui.set_preset_pack_preview_summary(
            self.pack_preview
                .as_ref()
                .map(PackPreview::describe)
                .unwrap_or_default()
                .into(),
        );
        ui.set_preset_pack_changed_count(
            self.pack_preview
                .as_ref()
                .map(|p| p.changed_count() as i32)
                .unwrap_or(0),
        );
        if self.pack_preview_dirty {
            self.pack_preview_dirty = false;
            ui.set_preset_pack_diff(pack_diff_model(self.pack_preview.as_ref()));
        }
        ui.set_preset_pack_backup_before_apply(self.pack_backup_before_apply);
        ui.set_preset_pack_apply_confirmed(self.pack_apply_confirmed);
        ui.set_preset_pack_can_rollback(self.last_pack_backup.is_some());
        ui.set_preset_pack_host_ready(self.hotreload_host_ready());
        #[cfg(windows)]
        ui.set_driver_missing(self.driver == discfw_flasher_core::platform::winusb::DriverState::NoDriver);
        ui.set_stage(self.stage.as_str().into());
        let frac = match self.progress {
            Some((d, t)) if t > 0 => d as f32 / t as f32,
            _ => 0.0,
        };
        ui.set_progress(frac);
        ui.set_fetch_text(format!("{}{}", self.stage, percent(self.progress).map(|p| format!("  {p}%")).unwrap_or_default()).into());
        ui.set_progress_text(eta::format_progress_line(self.progress, self.started.elapsed(), self.last_eta).into());
        ui.set_wifi_scanning(self.wifi_scanning);
        ui.set_wifi_scan_status(self.wifi_scan_status.as_str().into());
        ui.set_update_checking(self.update_checking);
        ui.set_update_status(self.update_status.as_str().into());
        ui.set_update_tone(self.update_tone);
        ui.set_update_release_url(self.update_release_url.as_deref().unwrap_or("").into());
        ui.set_update_toast_visible(self.update_toast_visible);
        ui.set_update_toast_version(self.update_toast_version.as_str().into());
        ui.set_light_theme(self.profile.light_theme);
        ui.global::<Theme>().set_is_light(self.profile.light_theme);
        if self.discovered_dirty {
            self.discovered_dirty = false;
            ui.set_discovered_devices(discovered_model(&self.discovered_devices));
        }
        if self.profile_dirty {
            self.profile_dirty = false;
            ui.set_profile_summary(profile_summary(&self.profile));
            ui.set_history(history_model(&self.profile));
        }
        let can_cancel = self.reporter.as_ref().is_some_and(|r| r.can_cancel());
        ui.set_can_cancel(can_cancel);
        ui.set_stage_badge(stage_badge_label(&self.stage, can_cancel).into());
        match &self.result {
            Some(Ok(s)) => {
                ui.set_done_ok(true);
                let paras: Vec<SharedString> = s.split("\n\n").map(Into::into).collect();
                ui.set_result(Rc::new(VecModel::from(paras)).into());
            }
            Some(Err((e, written))) => {
                ui.set_done_ok(false);
                ui.set_error(e.as_str().into());
                ui.set_advice(
                    if *written {
                        "The rootfs is incomplete. Do not start the player from it: run the same write again (a new mask-ROM session is fine)."
                    } else {
                        "Nothing was written; the Disc still has its previous system."
                    }
                    .into(),
                );
            }
            None => {}
        }
        let new = self.log_added.min(self.log.len());
        for line in self.log.range(self.log.len() - new..) {
            self.log_model.push(line.as_str().into());
        }
        self.log_added = 0;
        while self.log_model.row_count() > self.log.len() {
            self.log_model.remove(0);
        }
        ui.set_log_copied(self.log_copied);
    }
}

fn percent(p: Option<(u64, u64)>) -> Option<u64> {
    p.and_then(|(d, t)| (d * 100).checked_div(t))
}

fn stage_badge_label(stage: &str, can_cancel: bool) -> &'static str {
    let lower = stage.trim().to_ascii_lowercase();
    if lower.starts_with("copying") || lower.starts_with("uploading") {
        "Uploading"
    } else if lower.starts_with("checking") || lower.starts_with("verifying") {
        "Verifying"
    } else if !can_cancel || lower.starts_with("writing") {
        "Writing"
    } else {
        "Preparing"
    }
}

fn image_info(img: Option<(&Image, &str)>) -> ImageInfo {
    match img {
        Some((img, release)) => ImageInfo {
            desc: img.describe().into(),
            release: release.into(),
            path: img.path.display().to_string().into(),
            sha: format!("sha256 {}", img.sha256).into(),
        },
        None => ImageInfo::default(),
    }
}

fn backup_info(m: Option<&BackupManifest>, dir: Option<&std::path::Path>) -> ImageInfo {
    match (m, dir) {
        (Some(m), Some(d)) => ImageInfo {
            desc: m.describe().into(),
            release: format!("chip {} ({}), kernel {}", m.chip_id, m.chip_name, m.kernel_version).into(),
            path: d.display().to_string().into(),
            sha: format!("sha256 {}", m.sha256).into(),
        },
        _ => ImageInfo::default(),
    }
}

fn settings_backup_info(m: Option<&SettingsBackupManifest>, dir: Option<&std::path::Path>) -> ImageInfo {
    match (m, dir) {
        (Some(m), Some(d)) => ImageInfo {
            desc: m.describe().into(),
            release: format!("from {} · {}", m.device_host, format_short_ts(&m.created_at)).into(),
            path: d.display().to_string().into(),
            sha: format!("manifest v{} · {} files SHA-256 verified", m.version, m.files.len()).into(),
        },
        _ => ImageInfo::default(),
    }
}

fn hotreload_info(bin: Option<&DiscuiBinaryInfo>) -> ImageInfo {
    match bin {
        Some(b) => ImageInfo {
            desc: b.describe().into(),
            release: "ELF binary · stages at /tmp/discui.new -> /usr/bin/discui".into(),
            path: b.path.display().to_string().into(),
            sha: format!("sha256 {}", b.sha256).into(),
        },
        None => ImageInfo::default(),
    }
}

fn doctor_truncation_note(report: &DoctorReport) -> String {
    if !report.has_truncations() {
        return String::new();
    }
    let mut parts = Vec::new();
    if report.summary.covers_truncated {
        parts.push(format!("covers ({}/{})", report.cover_issues.len(), report.summary.oversized_cover_count));
    }
    if report.summary.tag_issues_truncated {
        parts.push(format!("tags ({}/{})", report.tag_path_issues.len(), report.summary.tag_path_issue_count));
    }
    if report.summary.exact_duplicates_truncated {
        parts.push(format!("exact dupes ({}/{})", report.exact_duplicates.len(), report.summary.exact_duplicate_groups));
    }
    if report.summary.candidate_duplicates_truncated {
        parts.push(format!("candidate dupes ({}/{})", report.candidate_duplicates.len(), report.summary.candidate_duplicate_groups));
    }
    if report.summary.missing_lrc_truncated {
        parts.push(format!("missing .lrc ({}/{})", report.missing_lrc.len(), report.summary.tracks_missing_lrc));
    }
    format!(
        "Display capped for memory responsiveness: {}. Exact totals are preserved.",
        parts.join(", ")
    )
}

fn doctor_items_model(
    report: Option<&DoctorReport>,
    category: DoctorCategory,
) -> slint::ModelRc<DoctorResultItem> {
    const UI_ALL_CAP: usize = 300;
    let Some(report) = report else {
        return Rc::new(VecModel::default()).into();
    };
    let mut items = Vec::new();
    if matches!(category, DoctorCategory::All | DoctorCategory::Covers) {
        for c in &report.cover_issues {
            items.push(DoctorResultItem {
                category: if c.resize_eligible { "Cover (resizable)" } else { "Cover" }.into(),
                tone: Tone::Warn,
                path: c.rel_path.as_str().into(),
                detail: c.reason.as_str().into(),
            });
        }
    }
    if matches!(category, DoctorCategory::All | DoctorCategory::Tags) {
        for t in &report.tag_path_issues {
            let tone = match t.severity {
                IssueSeverity::Error => Tone::Danger,
                IssueSeverity::Warn => Tone::Warn,
                IssueSeverity::Info => Tone::Muted,
            };
            items.push(DoctorResultItem {
                category: t.kind.label().into(),
                tone,
                path: t.rel_path.as_str().into(),
                detail: t.detail.as_str().into(),
            });
        }
    }
    if matches!(category, DoctorCategory::All | DoctorCategory::Duplicates) {
        for g in &report.exact_duplicates {
            items.push(DoctorResultItem {
                category: "Exact duplicate".into(),
                tone: Tone::Warn,
                path: g.rel_paths.join("  |  ").into(),
                detail: format!(
                    "{} identical files · {} each · sha256 {}",
                    g.rel_paths.len(),
                    format_bytes(g.size_bytes),
                    &g.sha256[..12.min(g.sha256.len())]
                )
                .into(),
            });
        }
        for g in &report.candidate_duplicates {
            let paths: Vec<&str> = g.tracks.iter().map(|t| t.rel_path.as_str()).collect();
            items.push(DoctorResultItem {
                category: "Candidate dupe".into(),
                tone: Tone::Muted,
                path: paths.join("  |  ").into(),
                detail: format!(
                    "{} - {} ({} matching tracks; review manually)",
                    g.artist,
                    g.title,
                    g.tracks.len()
                )
                .into(),
            });
        }
    }
    if matches!(category, DoctorCategory::All | DoctorCategory::Lyrics) {
        for m in &report.missing_lrc {
            items.push(DoctorResultItem {
                category: "Missing .lrc".into(),
                tone: Tone::Muted,
                path: m.rel_path.as_str().into(),
                detail: format!("Expected sidecar: {}", m.expected_lrc_rel_path).into(),
            });
        }
    }
    if category == DoctorCategory::All && items.len() > UI_ALL_CAP {
        items.truncate(UI_ALL_CAP);
    }
    Rc::new(VecModel::from(items)).into()
}

fn doctor_resize_previews_model(plan: &CoverResizePlan) -> slint::ModelRc<SharedString> {
    const MAX_PREVIEW: usize = 12;
    let mut lines: Vec<SharedString> = plan
        .items
        .iter()
        .take(MAX_PREVIEW)
        .map(|it| {
            format!(
                "{}: {}x{} -> {}x{} ({}){}",
                it.rel_path,
                it.current_width,
                it.current_height,
                it.target_width,
                it.target_height,
                format_bytes(it.current_bytes),
                if plan.create_backup { " -> .orig" } else { "" }
            )
            .into()
        })
        .collect();
    if plan.items.len() > MAX_PREVIEW {
        lines.push(format!("…and {} more standalone cover file(s).", plan.items.len() - MAX_PREVIEW).into());
    }
    Rc::new(VecModel::from(lines)).into()
}

fn preset_pack_info(pack: Option<&PresetPack>, path: Option<&std::path::Path>) -> ImageInfo {
    match pack {
        Some(p) => ImageInfo {
            desc: p.describe().into(),
            release: p.description.as_str().into(),
            path: path
                .map(|d| d.display().to_string())
                .unwrap_or_else(|| "Built-in community sample pack".into())
                .into(),
            sha: format!("schema {}", p.schema).into(),
        },
        None => ImageInfo::default(),
    }
}

fn pack_diff_model(preview: Option<&PackPreview>) -> slint::ModelRc<PackDiffItem> {
    let mut items = Vec::new();
    if let Some(p) = preview {
        if let Some(sky_new) = &p.sky_new
            && !p.sky_unchanged
        {
            items.push(PackDiffItem {
                key: "sky.preset".into(),
                label: "Sky preset".into(),
                current_value: p.sky_current.as_deref().unwrap_or("default").into(),
                new_value: sky_new.as_str().into(),
                unchanged: false,
            });
        }
        for e in &p.entries {
            if !e.unchanged {
                items.push(PackDiffItem {
                    key: e.key.as_str().into(),
                    label: e.label.as_str().into(),
                    current_value: e.current_value.as_str().into(),
                    new_value: e.new_value.as_str().into(),
                    unchanged: false,
                });
            }
        }
    }
    Rc::new(VecModel::from(items)).into()
}

fn builtin_pack_names_model() -> slint::ModelRc<SharedString> {
    let names: Vec<SharedString> = preset_pack::builtin_packs()
        .into_iter()
        .map(|p| p.name.into())
        .collect();
    Rc::new(VecModel::from(names)).into()
}

fn format_short_ts(ts: &str) -> String {
    let trimmed = ts.trim();
    if trimmed.len() >= 16 && trimmed.as_bytes().get(10) == Some(&b'T') {
        format!("{} {}", &trimmed[..10], &trimmed[11..16])
    } else {
        trimmed.to_string()
    }
}

fn profile_summary(p: &Profile) -> ProfileSummary {
    if p.is_empty() {
        return ProfileSummary::default();
    }
    let host = p.host.clone().unwrap_or_default();
    let device_title = p
        .label
        .clone()
        .filter(|s| !s.is_empty())
        .or_else(|| (!host.is_empty()).then(|| host.clone()))
        .unwrap_or_else(|| "Saved Disc".into());
    let last_update = p
        .last_update
        .as_ref()
        .map(|u| {
            let mut parts = vec![u.descriptor.clone()];
            if !u.sha_prefix.is_empty() {
                parts.push(format!("sha {}", u.sha_prefix));
            }
            if !u.timestamp.is_empty() {
                parts.push(format_short_ts(&u.timestamp));
            }
            parts.join(" · ")
        })
        .unwrap_or_default();
    let last_backup = p
        .last_backup
        .as_ref()
        .map(|b| {
            let mut parts = vec![b.dir.clone()];
            if !b.sha_prefix.is_empty() {
                parts.push(format!("sha {}", b.sha_prefix));
            }
            if !b.timestamp.is_empty() {
                parts.push(format_short_ts(&b.timestamp));
            }
            parts.join(" · ")
        })
        .unwrap_or_default();
    let last_sync = p
        .last_sync
        .as_ref()
        .map(|s| {
            let mut parts = vec![s.descriptor.clone(), s.target_dir.clone()];
            if !s.timestamp.is_empty() {
                parts.push(format_short_ts(&s.timestamp));
            }
            parts.join(" · ")
        })
        .unwrap_or_default();
    let last_settings_backup = p
        .last_settings_backup
        .as_ref()
        .map(|b| {
            let mut parts = vec![b.descriptor.clone(), b.dir.clone()];
            if !b.timestamp.is_empty() {
                parts.push(format_short_ts(&b.timestamp));
            }
            parts.join(" · ")
        })
        .unwrap_or_default();
    ProfileSummary {
        has_profile: true,
        device_title: device_title.into(),
        host: host.into(),
        last_update: last_update.into(),
        last_backup: last_backup.into(),
        last_sync: last_sync.into(),
        last_settings_backup: last_settings_backup.into(),
        history_count: p.history.len() as i32,
    }
}

fn discovered_model(devs: &[DiscoveredDevice]) -> slint::ModelRc<DiscoveredWifiItem> {
    let items: Vec<DiscoveredWifiItem> = devs
        .iter()
        .map(|d| DiscoveredWifiItem {
            name: d.name.as_str().into(),
            label: d.display_label().into(),
            target: d.connect_target().into(),
            version: d.version.as_deref().unwrap_or_default().into(),
        })
        .collect();
    Rc::new(VecModel::from(items)).into()
}

fn history_model(p: &Profile) -> slint::ModelRc<HistoryItem> {
    let items: Vec<HistoryItem> = p
        .history
        .iter()
        .take(3)
        .map(|h| HistoryItem {
            timestamp: format_short_ts(&h.timestamp).into(),
            action: h.action.as_str().into(),
            transport: h.transport.as_str().into(),
            image: h.image.as_str().into(),
            sha_prefix: h.sha_prefix.as_str().into(),
            result: h.result.as_str().into(),
            ok: h.ok,
        })
        .collect();
    Rc::new(VecModel::from(items)).into()
}

enum UpdateTarget {
    Usb,
    Wifi { host: String, password: Option<String>, backup_settings: bool },
}

fn run_job(
    action: Action,
    image: Option<Image>,
    zip: Option<PathBuf>,
    backup_dir: Option<PathBuf>,
    update_target: UpdateTarget,
    rep: &Reporter,
) -> Result<JobOutput, Error> {
    match action {
        Action::Install => {
            let img = image.ok_or_else(|| Error::Image("no image".into()))?;
            let out = session::run(session::Job::Write { image: &img, skip_same: true }, rep)?;
            Ok(JobOutput {
                summary: format!("{}\n\n{AFTER_FULL_WRITE}", out.summary),
                descriptor: Some(img.describe()),
                sha256: Some(img.sha256),
            })
        }
        Action::Restore => {
            let (out, desc, sha) = match zip {
                Some(zip) => {
                    let img = image::open(&stock::image_from_zip(&zip, rep)?)?;
                    let desc = img.describe();
                    let sha = img.sha256.clone();
                    let out = session::run(session::Job::Write { image: &img, skip_same: true }, rep)?;
                    (out, Some(desc), Some(sha))
                }
                None => (session::run(session::Job::RestoreStock, rep)?, None, None),
            };
            Ok(JobOutput {
                summary: format!("{}\n\n{AFTER_FULL_WRITE}", out.summary),
                descriptor: desc,
                sha256: sha,
            })
        }
        Action::Update => {
            let img = image.ok_or_else(|| Error::Image("no image".into()))?;
            let desc = img.describe();
            let sha = img.sha256.clone();
            let s = match update_target {
                UpdateTarget::Usb => usb_update::update(&img, None, rep)?,
                UpdateTarget::Wifi { host, mut password, backup_settings } => {
                    let res = wifi_update::update_with_settings_backup(
                        &img, &host, PasswordSource::Provided(password.as_deref()), backup_settings, rep,
                    );
                    if let Some(p) = &mut password {
                        p.clear();
                    }
                    res?
                }
            };
            Ok(JobOutput {
                summary: format!("{s}\n\nThe player now runs the new version and starts it from the NAND from now on."),
                descriptor: Some(desc),
                sha256: Some(sha),
            })
        }
        Action::Backup => {
            let dir = backup_dir.ok_or_else(|| Error::Image("no backup folder".into()))?;
            let m = backup::backup(&dir, rep)?;
            Ok(JobOutput {
                summary: format!(
                    "Backup saved to {}\n{}\nsha256 {}\n\nNothing was written. {AFTER_FULL_WRITE}",
                    dir.display(),
                    m.describe(),
                    m.sha256
                ),
                descriptor: Some(m.describe()),
                sha256: Some(m.sha256),
            })
        }
        Action::RestoreBackup => {
            let dir = backup_dir.ok_or_else(|| Error::Image("no backup folder".into()))?;
            let s = backup::restore(&dir, rep)?;
            Ok(JobOutput {
                summary: format!("{s}\n\n{AFTER_FULL_WRITE}"),
                descriptor: None,
                sha256: None,
            })
        }
    }
}

type App = Rc<RefCell<Flasher>>;

fn handler(ui: &AppWindow, app: &App, f: impl Fn(&mut Flasher) + 'static) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        let Some(ui) = weak.upgrade() else { return };
        let mut fl = app.borrow_mut();
        f(&mut fl);
        fl.sync(&ui);
    }
}

fn pick_file(ui: &AppWindow, app: &App, zip: bool) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        if app.borrow().busy {
            return;
        }
        let dialog = if zip {
            rfd::AsyncFileDialog::new().set_title("Choose FiiO's update for the Disc's stock version").add_filter("FiiO update (zip)", &["zip"])
        } else {
            rfd::AsyncFileDialog::new().set_title("Choose a Sorane image").add_filter("Firmware image (*.squashfs)", &["squashfs"])
        };
        let (weak, app) = (weak.clone(), app.clone());
        let _ = slint::spawn_local(async move {
            let Some(file) = dialog.pick_file().await else { return };
            let path = file.path().to_path_buf();
            let mut fl = app.borrow_mut();
            if zip {
                fl.stock_zip = Some(path);
            } else {
                fl.open_image(path);
            }
            if let Some(ui) = weak.upgrade() {
                fl.sync(&ui);
            }
        });
    }
}

fn pick_folder(ui: &AppWindow, app: &App) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        if app.borrow().busy {
            return;
        }
        let dialog = rfd::AsyncFileDialog::new().set_title("Choose backup folder");
        let (weak, app) = (weak.clone(), app.clone());
        let _ = slint::spawn_local(async move {
            let Some(folder) = dialog.pick_folder().await else { return };
            let path = folder.path().to_path_buf();
            let mut fl = app.borrow_mut();
            fl.inspect_backup(path);
            if let Some(ui) = weak.upgrade() {
                fl.sync(&ui);
            }
        });
    }
}

fn pick_sync_folder(ui: &AppWindow, app: &App) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        if app.borrow().busy || app.borrow().companion_running {
            return;
        }
        let dialog = rfd::AsyncFileDialog::new().set_title("Choose music & lyrics folder");
        let (weak, app) = (weak.clone(), app.clone());
        let _ = slint::spawn_local(async move {
            let Some(folder) = dialog.pick_folder().await else { return };
            let path = folder.path().to_path_buf();
            let mut fl = app.borrow_mut();
            if fl.screen != Screen::Sync || fl.busy || fl.companion_running {
                return;
            }
            fl.set_sync_sources(vec![path]);
            if let Some(ui) = weak.upgrade() {
                fl.sync(&ui);
            }
        });
    }
}

fn pick_sync_files(ui: &AppWindow, app: &App) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        if app.borrow().busy || app.borrow().companion_running {
            return;
        }
        let dialog = rfd::AsyncFileDialog::new()
            .set_title("Choose audio or lyrics files")
            .add_filter(
                "Audio & Lyrics",
                &["flac", "mp3", "m4a", "ogg", "opus", "wav", "aac", "wv", "ape", "dsf", "dff", "lrc", "elrc", "txt", "cue"],
            );
        let (weak, app) = (weak.clone(), app.clone());
        let _ = slint::spawn_local(async move {
            let Some(files) = dialog.pick_files().await else { return };
            let paths: Vec<PathBuf> = files.into_iter().map(|f| f.path().to_path_buf()).collect();
            let mut fl = app.borrow_mut();
            if fl.screen != Screen::Sync || fl.busy || fl.companion_running {
                return;
            }
            fl.set_sync_sources(paths);
            if let Some(ui) = weak.upgrade() {
                fl.sync(&ui);
            }
        });
    }
}

fn pick_settings_dir(ui: &AppWindow, app: &App) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        if app.borrow().busy || app.borrow().companion_running {
            return;
        }
        let title = if app.borrow().settings_mode == SettingsMode::Backup {
            "Choose local folder for settings backup"
        } else {
            "Choose saved settings backup folder"
        };
        let dialog = rfd::AsyncFileDialog::new().set_title(title);
        let (weak, app) = (weak.clone(), app.clone());
        let _ = slint::spawn_local(async move {
            let Some(folder) = dialog.pick_folder().await else { return };
            let path = folder.path().to_path_buf();
            let mut fl = app.borrow_mut();
            fl.inspect_settings_dir(path);
            if let Some(ui) = weak.upgrade() {
                fl.sync(&ui);
            }
        });
    }
}

fn pick_hotreload_binary(ui: &AppWindow, app: &App) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        if app.borrow().busy || app.borrow().companion_running {
            return;
        }
        let dialog = rfd::AsyncFileDialog::new().set_title("Choose compiled discui ELF binary");
        let (weak, app) = (weak.clone(), app.clone());
        let _ = slint::spawn_local(async move {
            let Some(file) = dialog.pick_file().await else { return };
            let path = file.path().to_path_buf();
            let mut fl = app.borrow_mut();
            fl.inspect_hotreload_binary(path);
            if let Some(ui) = weak.upgrade() {
                fl.sync(&ui);
            }
        });
    }
}

fn pick_doctor_folder(ui: &AppWindow, app: &App) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        if app.borrow().doctor_running {
            return;
        }
        let dialog = rfd::AsyncFileDialog::new().set_title("Choose music folder or mounted SD card");
        let (weak, app) = (weak.clone(), app.clone());
        let _ = slint::spawn_local(async move {
            let Some(folder) = dialog.pick_folder().await else { return };
            let path = folder.path().to_path_buf();
            let mut fl = app.borrow_mut();
            fl.set_doctor_folder(path);
            if let Some(ui) = weak.upgrade() {
                fl.sync(&ui);
            }
        });
    }
}

fn pick_import_pack(ui: &AppWindow, app: &App) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        if app.borrow().busy || app.borrow().companion_running {
            return;
        }
        let dialog = rfd::AsyncFileDialog::new()
            .set_title("Import Sorane preset pack")
            .add_filter("Sorane Preset Pack (*.sorane-pack, *.json)", &["sorane-pack", "json"]);
        let (weak, app) = (weak.clone(), app.clone());
        let _ = slint::spawn_local(async move {
            let Some(file) = dialog.pick_file().await else { return };
            let path = file.path().to_path_buf();
            let mut fl = app.borrow_mut();
            fl.inspect_import_pack(path);
            if let Some(ui) = weak.upgrade() {
                fl.sync(&ui);
            }
        });
    }
}

fn pick_doctor_export(ui: &AppWindow, app: &App, csv: bool) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        if app.borrow().doctor_running || app.borrow().doctor_report.is_none() {
            return;
        }
        let dialog = if csv {
            rfd::AsyncFileDialog::new()
                .set_title("Export Library Doctor CSV report")
                .set_file_name("library-doctor-report.csv")
                .add_filter("CSV report", &["csv"])
        } else {
            rfd::AsyncFileDialog::new()
                .set_title("Export Library Doctor JSON report")
                .set_file_name("library-doctor-report.json")
                .add_filter("JSON report", &["json"])
        };
        let (weak, app) = (weak.clone(), app.clone());
        let _ = slint::spawn_local(async move {
            let Some(file) = dialog.save_file().await else { return };
            let path = file.path().to_path_buf();
            let mut fl = app.borrow_mut();
            fl.export_doctor_report(path, csv);
            if let Some(ui) = weak.upgrade() {
                fl.sync(&ui);
            }
        });
    }
}

fn pick_export_pack(ui: &AppWindow, app: &App) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        if app.borrow().busy || app.borrow().companion_running || !app.borrow().hotreload_host_ready() {
            return;
        }
        let dialog = rfd::AsyncFileDialog::new()
            .set_title("Export Sorane preset pack")
            .set_file_name("sorane-preset.sorane-pack")
            .add_filter("Sorane Preset Pack (*.sorane-pack)", &["sorane-pack"]);
        let (weak, app) = (weak.clone(), app.clone());
        let _ = slint::spawn_local(async move {
            let Some(file) = dialog.save_file().await else { return };
            let path = file.path().to_path_buf();
            let mut fl = app.borrow_mut();
            fl.start_export_pack(path);
            if let Some(ui) = weak.upgrade() {
                fl.sync(&ui);
            }
        });
    }
}

fn window(initial: Option<PathBuf>) -> Result<(), slint::PlatformError> {
    let ui = AppWindow::new()?;
    let _ = slint::set_xdg_app_id("discfw-flasher");
    ui.set_version(crate::VERSION.into());
    ui.set_repo(release::REPO.into());
    ui.set_has_pkexec(udev::has_pkexec());
    let log_model = Rc::new(VecModel::default());
    ui.set_log(log_model.clone().into());
    let app: App = Rc::new(RefCell::new(Flasher::new(log_model)));
    fixer::bind(&ui, &app);
    ui.set_sky_presets(sky_presets_model());
    ui.set_builtin_pack_names(builtin_pack_names_model());
    theme_studio::bind(&ui, &app);
    gif_studio::bind(&ui, &app);
    install_drop_handler(&ui, &app);
    if let Some(p) = &initial {
        let mut fl = app.borrow_mut();
        fl.action = Action::Install;
        fl.screen = Screen::Source;
        fl.source = Source::File;
        fl.file = fl.check(image::open(p));
    }

    ui.on_choose({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |action| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.choose(action);
            fl.sync(&ui);
        }
    });
    ui.on_open_home(handler(&ui, &app, |fl| {
        if !fl.companion_running
            && !fl.doctor_running
            && !fl.fixer.busy()
            && fl.fetching.is_none()
            && !(fl.screen == Screen::ThemeStudio && fl.theme_studio_locked())
            && !(fl.screen == Screen::GifStudio && fl.gif_studio_locked())
        {
            fl.go(Screen::Home);
        }
    }));
    ui.on_open_device(handler(&ui, &app, Flasher::open_device));
    ui.on_open_settings(handler(&ui, &app, Flasher::open_settings));
    ui.on_set_light_theme({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |light| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.set_light_theme(light);
            fl.sync(&ui);
        }
    });
    ui.on_open_sync(handler(&ui, &app, Flasher::open_sync));
    ui.on_open_library_doctor(handler(&ui, &app, Flasher::open_library_doctor));
    ui.on_open_settings_backup(handler(&ui, &app, Flasher::open_settings_backup));
    ui.on_open_hotreload(handler(&ui, &app, Flasher::open_hotreload));
    ui.on_open_sky_presets(handler(&ui, &app, Flasher::open_sky_presets));
    ui.on_open_preset_packs(handler(&ui, &app, Flasher::open_preset_packs));
    ui.on_select_builtin_pack({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |index| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if index >= 0 {
                fl.select_builtin_pack(index as usize);
            }
            fl.sync(&ui);
        }
    });
    ui.on_pick_import_pack(pick_import_pack(&ui, &app));
    ui.on_export_preset_pack(pick_export_pack(&ui, &app));
    ui.on_pack_export_name_changed({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |name| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.pack_export_name = name.to_string();
            fl.sync(&ui);
        }
    });
    ui.on_pack_export_author_changed({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |author| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.pack_export_author = author.to_string();
            fl.sync(&ui);
        }
    });
    ui.on_pack_export_description_changed({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |desc| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.pack_export_description = desc.to_string();
            fl.sync(&ui);
        }
    });
    ui.on_set_pack_backup_before_apply({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |checked| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.pack_backup_before_apply = checked;
            fl.sync(&ui);
        }
    });
    ui.on_confirm_pack_apply({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |checked| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.pack_apply_confirmed = checked;
            fl.sync(&ui);
        }
    });
    ui.on_preview_preset_pack(handler(&ui, &app, Flasher::start_preview_pack));
    ui.on_apply_preset_pack(handler(&ui, &app, Flasher::start_apply_pack));
    ui.on_rollback_preset_pack(handler(&ui, &app, Flasher::start_rollback_pack));
    ui.on_refresh_sky(handler(&ui, &app, |fl| fl.start_sky_job(false)));
    ui.on_apply_sky(handler(&ui, &app, |fl| fl.start_sky_job(true)));
    ui.on_select_sky({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |index| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if !fl.companion_running && (0..sky_preset::PRESETS.len() as i32).contains(&index) {
                fl.sky_selected = index as usize;
                fl.sync(&ui);
            }
        }
    });
    ui.on_back(handler(&ui, &app, Flasher::back));
    ui.on_set_source({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |source| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.set_source(source);
            fl.sync(&ui);
        }
    });
    ui.on_set_channel({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |channel| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.set_channel(channel);
            fl.sync(&ui);
        }
    });
    ui.on_set_update_transport({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |transport| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.set_update_transport(transport);
            fl.sync(&ui);
        }
    });
    ui.on_set_backup_before_update({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |checked| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.backup_before_update = checked;
            fl.sync(&ui);
        }
    });
    ui.on_wifi_host_changed({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |host| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.set_wifi_host(host.to_string());
            fl.sync(&ui);
        }
    });
    ui.on_wifi_password_changed({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |pw| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.wifi_password = pw.to_string();
            fl.sync(&ui);
        }
    });
    ui.on_scan_wifi(handler(&ui, &app, Flasher::scan_wifi));
    ui.on_select_discovered_wifi({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |idx| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if idx >= 0 {
                fl.select_discovered_wifi(idx as usize);
            }
            fl.sync(&ui);
        }
    });
    ui.on_download(handler(&ui, &app, Flasher::download_latest));
    ui.on_cancel_download(handler(&ui, &app, |fl| {
        if let Some(r) = &fl.fetching {
            r.cancel();
        }
    }));
    ui.on_next(handler(&ui, &app, Flasher::next));
    ui.on_pick_image(pick_file(&ui, &app, false));
    ui.on_pick_zip(pick_file(&ui, &app, true));
    ui.on_pick_backup_dir(pick_folder(&ui, &app));
    ui.on_pick_sync_folder(pick_sync_folder(&ui, &app));
    ui.on_pick_sync_files(pick_sync_files(&ui, &app));
    ui.on_clear_sync_sources(handler(&ui, &app, |fl| {
        fl.set_sync_sources(Vec::new());
    }));
    ui.on_sync_remote_dir_changed({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |dir| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.sync_remote_dir = dir.to_string();
            fl.sync(&ui);
        }
    });
    ui.on_start_sync(handler(&ui, &app, Flasher::start_sync));
    ui.on_set_settings_mode({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |mode| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.set_settings_mode(mode);
            fl.sync(&ui);
        }
    });
    ui.on_pick_settings_dir(pick_settings_dir(&ui, &app));
    ui.on_confirm_settings_restore({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |checked| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.settings_restore_confirmed = checked;
            fl.sync(&ui);
        }
    });
    ui.on_start_settings_job(handler(&ui, &app, Flasher::start_settings_job));
    ui.on_pick_hotreload_binary(pick_hotreload_binary(&ui, &app));
    ui.on_start_hotreload(handler(&ui, &app, Flasher::start_hotreload));
    ui.on_start_hotreload_revert(handler(&ui, &app, Flasher::start_hotreload_revert));
    ui.on_pick_doctor_folder(pick_doctor_folder(&ui, &app));
    ui.on_run_doctor_scan(handler(&ui, &app, Flasher::start_doctor_scan));
    ui.on_set_doctor_category({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |cat| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.set_doctor_category(cat);
            fl.sync(&ui);
        }
    });
    ui.on_export_doctor_json(pick_doctor_export(&ui, &app, false));
    ui.on_export_doctor_csv(pick_doctor_export(&ui, &app, true));
    ui.on_confirm_doctor_resize({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |checked| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.doctor_resize_confirmed = checked;
            fl.sync(&ui);
        }
    });
    ui.on_apply_doctor_resize(handler(&ui, &app, Flasher::start_doctor_resize));
    ui.on_start(handler(&ui, &app, Flasher::start));
    ui.on_confirm_unverified({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |checked| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.unverified_confirmed = checked;
            fl.sync(&ui);
        }
    });
    ui.on_confirm_downgrade({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |value| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.downgrade_text = value.to_string();
            fl.sync(&ui);
        }
    });
    ui.on_confirm_restore({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |value| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.restore_text = value.to_string();
            fl.sync(&ui);
        }
    });
    ui.on_cancel(handler(&ui, &app, |fl| {
        if let Some(r) = &fl.reporter {
            r.cancel();
        }
    }));
    ui.on_install_udev(handler(&ui, &app, Flasher::install_udev));
    ui.on_copy_udev(handler(&ui, &app, Flasher::copy_udev));
    #[cfg(windows)]
    ui.on_bind_driver(handler(&ui, &app, Flasher::bind_driver));
    ui.on_again(handler(&ui, &app, |fl| {
        fl.latest = None;
        fl.file = None;
        fl.log_copied = false;
        fl.go(Screen::Home);
    }));
    ui.on_copy_log(handler(&ui, &app, |fl| {
        let text = fl.log.iter().map(String::as_str).collect::<Vec<_>>().join("\n");
        if fl.copy(text).is_ok() {
            fl.log_copied = true;
        }
    }));
    ui.on_open_repo(|| {
        let _ = open::that_detached(format!("https://github.com/{}", release::REPO));
    });
    ui.on_check_studio_update(handler(&ui, &app, Flasher::check_studio_update));
    ui.on_open_studio_update({
        let app = app.clone();
        move || {
            if let Some(url) = app.borrow().update_release_url.clone() {
                let _ = open::that_detached(url);
            }
        }
    });
    ui.on_dismiss_update_toast(handler(&ui, &app, |fl| {
        fl.update_toast_visible = false;
    }));

    app.borrow_mut().sync(&ui);
    let auto_update_timer = Timer::default();
    auto_update_timer.start(TimerMode::SingleShot, Duration::from_secs(1), {
        let app = app.clone();
        move || {
            app.borrow_mut().start_studio_update_check(true);
        }
    });
    let timer = Timer::default();
    timer.start(TimerMode::Repeated, Duration::from_millis(100), {
        let (weak, app) = (ui.as_weak(), app.clone());
        move || {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if fl.tick() {
                fl.sync(&ui);
                fl.gif_studio
                    .update_timer(&ui, &app, fl.screen, fl.companion_running);
            }
        }
    });
    ui.show()?;
    center_window(&ui);
    ui.run()
}

fn center_window(ui: &AppWindow) {
    ui.window().with_winit_window(|w| {
        if let Some(monitor) = w.current_monitor().or_else(|| w.primary_monitor()) {
            let m_pos = monitor.position();
            let m_size = monitor.size();
            let w_size = w.outer_size();
            if w_size.width < m_size.width && w_size.height < m_size.height {
                let x = m_pos.x + ((m_size.width - w_size.width) / 2) as i32;
                let y = m_pos.y + ((m_size.height - w_size.height) / 2) as i32;
                w.set_outer_position(slint::winit_030::winit::dpi::PhysicalPosition::new(x, y));
            }
        }
    });
}

fn sky_presets_model() -> slint::ModelRc<SkyPresetItem> {
    let to_color = |[r, g, b]: [u8; 3]| slint::Color::from_rgb_u8(r, g, b);
    Rc::new(VecModel::from(sky_preset::PRESETS.iter().map(|preset| SkyPresetItem {
        name: preset.name.into(),
        description: preset.description.into(),
        swatch_top: to_color(preset.swatch_top),
        swatch_bottom: to_color(preset.swatch_bottom),
    }).collect::<Vec<_>>())).into()
}

fn install_drop_handler(ui: &AppWindow, app: &App) {
    let (weak, app) = (ui.as_weak(), app.clone());
    let pending = Rc::new(RefCell::new(Vec::new()));
    let batch_timer = Timer::default();
    ui.window().on_winit_window_event(move |_, event| {
        if let WindowEvent::DroppedFile(path) = event {
            pending.borrow_mut().push(path.clone());
            let (weak, app, pending) = (weak.clone(), app.clone(), pending.clone());
            // Winit emits one event per path. Batch a multi-file gesture before scanning.
            batch_timer.start(TimerMode::SingleShot, Duration::from_millis(80), move || {
                let Some(ui) = weak.upgrade() else { return };
                let mut fl = app.borrow_mut();
                fl.drop_sync_sources(std::mem::take(&mut *pending.borrow_mut()));
                fl.sync(&ui);
            });
        }
        EventResult::Propagate
    });
}

pub fn run(initial: Option<PathBuf>) {
    if let Err(e) = window(initial) {
        eprintln!(
            "Sorane Studio: cannot open a window ({e}); use the command line ({} --help)",
            env!("CARGO_BIN_NAME")
        );
        std::process::exit(1);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stage_badge_mapping() {
        assert_eq!(stage_badge_label("Copying the image to the player", true), "Uploading");
        assert_eq!(stage_badge_label("Uploading the image", true), "Uploading");
        assert_eq!(stage_badge_label("Checking FiiO's kernel and recovery", true), "Verifying");
        assert_eq!(stage_badge_label("Checking the uploaded image", true), "Verifying");
        assert_eq!(stage_badge_label("Verifying the rootfs", false), "Verifying");
        assert_eq!(stage_badge_label("Writing the NAND (discflash)", false), "Writing");
        assert_eq!(stage_badge_label("Writing the rootfs", false), "Writing");
        assert_eq!(stage_badge_label("Connecting to the player over Wi-Fi", true), "Preparing");
        assert_eq!(stage_badge_label("Restarting into the new image", true), "Preparing");
        assert_eq!(stage_badge_label("Starting", true), "Preparing");
    }

    #[test]
    fn state_flow_and_wifi_validation() {
        let log_model = Rc::new(VecModel::default());
        let mut fl = Flasher::new_with_profile(log_model, Profile::default(), None);
        assert_eq!(fl.screen, Screen::Home);

        fl.choose(Action::Update);
        assert_eq!(fl.screen, Screen::Source);
        assert_eq!(fl.action, Action::Update);
        assert!(!fl.can_next());

        fl.set_update_transport(UpdateTransport::Wifi);
        assert_eq!(fl.update_transport, UpdateTransport::Wifi);
        let (msg, tone, ready) = fl.connect_status();
        assert!(!ready);
        assert_eq!(tone, Tone::Muted);
        assert!(msg.contains("IP address"));

        fl.wifi_host = "bad host".into();
        let (_, tone, ready) = fl.connect_status();
        assert!(!ready);
        assert_eq!(tone, Tone::Danger);

        fl.wifi_host = "snowsky-disk-1234.local".into();
        let (msg, tone, ready) = fl.connect_status();
        assert!(ready);
        assert_eq!(tone, Tone::Ok);
        assert!(msg.contains("snowsky-disk-1234.local"));
    }

    #[test]
    fn prefill_and_discovered_device_selection() {
        let mut p = Profile::default();
        p.set_wifi_host("192.168.1.42", Some("Studio Disc"));
        let log_model = Rc::new(VecModel::default());
        let mut fl = Flasher::new_with_profile(log_model, p, None);
        assert_eq!(fl.wifi_host, "192.168.1.42");

        // Manual edit must not be overwritten when switching transport.
        fl.choose(Action::Update);
        fl.wifi_host.clear();
        fl.set_update_transport(UpdateTransport::Wifi);
        assert_eq!(fl.wifi_host, "192.168.1.42");

        fl.discovered_devices = vec![DiscoveredDevice {
            name: "snowsky-disk-a4c2".into(),
            host: "snowsky-disk-a4c2.local".into(),
            ip: Some("192.168.1.88".into()),
            port: 22,
            version: Some("1.0.2".into()),
            service: "_discfw._tcp".into(),
        }];
        fl.select_discovered_wifi(0);
        assert_eq!(fl.wifi_host, "snowsky-disk-a4c2.local");
        assert_eq!(fl.profile.host.as_deref(), Some("snowsky-disk-a4c2.local"));
        assert_eq!(fl.profile.label.as_deref(), Some("snowsky-disk-a4c2"));
    }

    #[test]
    fn companion_sync_and_settings_validation() {
        let mut p = Profile::default();
        p.set_wifi_host("snowsky-disk-a4c2.local", Some("Snowsky Disc A4C2"));
        let log_model = Rc::new(VecModel::default());
        let mut fl = Flasher::new_with_profile(log_model, p, None);

        fl.open_sync();
        assert_eq!(fl.screen, Screen::Sync);
        assert_eq!(fl.wifi_host, "snowsky-disk-a4c2.local");
        let (_, tone, ready) = fl.sync_status();
        assert!(!ready);
        assert_eq!(tone, Tone::Muted);

        let dir = std::env::temp_dir().join(format!("discfw-gui-sync-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        let track = dir.join("01.flac");
        std::fs::write(&track, b"flac").unwrap();

        fl.set_sync_sources(vec![track]);
        fl.sync_remote_dir = "/media/sd/../etc".into();
        let (_, tone, ready) = fl.sync_status();
        assert!(!ready);
        assert_eq!(tone, Tone::Danger);

        fl.sync_remote_dir = "/media/sd/Music".into();
        let (_, tone, ready) = fl.sync_status();
        assert!(ready);
        assert_eq!(tone, Tone::Ok);

        fl.open_settings_backup();
        assert_eq!(fl.screen, Screen::SettingsBackup);
        fl.inspect_settings_dir(dir.clone());
        let (_, tone, ready) = fl.settings_backup_status();
        assert!(ready);
        assert_eq!(tone, Tone::Ok);

        fl.set_settings_mode(SettingsMode::Restore);
        fl.busy = false;
        fl.settings_manifest = Some(SettingsBackupManifest {
            version: 1,
            created_at: "2026-12-30T18:00:00Z".into(),
            device_host: "snowsky-disk-a4c2.local".into(),
            device_label: None,
            remote_root: "/usr/data/discfw".into(),
            excluded: vec!["ssh/".into()],
            files: vec![],
        });
        let (_, tone, ready) = fl.settings_backup_status();
        assert!(!ready);
        assert_eq!(tone, Tone::Warn);
        fl.settings_restore_confirmed = true;
        let (_, tone, ready) = fl.settings_backup_status();
        assert!(ready);
        assert_eq!(tone, Tone::Ok);

        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn companion_hotreload_validation() {
        let mut p = Profile::default();
        p.set_wifi_host("snowsky-disk-a4c2.local", Some("Snowsky Disc A4C2"));
        let log_model = Rc::new(VecModel::default());
        let mut fl = Flasher::new_with_profile(log_model, p, None);

        fl.open_hotreload();
        assert_eq!(fl.screen, Screen::Hotreload);
        assert_eq!(fl.wifi_host, "snowsky-disk-a4c2.local");
        assert!(fl.hotreload_host_ready());
        let (_, tone, ready) = fl.hotreload_status();
        assert!(!ready);
        assert_eq!(tone, Tone::Muted);

        fl.wifi_host = "bad host".into();
        assert!(!fl.hotreload_host_ready());
        let (_, tone, ready) = fl.hotreload_status();
        assert!(!ready);
        assert_eq!(tone, Tone::Danger);

        fl.wifi_host = "snowsky-disk-a4c2.local".into();
        fl.hotreload_binary = Some(DiscuiBinaryInfo {
            path: PathBuf::from("output/target/usr/bin/discui"),
            file_name: "discui".into(),
            size: 3_145_728,
            sha256: "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef".into(),
        });
        let (msg, tone, ready) = fl.hotreload_status();
        assert!(ready);
        assert_eq!(tone, Tone::Ok);
        assert!(msg.contains("discui"));
    }

    #[test]
    fn library_doctor_gui_state_and_filtering() {
        let log_model = Rc::new(VecModel::default());
        let mut fl = Flasher::new_with_profile(log_model, Profile::default(), None);

        fl.open_library_doctor();
        assert_eq!(fl.screen, Screen::LibraryDoctor);
        assert!(!fl.doctor_resize_confirmed);

        let report = DoctorReport {
            root: PathBuf::from("/tmp/music"),
            scanned_at: "2026-12-31T12:00:00Z".into(),
            config: DoctorConfig::default(),
            summary: library_doctor::DoctorSummary {
                audio_files_scanned: 10,
                image_files_scanned: 2,
                oversized_cover_count: 1,
                resize_eligible_cover_count: 1,
                tag_path_issue_count: 1,
                tracks_missing_lrc: 1,
                ..Default::default()
            },
            cover_issues: vec![library_doctor::CoverIssue {
                rel_path: "Artist/Album/cover.jpg".into(),
                kind: library_doctor::CoverKind::Standalone,
                format: Some(library_doctor::ImageKind::Jpeg),
                width: Some(1600),
                height: Some(1600),
                bytes: 1_500_000,
                resize_eligible: true,
                reason: "1600x1600 exceeds 800x800".into(),
            }],
            tag_path_issues: vec![library_doctor::TagPathIssue {
                rel_path: "Artist/Album/01.mp3".into(),
                kind: library_doctor::TagIssueKind::MissingMetadata,
                severity: IssueSeverity::Warn,
                detail: "Missing album".into(),
            }],
            exact_duplicates: vec![],
            candidate_duplicates: vec![],
            missing_lrc: vec![library_doctor::MissingLrcItem {
                rel_path: "Artist/Album/01.mp3".into(),
                expected_lrc_rel_path: "Artist/Album/01.lrc".into(),
            }],
        };

        let plan = library_doctor::plan_cover_resizes(&report, 800, true);
        assert_eq!(plan.items.len(), 1);
        assert_eq!(doctor_items_model(Some(&report), DoctorCategory::All).row_count(), 3);
        assert_eq!(doctor_items_model(Some(&report), DoctorCategory::Covers).row_count(), 1);
        assert_eq!(doctor_items_model(Some(&report), DoctorCategory::Tags).row_count(), 1);
        assert_eq!(doctor_items_model(Some(&report), DoctorCategory::Duplicates).row_count(), 0);
        assert_eq!(doctor_items_model(Some(&report), DoctorCategory::Lyrics).row_count(), 1);

        fl.doctor_report = Some(report);
        fl.doctor_resize_plan = Some(plan);
        fl.set_doctor_category(DoctorCategory::Covers);
        assert_eq!(fl.doctor_category, DoctorCategory::Covers);
    }

    #[test]
    #[ignore = "renders headless Slint software previews when DISCFW_SCREENSHOT_DIR is set"]
    fn render_ui_screenshots() {
        use std::io::Write;
        use slint::platform::software_renderer::{MinimalSoftwareWindow, RepaintBufferType};
        use slint::platform::{Platform, WindowAdapter};

        struct HeadlessPlatform {
            window: Rc<MinimalSoftwareWindow>,
        }

        impl Platform for HeadlessPlatform {
            fn create_window_adapter(&self) -> Result<Rc<dyn WindowAdapter>, slint::PlatformError> {
                Ok(self.window.clone())
            }
        }

        let out_dir = PathBuf::from(
            std::env::var("DISCFW_SCREENSHOT_DIR").expect("set DISCFW_SCREENSHOT_DIR"),
        );
        std::fs::create_dir_all(&out_dir).unwrap();

        let window = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
        slint::platform::set_platform(Box::new(HeadlessPlatform {
            window: window.clone(),
        }))
        .unwrap();

        let ui = AppWindow::new().unwrap();
        ui.set_version(crate::VERSION.into());
        ui.set_repo(release::REPO.into());
        ui.set_has_pkexec(false);
        ui.set_udev_banner(false);

        let save = |name: &str, w: u32, h: u32| {
            window.set_size(slint::PhysicalSize::new(w, h));
            ui.show().unwrap();
            slint::platform::update_timers_and_animations();
            window.request_redraw();
            let mut buf = vec![slint::Rgb8Pixel::default(); (w * h) as usize];
            let drawn = window.draw_if_needed(|renderer| {
                renderer.render(&mut buf, w as usize);
            });
            assert!(drawn, "screenshot {name} was not rendered");
            let path = out_dir.join(format!("{name}.ppm"));
            let mut f = std::fs::File::create(path).unwrap();
            writeln!(f, "P6\n{w} {h}\n255").unwrap();
            let bytes: Vec<u8> = buf.iter().flat_map(|p| [p.r, p.g, p.b]).collect();
            f.write_all(&bytes).unwrap();
        };

        // 1. Home (default), Home (wide), and Home (with saved Disc profile)
        ui.set_screen(Screen::Home);
        save("home", 680, 740);
        save("home_wide", 960, 740);

        let mut sample_profile = Profile::default();
        sample_profile.record_backup_at(
            std::path::Path::new("C:/Backups/disc-2026-12-30"),
            "mtd2 backup (1024 blocks)",
            "a1b2c3d4e5f600001111222233334444",
            "Backup saved",
            true,
            "2026-12-30T16:40:00Z".into(),
        );
        sample_profile.record_firmware_op_at(
            "Update",
            "Wi-Fi",
            "discfw 1.0.2-sorane (182 blocks)",
            "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08",
            "Updated 117 of 182 blocks (65 unchanged blocks skipped) and verified SHA-256.",
            true,
            Some("snowsky-disk-a4c2.local"),
            Some("Snowsky Disc A4C2"),
            "2026-12-30T17:15:00Z".into(),
        );
        ui.set_profile_summary(profile_summary(&sample_profile));
        ui.set_history(history_model(&sample_profile));
        save("home_with_profile", 680, 740);

        // 2. Source (Update - Latest with downloaded release)
        ui.set_screen(Screen::Source);
        ui.set_action(Action::Update);
        ui.set_source(Source::Latest);
        ui.set_channel(Channel::Stable);
        ui.set_latest_image(ImageInfo {
            desc: "discfw 1.0.2-sorane (182 blocks)".into(),
            release: "Sorane Next v0.1.0".into(),
            path: "C:/Users/Edo/AppData/Local/discfw-flasher/cache/discfw-1.0.2.squashfs".into(),
            sha: "sha256 9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08".into(),
        });
        ui.set_can_next(true);
        save("source_update", 680, 740);

        // 3. Source (Update - Local file)
        ui.set_source(Source::File);
        ui.set_file_image(ImageInfo {
            desc: "discfw 1.0.2-dev (184 blocks)".into(),
            release: "".into(),
            path: "C:/Users/Edo/Downloads/discfw-next-dev.squashfs".into(),
            sha: "sha256 e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855".into(),
        });
        save("source_update_file", 680, 740);

        // 4. Connect (Update - Wi-Fi with mDNS scan results)
        ui.set_screen(Screen::Connect);
        ui.set_action(Action::Update);
        ui.set_source(Source::Latest);
        ui.set_update_transport(UpdateTransport::Wifi);
        ui.set_wifi_host("snowsky-disk-a4c2.local".into());
        ui.set_wifi_password("••••••••".into());
        ui.set_wifi_scanning(false);
        ui.set_wifi_scan_status("Found 2 Disc players — click to fill:".into());
        ui.set_discovered_devices(discovered_model(&[
            DiscoveredDevice {
                name: "snowsky-disk-a4c2".into(),
                host: "snowsky-disk-a4c2.local".into(),
                ip: Some("192.168.1.42".into()),
                port: 22,
                version: Some("1.0.2".into()),
                service: "_discfw._tcp".into(),
            },
            DiscoveredDevice {
                name: "snowsky-disk-7b19".into(),
                host: "snowsky-disk-7b19.local".into(),
                ip: Some("192.168.1.91".into()),
                port: 22,
                version: Some("1.0.1".into()),
                service: "_ssh._tcp".into(),
            },
        ]));
        ui.set_status("Ready to connect to snowsky-disk-a4c2.local.".into());
        ui.set_status_tone(Tone::Ok);
        ui.set_ready(true);
        save("connect_wifi", 680, 740);
        save("connect_wifi_scan", 680, 740);
        ui.set_backup_before_update(true);
        save("connect_wifi_with_backup", 680, 980);
        ui.set_backup_before_update(false);

        // 5. Connect (Install - Mask-ROM)
        ui.set_action(Action::Install);
        ui.set_status("Waiting for the Disc in mask-ROM mode…".into());
        ui.set_status_tone(Tone::Muted);
        ui.set_ready(false);
        save("connect_maskrom", 680, 740);

        // 6. Run (Update in progress with live ETA)
        ui.set_screen(Screen::Run);
        ui.set_action(Action::Update);
        ui.set_stage("Writing changed NAND blocks".into());
        ui.set_progress(0.64);
        ui.set_progress_text("64%  ·  0:42 elapsed  ·  ~0:24 left".into());
        ui.set_can_cancel(false);
        ui.set_log_expanded(true);
        let log = Rc::new(VecModel::from(vec![
            SharedString::from("— Connecting to snowsky-disk-a4c2.local"),
            SharedString::from("Connected via Ed25519 key authentication"),
            SharedString::from("— Uploading rootfs image (23.4 MiB)"),
            SharedString::from("SHA-256 verified on player"),
            SharedString::from("— Arming trial boot from /usr/data/discfw/boot"),
            SharedString::from("Player restarted into trial image"),
            SharedString::from("— Writing changed NAND blocks"),
            SharedString::from("discflash: 117 / 182 blocks written"),
        ]));
        ui.set_log(log.clone().into());
        save("run", 680, 740);
        save("run_with_eta", 680, 740);

        // 7. Done (Success with recent history)
        ui.set_screen(Screen::Done);
        ui.set_done_ok(true);
        let update_summary = Rc::new(VecModel::from(vec![
            SharedString::from("Updated 117 of 182 blocks (65 unchanged blocks skipped) and verified SHA-256."),
            SharedString::from("The player now runs the new version and starts it from the NAND from now on."),
        ]));
        ui.set_result(update_summary.clone().into());
        save("done", 680, 740);
        save("done_history", 680, 740);
        update_summary.push("Settings backup saved to C:/Users/Edo/AppData/Local/discfw-flasher/settings-backups/2026-12-30T17-15-00Z".into());
        save("done_with_settings_backup", 680, 740);

        // 8. Done (Failed)
        ui.set_action(Action::Install);
        ui.set_done_ok(false);
        ui.set_error("USB write failed: device disconnected during block check.".into());
        ui.set_advice("Nothing was written; the Disc still has its previous system.".into());
        save("done_failed", 680, 740);

        // 9. Home with Companion Tools & updated Profile
        sample_profile.record_sync_at(
            "/media/sd/Music",
            "14 files (11 audio, 3 lyrics) · 312.4 MiB",
            "Synced 14 files",
            true,
            Some("snowsky-disk-a4c2.local"),
            Some("Snowsky Disc A4C2"),
            "2026-12-30T18:05:00Z".into(),
        );
        sample_profile.record_settings_backup_at(
            std::path::Path::new("C:/Backups/disc-settings"),
            "7 files (settings, 3 EQ presets, 2 playlists) · 4.8 KiB",
            "Saved 7 files",
            true,
            Some("snowsky-disk-a4c2.local"),
            Some("Snowsky Disc A4C2"),
            "2026-12-30T18:10:00Z".into(),
        );
        ui.set_profile_summary(profile_summary(&sample_profile));
        ui.set_history(history_model(&sample_profile));
        ui.set_screen(Screen::Home);
        save("home_with_tools", 680, 980);

        // 10. Sync Music & Lyrics screen
        ui.set_screen(Screen::Sync);
        ui.set_sync_remote_dir("/media/sd/Music".into());
        ui.set_wifi_host("snowsky-disk-a4c2.local".into());
        ui.set_wifi_password("".into());
        ui.set_wifi_scanning(false);
        ui.set_wifi_scan_status("Found 1 Disc player — click to fill:".into());
        ui.set_discovered_devices(discovered_model(&[DiscoveredDevice {
            name: "snowsky-disk-a4c2".into(),
            host: "snowsky-disk-a4c2.local".into(),
            ip: Some("192.168.1.42".into()),
            port: 22,
            version: Some("1.0.2".into()),
            service: "_discfw._tcp".into(),
        }]));
        ui.set_sync_source_summary("".into());
        ui.set_sync_source_detail("".into());
        ui.set_status("".into());
        ui.set_companion_running(false);
        ui.set_companion_done(false);
        ui.set_companion_ready(false);
        save("sync_drop_target", 680, 900);
        ui.set_sync_source_summary("14 files (11 audio, 3 lyrics) · 312.4 MiB".into());
        ui.set_sync_source_detail("C:/Users/Edo/Music/Joe Hisaishi - Studio Ghibli".into());
        ui.set_companion_running(true);
        ui.set_companion_done(false);
        ui.set_companion_ready(true);
        ui.set_can_cancel(true);
        ui.set_stage("Uploading music & lyrics over Wi-Fi".into());
        ui.set_progress(0.68);
        ui.set_progress_text("68%  ·  0:34 elapsed  ·  ~0:16 left".into());
        ui.set_log_expanded(true);
        let sync_log = Rc::new(VecModel::from(vec![
            SharedString::from("— Connecting to the Disc over Wi-Fi"),
            SharedString::from("authenticated with SSH key"),
            SharedString::from("remounting /media/sd read-write for sync"),
            SharedString::from("— Uploading music & lyrics over Wi-Fi"),
            SharedString::from("[10/14] Joe Hisaishi/10 - Path of the Wind.flac (24.1 MiB)"),
            SharedString::from("[11/14] Joe Hisaishi/10 - Path of the Wind.lrc (1.4 KiB)"),
        ]));
        ui.set_log(sync_log.into());
        save("sync_screen", 680, 1120);

        // 11. Settings Backup / Restore screen
        ui.set_screen(Screen::SettingsBackup);
        ui.set_settings_mode(SettingsMode::Restore);
        ui.set_settings_dir("C:/Users/Edo/Backups/disc-settings".into());
        ui.set_settings_backup_info(ImageInfo {
            desc: "7 files (settings, 3 EQ presets, 2 playlists) · 4.8 KiB".into(),
            release: "from snowsky-disk-a4c2.local · 2026-12-30 18:10".into(),
            path: "C:/Users/Edo/Backups/disc-settings".into(),
            sha: "manifest v1 · 7 files SHA-256 verified".into(),
        });
        ui.set_settings_restore_confirmed(true);
        ui.set_companion_running(false);
        ui.set_companion_done(true);
        ui.set_done_ok(true);
        ui.set_companion_ready(true);
        ui.set_stage("Completed".into());
        ui.set_progress(1.0);
        ui.set_progress_text("100%  ·  0:02 elapsed".into());
        ui.set_result(
            Rc::new(VecModel::from(vec![SharedString::from(
                "Restored 7 setting/preset/playlist files (4.8 KiB) to /usr/data/discfw on snowsky-disk-a4c2.local. Restart the Disc if UI or system settings do not reload immediately.",
            )]))
            .into(),
        );
        let bak_log = Rc::new(VecModel::from(vec![
            SharedString::from("— Verifying local settings backup"),
            SharedString::from("— Connecting to the Disc over Wi-Fi"),
            SharedString::from("authenticated with SSH key"),
            SharedString::from("— Restoring settings, EQ presets, and playlists"),
            SharedString::from("[1/7] settings (1.9 KiB)"),
            SharedString::from("[2/7] eq/Studio.txt (312 B)"),
            SharedString::from("[7/7] mpd/playlists/Favorites.m3u (640 B)"),
        ]));
        ui.set_log(bak_log.into());
        save("settings_backup_screen", 680, 1250);

        // 12. Hot-Reload UI (discui) screen
        ui.set_screen(Screen::Hotreload);
        ui.set_hotreload_info(ImageInfo {
            desc: "discui · 3.1 MiB".into(),
            release: "ELF binary · stages at /tmp/discui.new -> /usr/bin/discui".into(),
            path: "C:/Users/Edo/Project/sorane/output/target/usr/bin/discui".into(),
            sha: "sha256 4d6f8b2e1c90a43e1f78c5d9e2034a6b7c8d9e0f1a2b3c4d5e6f7a8b9c0d1e2f".into(),
        });
        ui.set_hotreload_host_ready(true);
        ui.set_wifi_host("snowsky-disk-a4c2.local".into());
        ui.set_wifi_password("".into());
        ui.set_wifi_scanning(false);
        ui.set_wifi_scan_status("Found 1 Disc player — click to fill:".into());
        ui.set_discovered_devices(discovered_model(&[DiscoveredDevice {
            name: "snowsky-disk-a4c2".into(),
            host: "snowsky-disk-a4c2.local".into(),
            ip: Some("192.168.1.42".into()),
            port: 22,
            version: Some("1.0.2".into()),
            service: "_discfw._tcp".into(),
        }]));
        ui.set_status("Ready to hot-reload discui · 3.1 MiB onto /usr/bin/discui on snowsky-disk-a4c2.local.".into());
        ui.set_status_tone(Tone::Ok);
        ui.set_companion_running(false);
        ui.set_companion_done(true);
        ui.set_done_ok(true);
        ui.set_companion_ready(true);
        ui.set_stage("Completed".into());
        ui.set_progress(1.0);
        ui.set_progress_text("100%  ·  0:02 elapsed".into());
        ui.set_result(
            Rc::new(VecModel::from(vec![
                SharedString::from("Hot-reloaded discui (3.1 MiB) onto /usr/bin/discui via /tmp/discui.new on snowsky-disk-a4c2.local (respawned PID 412)."),
                SharedString::from("Only discui was restarted (mpd, discsys, and mq_player stayed running). Rebooting the Disc restores the flashed squashfs UI, or click Revert to flashed UI."),
            ]))
            .into(),
        );
        let hr_log = Rc::new(VecModel::from(vec![
            SharedString::from("— Validating discui ELF binary"),
            SharedString::from("validated discui (3.1 MiB, sha256 4d6f8b2e1c90)"),
            SharedString::from("— Connecting to the Disc over Wi-Fi"),
            SharedString::from("authenticated with SSH key"),
            SharedString::from("— Uploading discui binary over Wi-Fi"),
            SharedString::from("staged /tmp/discui.new (3250585 bytes, mode 0755)"),
            SharedString::from("bind-mounted /tmp/discui.new -> /usr/bin/discui"),
            SharedString::from("discui respawned by init (PID 412)"),
        ]));
        ui.set_log(hr_log.into());
        save("hotreload_screen", 680, 1340);

        ui.set_screen(Screen::SkyPresets);
        ui.set_sky_presets(sky_presets_model());
        ui.set_sky_selected(1);
        ui.set_sky_active("Open Sky Default".into());
        ui.set_status("".into());
        ui.set_companion_done(false);
        ui.set_log(Rc::new(VecModel::<SharedString>::default()).into());
        save("sky_presets", 680, 980);

        // 13. Library Doctor screen
        ui.set_screen(Screen::LibraryDoctor);
        ui.set_doctor_root("E:/Music".into());
        ui.set_doctor_running(false);
        ui.set_doctor_has_report(true);
        ui.set_doctor_category(DoctorCategory::All);
        ui.set_doctor_tracks_count(1240);
        ui.set_doctor_covers_count(4);
        ui.set_doctor_tags_count(7);
        ui.set_doctor_dups_count(2);
        ui.set_doctor_lyrics_count(318);
        ui.set_doctor_summary_line(
            "1240 tracks, 86 images · 4 cover issues, 7 tag/path issues, 2 duplicate groups, 318 missing .lrc"
                .into(),
        );
        ui.set_doctor_items(
            Rc::new(VecModel::from(vec![
                DoctorResultItem {
                    category: "Cover (resizable)".into(),
                    tone: Tone::Warn,
                    path: "Joe Hisaishi/Totoro/cover.jpg".into(),
                    detail: "2000x2000 exceeds 800x800; 2.4 MiB exceeds 1.0 MiB".into(),
                },
                DoctorResultItem {
                    category: "Mojibake / encoding".into(),
                    tone: Tone::Warn,
                    path: "Various/03 Track.mp3".into(),
                    detail: "UTF-8 bytes stored in ISO-8859-1 ID3v2 frame".into(),
                },
                DoctorResultItem {
                    category: "Exact duplicate".into(),
                    tone: Tone::Warn,
                    path: "A/01.flac  |  B/01.flac".into(),
                    detail: "2 identical files · 28.4 MiB each · sha256 9f86d081884c".into(),
                },
            ]))
            .into(),
        );
        ui.set_doctor_resize_count(1);
        ui.set_doctor_resize_summary(
            "1 standalone cover file (2.4 MiB) planned for resize <= 800x800 (saving *.orig backups)".into(),
        );
        ui.set_doctor_resize_previews(
            Rc::new(VecModel::from(vec![SharedString::from(
                "Joe Hisaishi/Totoro/cover.jpg: 2000x2000 -> 800x800 (2.4 MiB) -> .orig",
            )]))
            .into(),
        );
        ui.set_doctor_resize_confirmed(false);
        save("library_doctor_screen", 680, 1280);

        ui.set_screen(Screen::TagCoverFixer);
        ui.set_fixer_root("E:/Music".into());
        ui.set_fixer_track("Example Album/01 First Track.flac".into());
        ui.set_fixer_access("Native FLAC · Tags and cover".into());
        ui.set_fixer_writable(true);
        ui.set_fixer_can_preview(true);
        ui.set_fixer_can_apply(true);
        ui.set_fixer_fields(Rc::new(VecModel::from(vec![
            FixerField {
                label: "Title".into(),
                value: "First Track".into(),
                saved: "".into(),
                suggestion: "".into(),
            },
            FixerField {
                label: "Artist".into(),
                value: "BeyoncÃ©".into(),
                saved: "".into(),
                suggestion: "High confidence: \"BeyoncÃ©\" → \"Beyoncé\"".into(),
            },
        ])).into());
        ui.set_fixer_report(Rc::new(VecModel::from(vec![
            SharedString::from("PREVIEW · Example Album/01 First Track.flac\nArtist: [\"BeyoncÃ©\"] → [\"Beyoncé\"]"),
        ])).into());
        save("tag_cover_fixer_screen", 680, 1100);

        // 14. Community Preset Packs screen
        let sample_pack = preset_pack::builtin_packs().into_iter().next().unwrap();
        let mut cur_settings = std::collections::BTreeMap::new();
        cur_settings.insert("ui.theme".into(), "opensky".into());
        cur_settings.insert("ui.brightness".into(), "30".into());
        let sample_preview = preset_pack::preview_against_device_state(
            &sample_pack,
            &cur_settings,
            Some("default"),
        );
        ui.set_screen(Screen::PresetPacks);
        ui.set_builtin_pack_names(builtin_pack_names_model());
        ui.set_builtin_pack_selected(0);
        ui.set_preset_pack_info(preset_pack_info(Some(&sample_pack), None));
        ui.set_preset_pack_has_preview(true);
        ui.set_preset_pack_preview_summary(sample_preview.describe().into());
        ui.set_preset_pack_changed_count(sample_preview.changed_count() as i32);
        ui.set_preset_pack_diff(pack_diff_model(Some(&sample_preview)));
        ui.set_preset_pack_backup_before_apply(true);
        ui.set_preset_pack_apply_confirmed(true);
        ui.set_preset_pack_can_rollback(true);
        ui.set_preset_pack_host_ready(true);
        ui.set_pack_export_name("My Sorane Pack".into());
        ui.set_pack_export_author("Sorane User".into());
        ui.set_pack_export_description("Evening warm dark theme".into());
        ui.set_status("Ready to apply \"Tokyo Dusk Minimal\" to snowsky-disk-a4c2.local.".into());
        ui.set_status_tone(Tone::Ok);
        save("preset_packs_screen", 680, 1340);

        // 15. Theme Studio screen
        ui.set_screen(Screen::ThemeStudio);
        ui.set_studio_starters(theme_studio::starter_model());
        theme_studio::ThemeEditor::new().sync(&ui, "");
        save("theme_studio", 960, 1460);

        // 16. Revamped desktop & compact laptop shell captures
        ui.set_screen(Screen::Home);
        ui.set_log_expanded(false);
        save("home_desktop", 980, 680);
        save("home_compact_laptop", 880, 600);

        // 17. Device & Logs screen
        ui.set_screen(Screen::Device);
        ui.set_wifi_host("snowsky-disk-a4c2.local".into());
        ui.set_wifi_scan_status("Found 1 Disc player — click to fill:".into());
        ui.set_log_expanded(false);
        save("device_screen", 980, 680);

        // 18. GIF & Asset Studio screen
        ui.set_screen(Screen::GifStudio);
        theme_studio::ThemeEditor::new().sync_preview(&ui);
        gif_studio::GifStudio::new().sync(&ui, "snowsky-disk-a4c2.local");
        save("gif_studio", 960, 1120);
    }

    #[test]
    fn gif_studio_gui_state_and_timer_guard() {
        let mut p = Profile::default();
        p.set_wifi_host("snowsky-disk-a4c2.local", Some("Snowsky Disc A4C2"));
        let log_model = Rc::new(VecModel::default());
        let mut fl = Flasher::new_with_profile(log_model, p, None);

        fl.open_gif_studio();
        assert_eq!(fl.screen, Screen::GifStudio);
        assert_eq!(fl.wifi_host, "snowsky-disk-a4c2.local");
        assert!(!fl.gif_studio.should_animate(fl.screen, fl.companion_running));

        let (_, tone, ready) = fl.connect_status();
        assert!(!ready);
        assert_eq!(tone, Tone::Muted);

        fl.go(Screen::Home);
        assert_eq!(fl.screen, Screen::Home);
        assert!(!fl.gif_studio.should_animate(fl.screen, fl.companion_running));
    }

    #[test]
    fn companion_preset_pack_validation() {
        let mut p = Profile::default();
        p.set_wifi_host("snowsky-disk-a4c2.local", Some("Snowsky Disc A4C2"));
        let log_model = Rc::new(VecModel::default());
        let mut fl = Flasher::new_with_profile(log_model, p, None);

        fl.open_preset_packs();
        assert_eq!(fl.screen, Screen::PresetPacks);
        assert!(fl.hotreload_host_ready());
        let (_, tone, ready) = fl.preset_pack_status();
        assert!(!ready);
        assert_eq!(tone, Tone::Muted);

        fl.select_builtin_pack(0);
        assert!(fl.loaded_pack.is_some());
        let (_, tone, ready) = fl.preset_pack_status();
        assert!(ready);
        assert_eq!(tone, Tone::Muted);

        let pack = fl.loaded_pack.clone().unwrap();
        let preview = preset_pack::preview_against_device_state(
            &pack,
            &std::collections::BTreeMap::new(),
            Some("default"),
        );
        fl.pack_preview = Some(preview);
        let (_, tone, ready) = fl.preset_pack_status();
        assert!(!ready);
        assert_eq!(tone, Tone::Warn);

        fl.pack_apply_confirmed = true;
        let (_, tone, ready) = fl.preset_pack_status();
        assert!(ready);
        assert_eq!(tone, Tone::Ok);
    }
}
