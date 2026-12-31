use std::io;
use std::path::{Path, PathBuf};
use std::rc::Rc;
use std::sync::mpsc::{self, Receiver, TryRecvError};

use discfw_flasher_core::library_doctor::AUDIO_EXTS;
use discfw_flasher_core::tag_fixer::{
    self, CoverAction, CoverFormat, Field, FixResult, PreviewItem, TagEdit, TrackInfo,
};
use slint::{ComponentHandle, SharedString, VecModel};

use super::{App, AppWindow, FixerField, Screen, handler};

enum Job {
    Selected(io::Result<(PathBuf, Option<PathBuf>, Option<TrackInfo>)>),
    Preview(Vec<PreviewItem>),
    Applied(Vec<FixResult>, Option<TrackInfo>),
}

pub(super) struct Fixer {
    pub(super) from_doctor: bool,
    root: Option<PathBuf>,
    track: Option<PathBuf>,
    info: Option<TrackInfo>,
    edits: [Option<String>; 8],
    cover_source: Option<PathBuf>,
    optimize: bool,
    png: bool,
    backup: bool,
    fields_dirty: bool,
    job: Option<Receiver<Job>>,
    report: Vec<String>,
    preview: Vec<PreviewItem>,
    status: String,
}

impl Default for Fixer {
    fn default() -> Self {
        Self {
            from_doctor: false,
            root: None,
            track: None,
            info: None,
            edits: Default::default(),
            cover_source: None,
            optimize: false,
            png: false,
            backup: true,
            fields_dirty: true,
            job: None,
            report: Vec::new(),
            preview: Vec::new(),
            status: String::new(),
        }
    }
}

impl Fixer {
    pub(super) fn busy(&self) -> bool {
        self.job.is_some()
    }

    fn work(&mut self, status: &str, run: impl FnOnce() -> Job + Send + 'static) {
        let (tx, rx) = mpsc::channel();
        self.job = Some(rx);
        self.status = status.into();
        std::thread::spawn(move || {
            let _ = tx.send(run());
        });
    }

    pub(super) fn select_folder(&mut self, path: PathBuf) {
        self.invalidate();
        self.work("Checking folder…", move || {
            Job::Selected(tag_fixer::checked_root(&path).map(|root| (root, None, None)))
        });
    }

    fn select_track(&mut self, path: PathBuf) {
        self.invalidate();
        let root = self.root.clone();
        self.work("Reading track tags…", move || {
            Job::Selected((|| {
                let parent = path.parent().ok_or_else(|| io::Error::other("Choose a track file"))?;
                let parent = tag_fixer::checked_root(parent)?;
                let track = parent.join(path.file_name().ok_or_else(|| io::Error::other("Choose a track file"))?);
                let root = root.unwrap_or(parent);
                let relative = track.strip_prefix(&root)
                    .map_err(|_| io::Error::other("Choose a track inside the selected folder, or change the folder first"))?
                    .to_owned();
                let info = tag_fixer::inspect(&root, &relative)?;
                Ok((root, Some(relative), Some(info)))
            })())
        });
    }

    fn invalidate(&mut self) {
        self.preview.clear();
        self.report.clear();
        self.status.clear();
    }

    fn edits(&self) -> Vec<TagEdit> {
        Field::ALL.into_iter().zip(&self.edits).filter_map(|(field, entry)| {
            entry.as_ref().map(|value| TagEdit { field, value: (!value.is_empty()).then(|| value.clone()) })
        }).collect()
    }

    fn cover_format(&self) -> CoverFormat {
        if self.png { CoverFormat::Png } else { CoverFormat::Jpeg }
    }

    fn preview(&mut self) {
        if self.busy() {
            return;
        }
        let Some(root) = self.root.clone() else { return };
        let track = self.track.clone();
        let edits = self.edits();
        let cover = (self.optimize || self.cover_source.is_some()).then(|| CoverAction {
            source: self.cover_source.clone(), format: self.cover_format(),
        });
        self.invalidate();
        self.work("Preparing dry-run preview…", move || {
            let mut items = Vec::new();
            if let Some(relative) = &track
                && (!edits.is_empty() || cover.is_none())
            {
                items.push(tag_fixer::preview_tags(&root, relative, &edits));
            }
            if let Some(cover) = cover {
                let folder = track.as_deref().and_then(Path::parent).unwrap_or(Path::new(""));
                items.push(tag_fixer::preview_cover(&root, folder, &cover));
            }
            Job::Preview(items)
        });
    }

    fn apply(&mut self) {
        if self.busy() || !self.preview.iter().any(|item| matches!(item, PreviewItem::Change(_))) {
            return;
        }
        let items = std::mem::take(&mut self.preview);
        let backup = self.backup;
        let root = self.root.clone();
        let track = self.track.clone();
        self.report.clear();
        self.work("Verifying and saving local files…", move || {
            let results = items.into_iter().map(|item| match item {
                PreviewItem::Change(preview) => preview.apply(backup),
                PreviewItem::Status(status) => status,
            }).collect();
            let info = root.zip(track).and_then(|(root, track)| tag_fixer::inspect(&root, &track).ok());
            Job::Applied(results, info)
        });
    }

    pub(super) fn tick(&mut self) -> bool {
        let Some(receiver) = &self.job else { return false };
        let job = match receiver.try_recv() {
            Ok(job) => job,
            Err(TryRecvError::Empty) => return false,
            Err(TryRecvError::Disconnected) => {
                self.job = None;
                self.status = "FAILED · The file operation ended without a result. Inspect the folder before retrying.".into();
                return true;
            }
        };
        self.job = None;
        self.status.clear();
        match job {
            Job::Selected(Ok((root, track, info))) => {
                self.root = Some(root);
                self.track = track;
                self.info = info;
                self.edits = Default::default();
                self.cover_source = None;
                self.optimize = false;
                self.fields_dirty = true;
            }
            Job::Selected(Err(e)) => self.status = format!("FAILED · {e}"),
            Job::Preview(items) => {
                self.report = items.iter().map(|item| match item {
                    PreviewItem::Change(preview) => {
                        format!("PREVIEW · {}\n{}", preview.path().display(), preview.detail)
                    }
                    PreviewItem::Status(result) => format_result(result),
                }).collect();
                self.preview = items;
                self.status = "Dry run complete. Review the listed changes before applying.".into();
            }
            Job::Applied(results, info) => {
                self.report = results.iter().map(format_result).collect();
                self.info = info;
                self.edits = Default::default();
                self.cover_source = None;
                self.optimize = false;
                self.fields_dirty = true;
            }
        }
        true
    }

    fn proposal(&self, index: usize) -> Option<tag_fixer::MojibakeSuggestion> {
        let values = self.info.as_ref()?.values.get(index)?;
        match &values[..] {
            [one] => tag_fixer::suggest_mojibake(one),
            _ => None,
        }
    }

    pub(super) fn sync(&mut self, ui: &AppWindow) {
        ui.set_fixer_busy(self.busy());
        ui.set_fixer_root(self.root.as_deref().map(|p| p.display().to_string()).unwrap_or_default().into());
        ui.set_fixer_track(self.track.as_deref().map(|p| p.display().to_string()).unwrap_or_default().into());
        ui.set_fixer_access(self.info.as_ref().map(|info| match &info.read_only {
            Some(reason) => format!("{} · Sidecar-only / read-only. {reason}", info.format),
            None => format!("{} · Tags and cover", info.format),
        }).unwrap_or_default().into());
        ui.set_fixer_writable(self.info.as_ref().is_some_and(|info| info.read_only.is_none()));
        ui.set_fixer_png(self.png);
        ui.set_fixer_backup(self.backup);
        let cover = if let Some(source) = &self.cover_source {
            format!("Use {} → {}", source.display(), self.cover_format().filename())
        } else if self.optimize {
            format!("Optimize existing {}", self.cover_format().filename())
        } else {
            String::new()
        };
        ui.set_fixer_cover(cover.into());
        ui.set_fixer_can_preview(self.root.is_some()
            && (self.track.is_some() || self.optimize || self.cover_source.is_some()));
        ui.set_fixer_can_apply(self.preview.iter().any(|item| matches!(item, PreviewItem::Change(_))));
        ui.set_fixer_status(self.status.as_str().into());
        ui.set_fixer_report(Rc::new(VecModel::from(self.report.iter().map(|s| SharedString::from(s.as_str())).collect::<Vec<_>>())).into());
        if self.fields_dirty {
            self.fields_dirty = false;
            let fields = self.info.as_ref().map(|info| Field::ALL.iter().enumerate().map(|(index, field)| {
                let values = &info.values[index];
                let value = self.edits[index].as_ref().or_else(|| values.first());
                let proposal = self.proposal(index);
                FixerField {
                    label: field.label().into(),
                    value: value.map(String::as_str).unwrap_or_default().into(),
                    saved: if values.len() > 1 { format!("Stored values: {values:?}").into() } else { "".into() },
                    suggestion: proposal.map(|p| format!("{} confidence: {:?} → {:?}", p.confidence, p.before, p.after))
                        .unwrap_or_default().into(),
                }
            }).collect::<Vec<_>>()).unwrap_or_default();
            ui.set_fixer_fields(Rc::new(VecModel::from(fields)).into());
        }
    }
}

fn format_result(result: &FixResult) -> String {
    format!("{} · {}\n{}", result.outcome.label(), result.path.display(), result.detail)
}

#[derive(Clone, Copy)]
enum Picker {
    Folder,
    Track,
    Cover,
}

fn pick(ui: &AppWindow, app: &App, picker: Picker) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        let fl = app.borrow();
        if fl.screen != Screen::TagCoverFixer || fl.fixer.busy() {
            return;
        }
        let mut dialog = rfd::AsyncFileDialog::new();
        if let Some(root) = &fl.fixer.root {
            dialog = dialog.set_directory(root);
        }
        let dialog = match picker {
            Picker::Folder => dialog.set_title("Choose a music folder or mounted SD card"),
            Picker::Track => dialog.set_title("Choose a track").add_filter("Audio files", AUDIO_EXTS),
            Picker::Cover => dialog.set_title("Choose a cover image").add_filter("JPEG or PNG", &["jpg", "jpeg", "png"]),
        };
        let (weak, app) = (weak.clone(), app.clone());
        let _ = slint::spawn_local(async move {
            let selected = match picker {
                Picker::Folder => dialog.pick_folder().await,
                Picker::Track | Picker::Cover => dialog.pick_file().await,
            };
            let (Some(ui), Some(file)) = (weak.upgrade(), selected) else { return };
            let mut fl = app.borrow_mut();
            if fl.screen != Screen::TagCoverFixer || fl.fixer.busy() {
                return;
            }
            let path = file.path().to_owned();
            match picker {
                Picker::Folder => fl.fixer.select_folder(path),
                Picker::Track => fl.fixer.select_track(path),
                Picker::Cover => {
                    fl.fixer.invalidate();
                    fl.fixer.cover_source = Some(path);
                    fl.fixer.optimize = false;
                }
            }
            fl.sync(&ui);
        });
    }
}

pub(super) fn bind(ui: &AppWindow, app: &App) {
    ui.on_open_fixer(handler(ui, app, |fl| {
        if fl.busy || fl.companion_running || fl.doctor_running || fl.fixer.busy() {
            return;
        }
        let from_doctor = fl.screen == Screen::LibraryDoctor;
        fl.fixer = Fixer::default();
        fl.fixer.from_doctor = from_doctor;
        if from_doctor && let Some(root) = fl.doctor_root.clone() {
            fl.fixer.select_folder(root);
        }
        fl.go(Screen::TagCoverFixer);
    }));
    ui.on_fixer_pick_folder(pick(ui, app, Picker::Folder));
    ui.on_fixer_pick_track(pick(ui, app, Picker::Track));
    ui.on_fixer_pick_cover(pick(ui, app, Picker::Cover));
    ui.on_fixer_optimize(handler(ui, app, |fl| {
        fl.fixer.invalidate();
        fl.fixer.cover_source = None;
        fl.fixer.optimize = true;
    }));
    ui.on_fixer_clear_cover(handler(ui, app, |fl| {
        fl.fixer.invalidate();
        fl.fixer.cover_source = None;
        fl.fixer.optimize = false;
    }));
    ui.on_fixer_preview(handler(ui, app, |fl| fl.fixer.preview()));
    ui.on_fixer_apply(handler(ui, app, |fl| fl.fixer.apply()));
    ui.on_fixer_format({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |png| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if !fl.fixer.busy() {
                fl.fixer.png = png;
                fl.fixer.invalidate();
                fl.sync(&ui);
            }
        }
    });
    ui.on_fixer_set_backup({
        let app = app.clone();
        move |backup| {
            let mut fl = app.borrow_mut();
            if !fl.fixer.busy() {
                fl.fixer.backup = backup;
            }
        }
    });
    ui.on_fixer_edit({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |index, value| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if !fl.fixer.busy() && let Some(entry) = fl.fixer.edits.get_mut(index as usize) {
                *entry = Some(value.to_string());
                fl.fixer.invalidate();
                fl.fixer.sync(&ui);
            }
        }
    });
    ui.on_fixer_suggest({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |index| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            let index = index as usize;
            if !fl.fixer.busy() && let Some(proposal) = fl.fixer.proposal(index) {
                fl.fixer.edits[index] = Some(proposal.after);
                fl.fixer.fields_dirty = true;
                fl.fixer.invalidate();
                fl.fixer.sync(&ui);
            }
        }
    });
}
