//! Read-only music library auditor ("Library Doctor") with opt-in atomic cover resizing.
//!
//! Designed for large (50k+ track) PC or mounted SD-card music collections targeting
//! the FiiO SNOWSKY DISC (`117.5 MiB` usable RAM, FAT32/exFAT + MPD).
//!
//! Safety invariants:
//! - Scanning and duplicate detection are strictly read-only.
//! - Symlinks are never followed (prevents directory cycles and root-escape).
//! - File reads and hashing use fixed bounded buffers; issue vectors are capped while
//!   retaining exact totals and truncation indicators.
//! - Cover-art resizing is opt-in only (`confirm_apply: true`), restricted to recognized
//!   standalone cover filenames (`.jpg`, `.jpeg`, `.png`) whose canonical path and parent
//!   chain remain inside the chosen root, creating `.orig` backups and writing atomically.

use std::collections::{BTreeMap, HashMap, HashSet};
use std::fs::{self, File, OpenOptions};
use std::io::{BufReader, Cursor, Read, Seek, SeekFrom, Write};
use std::path::{Component, Path, PathBuf};

use image::imageops::FilterType;
use image::{DynamicImage, ImageFormat, ImageReader};
use serde_json::json;
use sha2::{Digest, Sha256};

use crate::image::hex;
use crate::ssh::sync::format_bytes;
use crate::{Error, Reporter, Result, utc_now_iso8601};

pub const AUDIO_EXTS: &[&str] = &[
    "flac", "mp3", "m4a", "ogg", "opus", "wav", "aiff", "aif", "wv", "ape",
];
pub const STANDALONE_IMAGE_EXTS: &[&str] = &["jpg", "jpeg", "png", "webp", "gif", "bmp"];
pub const COVER_STEMS: &[&str] = &[
    "cover",
    "folder",
    "front",
    "album",
    "albumart",
    "albumartsmall",
    "art",
    "jacket",
    "poster",
    "disc",
    "cd",
    "thumb",
];
pub const LYRICS_EXTS: &[&str] = &["lrc", "elrc"];

pub const DEFAULT_MAX_COVER_DIM: u32 = 800;
pub const DEFAULT_MAX_COVER_BYTES: u64 = 1024 * 1024;
pub const DEFAULT_MAX_REL_PATH_BYTES: usize = 240;
pub const DEFAULT_MAX_FILENAME_BYTES: usize = 200;
pub const DEFAULT_MAX_ITEMS_PER_CATEGORY: usize = 500;
pub const HASH_BUF_SIZE: usize = 64 * 1024;

const MAX_TAG_READ_BYTES: usize = 512 * 1024;
const MAX_SINGLE_FRAME_BYTES: usize = 64 * 1024;
const MAX_TAG_ITEMS: usize = 1024;
const MAX_DECODE_FILE_BYTES: u64 = 32 * 1024 * 1024;
const MAX_DECODE_DIM: u32 = 16_384;
const MAX_DECODE_PIXELS: u64 = 100_000_000;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DoctorConfig {
    pub max_cover_dim: u32,
    pub max_cover_bytes: u64,
    pub max_embedded_cover_dim: u32,
    pub max_embedded_cover_bytes: u64,
    pub max_rel_path_bytes: usize,
    pub max_filename_bytes: usize,
    pub max_items_per_category: usize,
}

impl Default for DoctorConfig {
    fn default() -> Self {
        Self {
            max_cover_dim: DEFAULT_MAX_COVER_DIM,
            max_cover_bytes: DEFAULT_MAX_COVER_BYTES,
            max_embedded_cover_dim: DEFAULT_MAX_COVER_DIM,
            max_embedded_cover_bytes: DEFAULT_MAX_COVER_BYTES,
            max_rel_path_bytes: DEFAULT_MAX_REL_PATH_BYTES,
            max_filename_bytes: DEFAULT_MAX_FILENAME_BYTES,
            max_items_per_category: DEFAULT_MAX_ITEMS_PER_CATEGORY,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum IssueSeverity {
    Info,
    Warn,
    Error,
}

impl IssueSeverity {
    pub fn as_str(self) -> &'static str {
        match self {
            IssueSeverity::Info => "info",
            IssueSeverity::Warn => "warn",
            IssueSeverity::Error => "error",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CoverKind {
    Standalone,
    Embedded,
}

impl CoverKind {
    pub fn as_str(self) -> &'static str {
        match self {
            CoverKind::Standalone => "standalone",
            CoverKind::Embedded => "embedded",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ImageKind {
    Jpeg,
    Png,
    Webp,
    Gif,
    Bmp,
}

impl ImageKind {
    pub fn as_str(self) -> &'static str {
        match self {
            ImageKind::Jpeg => "jpeg",
            ImageKind::Png => "png",
            ImageKind::Webp => "webp",
            ImageKind::Gif => "gif",
            ImageKind::Bmp => "bmp",
        }
    }

    pub fn is_resizable(self) -> bool {
        matches!(self, ImageKind::Jpeg | ImageKind::Png)
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct ImageHeaderInfo {
    pub kind: ImageKind,
    pub width: u32,
    pub height: u32,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct CoverIssue {
    pub rel_path: String,
    pub kind: CoverKind,
    pub format: Option<ImageKind>,
    pub width: Option<u32>,
    pub height: Option<u32>,
    pub bytes: u64,
    pub resize_eligible: bool,
    pub reason: String,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum TagIssueKind {
    MissingMetadata,
    Mojibake,
    ControlChars,
    InvalidUtf8,
    LongPathOrFilename,
    UnsafeFatChars,
    ZeroByteFile,
}

impl TagIssueKind {
    pub fn as_str(self) -> &'static str {
        match self {
            TagIssueKind::MissingMetadata => "missing_metadata",
            TagIssueKind::Mojibake => "mojibake",
            TagIssueKind::ControlChars => "control_chars",
            TagIssueKind::InvalidUtf8 => "invalid_utf8",
            TagIssueKind::LongPathOrFilename => "long_path",
            TagIssueKind::UnsafeFatChars => "unsafe_fat_chars",
            TagIssueKind::ZeroByteFile => "zero_byte_file",
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            TagIssueKind::MissingMetadata => "Missing tags",
            TagIssueKind::Mojibake => "Mojibake / encoding",
            TagIssueKind::ControlChars => "Control characters",
            TagIssueKind::InvalidUtf8 => "Invalid UTF-8",
            TagIssueKind::LongPathOrFilename => "Long path / name",
            TagIssueKind::UnsafeFatChars => "FAT32/exFAT chars",
            TagIssueKind::ZeroByteFile => "Empty file",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct TagPathIssue {
    pub rel_path: String,
    pub kind: TagIssueKind,
    pub severity: IssueSeverity,
    pub detail: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ExactDuplicateGroup {
    pub sha256: String,
    pub size_bytes: u64,
    pub rel_paths: Vec<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct CandidateDuplicateTrack {
    pub rel_path: String,
    pub size_bytes: u64,
    pub duration_secs: Option<u32>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct CandidateDuplicateGroup {
    pub artist: String,
    pub title: String,
    pub tracks: Vec<CandidateDuplicateTrack>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct MissingLrcItem {
    pub rel_path: String,
    pub expected_lrc_rel_path: String,
}

#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct DoctorSummary {
    pub audio_files_scanned: usize,
    pub image_files_scanned: usize,
    pub skipped_symlinks: usize,
    pub unreadable_files: usize,
    pub tracks_with_lrc: usize,
    pub tracks_missing_lrc: usize,
    pub oversized_cover_count: usize,
    pub resize_eligible_cover_count: usize,
    pub tag_path_issue_count: usize,
    pub exact_duplicate_groups: usize,
    pub exact_duplicate_extra_files: usize,
    pub candidate_duplicate_groups: usize,
    pub covers_truncated: bool,
    pub tag_issues_truncated: bool,
    pub exact_duplicates_truncated: bool,
    pub candidate_duplicates_truncated: bool,
    pub missing_lrc_truncated: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DoctorReport {
    pub root: PathBuf,
    pub scanned_at: String,
    pub config: DoctorConfig,
    pub summary: DoctorSummary,
    pub cover_issues: Vec<CoverIssue>,
    pub tag_path_issues: Vec<TagPathIssue>,
    pub exact_duplicates: Vec<ExactDuplicateGroup>,
    pub candidate_duplicates: Vec<CandidateDuplicateGroup>,
    pub missing_lrc: Vec<MissingLrcItem>,
}

impl DoctorReport {
    pub fn total_issues(&self) -> usize {
        self.summary.oversized_cover_count
            + self.summary.tag_path_issue_count
            + self.summary.exact_duplicate_groups
            + self.summary.candidate_duplicate_groups
            + self.summary.tracks_missing_lrc
    }

    pub fn has_truncations(&self) -> bool {
        self.summary.covers_truncated
            || self.summary.tag_issues_truncated
            || self.summary.exact_duplicates_truncated
            || self.summary.candidate_duplicates_truncated
            || self.summary.missing_lrc_truncated
    }

    pub fn describe(&self) -> String {
        format!(
            "{} tracks, {} images · {} cover issues, {} tag/path issues, {} duplicate groups, {} missing .lrc",
            self.summary.audio_files_scanned,
            self.summary.image_files_scanned,
            self.summary.oversized_cover_count,
            self.summary.tag_path_issue_count,
            self.summary.exact_duplicate_groups + self.summary.candidate_duplicate_groups,
            self.summary.tracks_missing_lrc,
        )
    }

    pub fn to_json_pretty(&self) -> Result<String> {
        let covers: Vec<_> = self
            .cover_issues
            .iter()
            .map(|c| {
                json!({
                    "rel_path": c.rel_path,
                    "kind": c.kind.as_str(),
                    "format": c.format.map(|f| f.as_str()),
                    "width": c.width,
                    "height": c.height,
                    "bytes": c.bytes,
                    "resize_eligible": c.resize_eligible,
                    "reason": c.reason,
                })
            })
            .collect();
        let tags: Vec<_> = self
            .tag_path_issues
            .iter()
            .map(|t| {
                json!({
                    "rel_path": t.rel_path,
                    "kind": t.kind.as_str(),
                    "severity": t.severity.as_str(),
                    "detail": t.detail,
                })
            })
            .collect();
        let exact_dups: Vec<_> = self
            .exact_duplicates
            .iter()
            .map(|g| {
                json!({
                    "sha256": g.sha256,
                    "size_bytes": g.size_bytes,
                    "rel_paths": g.rel_paths,
                })
            })
            .collect();
        let candidate_dups: Vec<_> = self
            .candidate_duplicates
            .iter()
            .map(|g| {
                let tracks: Vec<_> = g
                    .tracks
                    .iter()
                    .map(|t| {
                        json!({
                            "rel_path": t.rel_path,
                            "size_bytes": t.size_bytes,
                            "duration_secs": t.duration_secs,
                        })
                    })
                    .collect();
                json!({
                    "artist": g.artist,
                    "title": g.title,
                    "tracks": tracks,
                })
            })
            .collect();
        let missing_lrc: Vec<_> = self
            .missing_lrc
            .iter()
            .map(|m| {
                json!({
                    "rel_path": m.rel_path,
                    "expected_lrc_rel_path": m.expected_lrc_rel_path,
                })
            })
            .collect();

        let root_val = json!({
            "version": 1,
            "root": self.root.display().to_string(),
            "scanned_at": self.scanned_at,
            "config": {
                "max_cover_dim": self.config.max_cover_dim,
                "max_cover_bytes": self.config.max_cover_bytes,
                "max_embedded_cover_dim": self.config.max_embedded_cover_dim,
                "max_embedded_cover_bytes": self.config.max_embedded_cover_bytes,
                "max_rel_path_bytes": self.config.max_rel_path_bytes,
                "max_filename_bytes": self.config.max_filename_bytes,
                "max_items_per_category": self.config.max_items_per_category,
            },
            "summary": {
                "audio_files_scanned": self.summary.audio_files_scanned,
                "image_files_scanned": self.summary.image_files_scanned,
                "skipped_symlinks": self.summary.skipped_symlinks,
                "unreadable_files": self.summary.unreadable_files,
                "tracks_with_lrc": self.summary.tracks_with_lrc,
                "tracks_missing_lrc": self.summary.tracks_missing_lrc,
                "oversized_cover_count": self.summary.oversized_cover_count,
                "resize_eligible_cover_count": self.summary.resize_eligible_cover_count,
                "tag_path_issue_count": self.summary.tag_path_issue_count,
                "exact_duplicate_groups": self.summary.exact_duplicate_groups,
                "exact_duplicate_extra_files": self.summary.exact_duplicate_extra_files,
                "candidate_duplicate_groups": self.summary.candidate_duplicate_groups,
                "truncated": {
                    "covers": self.summary.covers_truncated,
                    "tag_path_issues": self.summary.tag_issues_truncated,
                    "exact_duplicates": self.summary.exact_duplicates_truncated,
                    "candidate_duplicates": self.summary.candidate_duplicates_truncated,
                    "missing_lrc": self.summary.missing_lrc_truncated,
                }
            },
            "cover_issues": covers,
            "tag_path_issues": tags,
            "exact_duplicates": exact_dups,
            "candidate_duplicates": candidate_dups,
            "missing_lrc": missing_lrc,
        });

        serde_json::to_string_pretty(&root_val)
            .map(|mut s| {
                s.push('\n');
                s
            })
            .map_err(|e| Error::Image(format!("serialize library doctor report: {e}")))
    }

    pub fn to_csv(&self) -> String {
        let mut out = String::from("category,severity,path,detail,size_bytes,extra\n");
        for c in &self.cover_issues {
            let dims = match (c.width, c.height) {
                (Some(w), Some(h)) => format!("{w}x{h}"),
                _ => String::new(),
            };
            let extra = format!(
                "{}:{}:resize_eligible={}",
                c.kind.as_str(),
                dims,
                c.resize_eligible
            );
            push_csv_row(
                &mut out,
                &[
                    "cover",
                    "warn",
                    &c.rel_path,
                    &c.reason,
                    &c.bytes.to_string(),
                    &extra,
                ],
            );
        }
        for t in &self.tag_path_issues {
            push_csv_row(
                &mut out,
                &[
                    "tag_path",
                    t.severity.as_str(),
                    &t.rel_path,
                    &t.detail,
                    "",
                    t.kind.as_str(),
                ],
            );
        }
        for (idx, g) in self.exact_duplicates.iter().enumerate() {
            let extra = format!("exact_group_{}:sha256={}", idx + 1, g.sha256);
            let detail = format!(
                "Exact duplicate ({} copies, {} each)",
                g.rel_paths.len(),
                format_bytes(g.size_bytes)
            );
            for p in &g.rel_paths {
                push_csv_row(
                    &mut out,
                    &[
                        "duplicate_exact",
                        "warn",
                        p,
                        &detail,
                        &g.size_bytes.to_string(),
                        &extra,
                    ],
                );
            }
        }
        for (idx, g) in self.candidate_duplicates.iter().enumerate() {
            let extra = format!("candidate_group_{}:{} - {}", idx + 1, g.artist, g.title);
            let detail = format!(
                "Candidate duplicate for '{}' - '{}' ({} tracks)",
                g.artist,
                g.title,
                g.tracks.len()
            );
            for t in &g.tracks {
                push_csv_row(
                    &mut out,
                    &[
                        "duplicate_candidate",
                        "info",
                        &t.rel_path,
                        &detail,
                        &t.size_bytes.to_string(),
                        &extra,
                    ],
                );
            }
        }
        for m in &self.missing_lrc {
            push_csv_row(
                &mut out,
                &[
                    "missing_lrc",
                    "info",
                    &m.rel_path,
                    &format!("Missing synced lyrics sidecar ({})", m.expected_lrc_rel_path),
                    "",
                    &m.expected_lrc_rel_path,
                ],
            );
        }
        out
    }
}

fn push_csv_row(out: &mut String, cols: &[&str]) {
    for (i, col) in cols.iter().enumerate() {
        if i > 0 {
            out.push(',');
        }
        out.push('"');
        for ch in col.chars() {
            match ch {
                '"' => out.push_str("\"\""),
                '\r' | '\n' => out.push(' '),
                c => out.push(c),
            }
        }
        out.push('"');
    }
    out.push('\n');
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct CoverResizePlanItem {
    pub rel_path: String,
    pub backup_rel_path: String,
    pub format: ImageKind,
    pub current_width: u32,
    pub current_height: u32,
    pub target_width: u32,
    pub target_height: u32,
    pub current_bytes: u64,
}

#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct CoverResizePlan {
    pub items: Vec<CoverResizePlanItem>,
    pub max_dim: u32,
    pub create_backup: bool,
    pub total_current_bytes: u64,
}

impl CoverResizePlan {
    pub fn describe(&self) -> String {
        if self.items.is_empty() {
            return "No standalone cover files eligible for resizing.".into();
        }
        let backup_note = if self.create_backup {
            " (saving *.orig backups)"
        } else {
            " (without backups)"
        };
        format!(
            "{} standalone cover file{} ({}) planned for resize <= {}x{}{backup_note}",
            self.items.len(),
            if self.items.len() == 1 { "" } else { "s" },
            format_bytes(self.total_current_bytes),
            self.max_dim,
            self.max_dim,
        )
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct CoverResizeApplyOptions {
    /// Explicit user confirmation required. Dry-run is always the default.
    pub confirm_apply: bool,
    pub create_backup: bool,
    pub max_dim: u32,
}

impl Default for CoverResizeApplyOptions {
    fn default() -> Self {
        Self {
            confirm_apply: false,
            create_backup: true,
            max_dim: DEFAULT_MAX_COVER_DIM,
        }
    }
}

#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct CoverResizeOutcome {
    pub resized: usize,
    pub skipped: usize,
    pub failed: usize,
    pub bytes_before: u64,
    pub bytes_after: u64,
    pub notes: Vec<String>,
}

impl CoverResizeOutcome {
    pub fn describe(&self) -> String {
        let saved = self.bytes_before.saturating_sub(self.bytes_after);
        format!(
            "Resized {} cover file{} ({} -> {}, saved {}), skipped {}, failed {}",
            self.resized,
            if self.resized == 1 { "" } else { "s" },
            format_bytes(self.bytes_before),
            format_bytes(self.bytes_after),
            format_bytes(saved),
            self.skipped,
            self.failed,
        )
    }
}

pub fn is_audio_file(path: &Path) -> bool {
    let Some(ext) = path.extension().and_then(|e| e.to_str()) else {
        return false;
    };
    let lower = ext.to_ascii_lowercase();
    AUDIO_EXTS.contains(&lower.as_str())
}

pub fn is_standalone_image_file(path: &Path) -> bool {
    let Some(ext) = path.extension().and_then(|e| e.to_str()) else {
        return false;
    };
    let lower = ext.to_ascii_lowercase();
    STANDALONE_IMAGE_EXTS.contains(&lower.as_str())
}

pub fn is_cover_image_filename(path: &Path) -> bool {
    let Some(ext) = path.extension().and_then(|e| e.to_str()) else {
        return false;
    };
    let ext_lower = ext.to_ascii_lowercase();
    if !matches!(ext_lower.as_str(), "jpg" | "jpeg" | "png") {
        return false;
    }
    let Some(stem) = path.file_stem().and_then(|s| s.to_str()) else {
        return false;
    };
    let stem_lower = stem.to_ascii_lowercase();
    COVER_STEMS.iter().any(|c| stem_lower == *c)
}

pub fn fit_within(w: u32, h: u32, max_dim: u32) -> (u32, u32) {
    if w == 0 || h == 0 || max_dim == 0 {
        return (w, h);
    }
    if w <= max_dim && h <= max_dim {
        return (w, h);
    }
    if w >= h {
        let nh = ((h as u64 * max_dim as u64) / w as u64).max(1) as u32;
        (max_dim, nh)
    } else {
        let nw = ((w as u64 * max_dim as u64) / h as u64).max(1) as u32;
        (nw, max_dim)
    }
}

/// Validates a relative POSIX path from a report and converts it to a native `PathBuf`.
/// Rejects absolute paths, `.`, `..`, backslashes, drive prefixes, NUL/control bytes, and `:`.
fn validate_rel_path(rel_posix: &str) -> Result<PathBuf> {
    if rel_posix.is_empty()
        || rel_posix.starts_with('/')
        || rel_posix.contains('\\')
        || rel_posix.bytes().any(|b| b == 0 || b < 0x20 || b == 0x7f)
    {
        return Err(Error::Image(format!("unsafe relative path {rel_posix:?}")));
    }
    let mut out = PathBuf::new();
    for seg in rel_posix.split('/') {
        if seg.is_empty() || seg == "." || seg == ".." || seg.contains(':') {
            return Err(Error::Image(format!(
                "unsafe path component in {rel_posix:?}"
            )));
        }
        out.push(seg);
    }
    if out.as_os_str().is_empty() {
        return Err(Error::Image("empty relative path".into()));
    }
    Ok(out)
}

/// Ensures `rel` resolves to a regular non-symlink file strictly inside `canon_root`,
/// with no symlinks along any intermediate directory component.
fn resolve_safe_file_within_root(canon_root: &Path, rel_posix: &str) -> Result<PathBuf> {
    let rel_native = validate_rel_path(rel_posix)?;
    let mut cur = canon_root.to_path_buf();
    let comps: Vec<_> = rel_native.components().collect();
    for (idx, comp) in comps.iter().enumerate() {
        let Component::Normal(name) = comp else {
            return Err(Error::Image(format!("invalid path component in {rel_posix:?}")));
        };
        cur.push(name);
        let meta = fs::symlink_metadata(&cur).map_err(|e| {
            Error::Image(format!("cannot stat {}: {e}", cur.display()))
        })?;
        if meta.file_type().is_symlink() {
            return Err(Error::Image(format!(
                "refusing symbolic link {}",
                cur.display()
            )));
        }
        let is_last = idx + 1 == comps.len();
        if is_last {
            if !meta.is_file() {
                return Err(Error::Image(format!("not a regular file: {}", cur.display())));
            }
        } else if !meta.is_dir() {
            return Err(Error::Image(format!(
                "not a directory: {}",
                cur.display()
            )));
        }
    }
    let canon_target = fs::canonicalize(&cur)?;
    let canon_parent = canon_target
        .parent()
        .ok_or_else(|| Error::Image("missing parent directory".into()))?;
    if !canon_target.starts_with(canon_root) || !canon_parent.starts_with(canon_root) {
        return Err(Error::Image(format!(
            "refusing path escaping library root: {}",
            cur.display()
        )));
    }
    Ok(canon_target)
}

fn path_to_posix_rel(root: &Path, path: &Path) -> Option<String> {
    let rel = path.strip_prefix(root).ok()?;
    let mut parts = Vec::new();
    for comp in rel.components() {
        if let Component::Normal(os) = comp {
            parts.push(os.to_string_lossy().into_owned());
        } else {
            return None;
        }
    }
    if parts.is_empty() {
        None
    } else {
        Some(parts.join("/"))
    }
}

/// Scans a local music folder (PC or mounted SD card) in read-only streaming mode.
pub fn scan_library(root: &Path, config: &DoctorConfig, rep: &Reporter) -> Result<DoctorReport> {
    rep.stage("Validating music library root");
    let root_meta = fs::symlink_metadata(root).map_err(|e| {
        Error::Image(format!("cannot access {}: {e}", root.display()))
    })?;
    if root_meta.file_type().is_symlink() {
        return Err(Error::Image(format!(
            "refusing symlinked root folder {}",
            root.display()
        )));
    }
    if !root_meta.is_dir() {
        return Err(Error::Image(format!(
            "{} is not a directory",
            root.display()
        )));
    }
    let canon_root = fs::canonicalize(root)?;

    let mut report = DoctorReport {
        root: canon_root.clone(),
        scanned_at: utc_now_iso8601(),
        config: config.clone(),
        summary: DoctorSummary::default(),
        cover_issues: Vec::new(),
        tag_path_issues: Vec::new(),
        exact_duplicates: Vec::new(),
        candidate_duplicates: Vec::new(),
        missing_lrc: Vec::new(),
    };

    #[derive(Clone)]
    struct AudioTrackRecord {
        rel_path: String,
        size: u64,
        norm_artist_title: Option<(String, String, String, String)>, // (norm_artist, norm_title, disp_artist, disp_title)
        duration_secs: Option<u32>,
    }

    let mut tracks: Vec<AudioTrackRecord> = Vec::new();
    let mut size_buckets: HashMap<u64, Vec<usize>> = HashMap::new();
    let mut dir_stack: Vec<PathBuf> = vec![canon_root.clone()];

    rep.stage("Scanning folders, tags, covers, and lyrics");
    while let Some(dir) = dir_stack.pop() {
        rep.check()?;
        let read_dir = match fs::read_dir(&dir) {
            Ok(rd) => rd,
            Err(_) => {
                report.summary.unreadable_files += 1;
                continue;
            }
        };
        let mut entries: Vec<_> = read_dir.filter_map(|e| e.ok()).collect();
        entries.sort_by_key(|e| e.file_name());

        let mut dir_audio: Vec<(PathBuf, String, u64)> = Vec::new();
        let mut dir_lrc_stems: HashSet<String> = HashSet::new();

        for entry in entries {
            rep.check()?;
            let path = entry.path();
            let os_name = entry.file_name();
            let name_lossy = os_name.to_string_lossy();
            if name_lossy.starts_with('.')
                || name_lossy.eq_ignore_ascii_case("Thumbs.db")
                || name_lossy.eq_ignore_ascii_case("desktop.ini")
            {
                continue;
            }
            let Ok(meta) = fs::symlink_metadata(&path) else {
                report.summary.unreadable_files += 1;
                continue;
            };
            if meta.file_type().is_symlink() {
                report.summary.skipped_symlinks += 1;
                continue;
            }
            if meta.is_dir() {
                // Skip `.orig` / backup / system folders if desired? Walk all non-dot subdirs.
                dir_stack.push(path);
                continue;
            }
            if !meta.is_file() {
                continue;
            }

            let Some(rel_path) = path_to_posix_rel(&canon_root, &path) else {
                continue;
            };

            let ext_lower = path
                .extension()
                .and_then(|e| e.to_str())
                .map(|s| s.to_ascii_lowercase())
                .unwrap_or_default();

            if LYRICS_EXTS.contains(&ext_lower.as_str()) {
                if let Some(stem) = path.file_stem().and_then(|s| s.to_str()) {
                    dir_lrc_stems.insert(stem.to_ascii_lowercase());
                }
                continue;
            }

            if is_standalone_image_file(&path) {
                report.summary.image_files_scanned += 1;
                let size = meta.len();
                let header = inspect_image_header_file(&path).ok().flatten();
                let (width, height, format) = match header {
                    Some(h) => (Some(h.width), Some(h.height), Some(h.kind)),
                    None => (None, None, ext_to_image_kind(&ext_lower)),
                };
                let dim_over = width.is_some_and(|w| w > config.max_cover_dim)
                    || height.is_some_and(|h| h > config.max_cover_dim);
                let bytes_over = size > config.max_cover_bytes;
                if dim_over || bytes_over {
                    let resize_eligible = is_cover_image_filename(&path)
                        && format.is_some_and(ImageKind::is_resizable);
                    let mut reasons = Vec::new();
                    if let (Some(w), Some(h)) = (width, height)
                        && dim_over
                    {
                        reasons.push(format!("{w}x{h} exceeds {}x{}", config.max_cover_dim, config.max_cover_dim));
                    }
                    if bytes_over {
                        reasons.push(format!(
                            "{} exceeds {}",
                            format_bytes(size),
                            format_bytes(config.max_cover_bytes)
                        ));
                    }
                    report.summary.oversized_cover_count += 1;
                    if resize_eligible {
                        report.summary.resize_eligible_cover_count += 1;
                    }
                    push_capped(
                        &mut report.cover_issues,
                        &mut report.summary.covers_truncated,
                        config.max_items_per_category,
                        CoverIssue {
                            rel_path,
                            kind: CoverKind::Standalone,
                            format,
                            width,
                            height,
                            bytes: size,
                            resize_eligible,
                            reason: reasons.join("; "),
                        },
                    );
                }
                continue;
            }

            if is_audio_file(&path) {
                dir_audio.push((path, rel_path, meta.len()));
            }
        }

        for (path, rel_path, size) in dir_audio {
            rep.check()?;
            report.summary.audio_files_scanned += 1;
            if report.summary.audio_files_scanned % 250 == 0 {
                rep.progress(report.summary.audio_files_scanned as u64, 0);
            }

            // Missing .lrc check
            if let Some(stem) = path.file_stem().and_then(|s| s.to_str()) {
                let stem_lower = stem.to_ascii_lowercase();
                if dir_lrc_stems.contains(&stem_lower) {
                    report.summary.tracks_with_lrc += 1;
                } else {
                    report.summary.tracks_missing_lrc += 1;
                    let expected = match rel_path.rfind('/') {
                        Some(pos) => format!("{}/{stem}.lrc", &rel_path[..pos]),
                        None => format!("{stem}.lrc"),
                    };
                    push_capped(
                        &mut report.missing_lrc,
                        &mut report.summary.missing_lrc_truncated,
                        config.max_items_per_category,
                        MissingLrcItem {
                            rel_path: rel_path.clone(),
                            expected_lrc_rel_path: expected,
                        },
                    );
                }
            }

            // Filename & path hygiene
            check_path_hygiene(
                &path,
                &rel_path,
                config,
                &mut report.tag_path_issues,
                &mut report.summary,
            );

            if size == 0 {
                report.summary.tag_path_issue_count += 1;
                push_capped(
                    &mut report.tag_path_issues,
                    &mut report.summary.tag_issues_truncated,
                    config.max_items_per_category,
                    TagPathIssue {
                        rel_path,
                        kind: TagIssueKind::ZeroByteFile,
                        severity: IssueSeverity::Error,
                        detail: "Audio file is 0 bytes".into(),
                    },
                );
                continue;
            }

            // Lightweight read-only audio header inspection (tags + embedded cover + duration)
            let inspection = match inspect_audio_file(&path, size) {
                Ok(info) => info,
                Err(_) => {
                    report.summary.unreadable_files += 1;
                    AudioInspection::default()
                }
            };

            // Check embedded cover art
            if let Some(ref emb) = inspection.embedded_cover {
                let dim_over = emb.width.is_some_and(|w| w > config.max_embedded_cover_dim)
                    || emb.height.is_some_and(|h| h > config.max_embedded_cover_dim);
                let bytes_over = emb.bytes > config.max_embedded_cover_bytes;
                if dim_over || bytes_over {
                    let mut reasons = Vec::new();
                    if let (Some(w), Some(h)) = (emb.width, emb.height)
                        && dim_over
                    {
                        reasons.push(format!(
                            "embedded {w}x{h} exceeds {}x{}",
                            config.max_embedded_cover_dim, config.max_embedded_cover_dim
                        ));
                    }
                    if bytes_over {
                        reasons.push(format!(
                            "embedded {} exceeds {}",
                            format_bytes(emb.bytes),
                            format_bytes(config.max_embedded_cover_bytes)
                        ));
                    }
                    report.summary.oversized_cover_count += 1;
                    push_capped(
                        &mut report.cover_issues,
                        &mut report.summary.covers_truncated,
                        config.max_items_per_category,
                        CoverIssue {
                            rel_path: rel_path.clone(),
                            kind: CoverKind::Embedded,
                            format: emb.format,
                            width: emb.width,
                            height: emb.height,
                            bytes: emb.bytes,
                            resize_eligible: false,
                            reason: reasons.join("; "),
                        },
                    );
                }
            }

            // Check tag issues (missing metadata, mojibake, control chars, invalid UTF-8)
            evaluate_tag_issues(
                &path,
                &rel_path,
                &inspection,
                config,
                &mut report.tag_path_issues,
                &mut report.summary,
            );

            let norm_artist_title = match (&inspection.artist, &inspection.title) {
                (Some(a), Some(t)) if !a.trim().is_empty() && !t.trim().is_empty() => {
                    let na = normalize_tag_key(a);
                    let nt = normalize_tag_key(t);
                    if !na.is_empty() && !nt.is_empty() {
                        Some((na, nt, a.trim().to_string(), t.trim().to_string()))
                    } else {
                        None
                    }
                }
                _ => None,
            };

            let track_idx = tracks.len();
            tracks.push(AudioTrackRecord {
                rel_path,
                size,
                norm_artist_title,
                duration_secs: inspection.duration_secs,
            });
            size_buckets.entry(size).or_default().push(track_idx);
        }
    }

    // Phase 2: Streaming duplicate detection (hash only colliding file sizes with fixed 64 KiB buffer)
    rep.stage("Checking for duplicate audio files");
    let mut hash_buf = vec![0u8; HASH_BUF_SIZE];
    let mut exact_dup_track_indices: HashSet<usize> = HashSet::new();

    let mut colliding_sizes: Vec<(u64, Vec<usize>)> = size_buckets
        .into_iter()
        .filter(|(_, idxs)| idxs.len() >= 2)
        .collect();
    colliding_sizes.sort_by_key(|(sz, _)| std::cmp::Reverse(*sz));

    let total_hash_candidates: u64 = colliding_sizes.iter().map(|(_, v)| v.len() as u64).sum();
    let mut hashed_count: u64 = 0;

    for (size, idxs) in colliding_sizes {
        rep.check()?;
        let mut prefix_buckets: HashMap<[u8; 32], Vec<usize>> = HashMap::new();
        for idx in idxs {
            rep.check()?;
            hashed_count += 1;
            if total_hash_candidates > 0 && hashed_count % 25 == 0 {
                rep.progress(hashed_count, total_hash_candidates);
            }
            let abs_path = canon_root.join(validate_rel_path(&tracks[idx].rel_path)?);
            if let Ok(prefix_digest) = sha256_file_bounded(&abs_path, Some(HASH_BUF_SIZE as u64), &mut hash_buf) {
                prefix_buckets.entry(prefix_digest).or_default().push(idx);
            }
        }

        for (_, p_idxs) in prefix_buckets.into_iter().filter(|(_, v)| v.len() >= 2) {
            rep.check()?;
            let mut full_buckets: HashMap<[u8; 32], Vec<usize>> = HashMap::new();
            for idx in p_idxs {
                rep.check()?;
                let abs_path = canon_root.join(validate_rel_path(&tracks[idx].rel_path)?);
                if let Ok(full_digest) = sha256_file_bounded(&abs_path, None, &mut hash_buf) {
                    full_buckets.entry(full_digest).or_default().push(idx);
                }
            }

            for (digest, mut g_idxs) in full_buckets.into_iter().filter(|(_, v)| v.len() >= 2) {
                g_idxs.sort_by(|a, b| tracks[*a].rel_path.cmp(&tracks[*b].rel_path));
                for &idx in &g_idxs {
                    exact_dup_track_indices.insert(idx);
                }
                let rel_paths: Vec<String> = g_idxs.iter().map(|&i| tracks[i].rel_path.clone()).collect();
                report.summary.exact_duplicate_groups += 1;
                report.summary.exact_duplicate_extra_files += rel_paths.len().saturating_sub(1);
                push_capped(
                    &mut report.exact_duplicates,
                    &mut report.summary.exact_duplicates_truncated,
                    config.max_items_per_category,
                    ExactDuplicateGroup {
                        sha256: hex(&digest),
                        size_bytes: size,
                        rel_paths,
                    },
                );
            }
        }
    }

    // Phase 3: Candidate duplicate grouping (normalized artist + title + duration)
    let mut candidate_buckets: BTreeMap<(String, String), Vec<usize>> = BTreeMap::new();
    for (idx, tr) in tracks.iter().enumerate() {
        if let Some((na, nt, _, _)) = &tr.norm_artist_title {
            candidate_buckets
                .entry((na.clone(), nt.clone()))
                .or_default()
                .push(idx);
        }
    }

    for (_, mut idxs) in candidate_buckets {
        if idxs.len() < 2 {
            continue;
        }
        // Skip buckets that are entirely a single exact-duplicate group
        if idxs.iter().all(|i| exact_dup_track_indices.contains(i)) {
            let first_size = tracks[idxs[0]].size;
            if idxs.iter().all(|&i| tracks[i].size == first_size) {
                continue;
            }
        }
        idxs.sort_by(|a, b| tracks[*a].rel_path.cmp(&tracks[*b].rel_path));
        // Cluster by compatible duration (within 3s when both known)
        let mut clusters: Vec<Vec<usize>> = Vec::new();
        for idx in idxs {
            let dur = tracks[idx].duration_secs;
            let mut placed = false;
            for cl in &mut clusters {
                let compatible = cl.iter().all(|&existing| match (dur, tracks[existing].duration_secs) {
                    (Some(d1), Some(d2)) => d1.abs_diff(d2) <= 3,
                    _ => true,
                });
                if compatible {
                    cl.push(idx);
                    placed = true;
                    break;
                }
            }
            if !placed {
                clusters.push(vec![idx]);
            }
        }

        for cl in clusters {
            if cl.len() < 2 {
                continue;
            }
            // Skip if all members are identical files
            if cl.iter().all(|i| exact_dup_track_indices.contains(i)) {
                let first_size = tracks[cl[0]].size;
                if cl.iter().all(|&i| tracks[i].size == first_size) {
                    continue;
                }
            }
            let (_, _, disp_artist, disp_title) = tracks[cl[0]]
                .norm_artist_title
                .clone()
                .unwrap_or_default();
            let group_tracks = cl
                .iter()
                .map(|&i| CandidateDuplicateTrack {
                    rel_path: tracks[i].rel_path.clone(),
                    size_bytes: tracks[i].size,
                    duration_secs: tracks[i].duration_secs,
                })
                .collect();
            report.summary.candidate_duplicate_groups += 1;
            push_capped(
                &mut report.candidate_duplicates,
                &mut report.summary.candidate_duplicates_truncated,
                config.max_items_per_category,
                CandidateDuplicateGroup {
                    artist: disp_artist,
                    title: disp_title,
                    tracks: group_tracks,
                },
            );
        }
    }

    rep.progress(1, 1);
    Ok(report)
}

fn push_capped<T>(vec: &mut Vec<T>, truncated: &mut bool, cap: usize, item: T) {
    if vec.len() < cap {
        vec.push(item);
    } else {
        *truncated = true;
    }
}

/// Plans dry-run cover-art resizes for standalone cover files in `report`. Does not modify disk.
pub fn plan_cover_resizes(
    report: &DoctorReport,
    max_dim: u32,
    create_backup: bool,
) -> CoverResizePlan {
    let effective_dim = if max_dim == 0 {
        DEFAULT_MAX_COVER_DIM
    } else {
        max_dim
    };
    let mut items = Vec::new();
    let mut total_current_bytes = 0u64;
    for issue in &report.cover_issues {
        if issue.kind != CoverKind::Standalone || !issue.resize_eligible {
            continue;
        }
        let Some(format) = issue.format.filter(|f| f.is_resizable()) else {
            continue;
        };
        let (cw, ch) = match (issue.width, issue.height) {
            (Some(w), Some(h)) if w > 0 && h > 0 => (w, h),
            _ => continue,
        };
        let (tw, th) = fit_within(cw, ch, effective_dim);
        let backup_rel_path = format!("{}.orig", issue.rel_path);
        total_current_bytes += issue.bytes;
        items.push(CoverResizePlanItem {
            rel_path: issue.rel_path.clone(),
            backup_rel_path,
            format,
            current_width: cw,
            current_height: ch,
            target_width: tw,
            target_height: th,
            current_bytes: issue.bytes,
        });
    }
    CoverResizePlan {
        items,
        max_dim: effective_dim,
        create_backup,
        total_current_bytes,
    }
}

/// Applies a previously planned cover-art resize ONLY when `options.confirm_apply == true`.
/// Enforces root containment, rejects symlinks, saves `.orig` backups (never overwriting an
/// existing `.orig`), and writes atomically via a sibling temporary file + rename.
pub fn apply_cover_resizes(
    root: &Path,
    plan: &CoverResizePlan,
    options: &CoverResizeApplyOptions,
    rep: &Reporter,
) -> Result<CoverResizeOutcome> {
    if !options.confirm_apply {
        return Err(Error::Image(
            "refusing to resize covers without explicit confirmation (dry-run is the default)"
                .into(),
        ));
    }
    let root_meta = fs::symlink_metadata(root).map_err(|e| {
        Error::Image(format!("cannot access {}: {e}", root.display()))
    })?;
    if root_meta.file_type().is_symlink() || !root_meta.is_dir() {
        return Err(Error::Image(format!(
            "invalid library root directory {}",
            root.display()
        )));
    }
    let canon_root = fs::canonicalize(root)?;
    let max_dim = if options.max_dim == 0 {
        DEFAULT_MAX_COVER_DIM
    } else {
        options.max_dim
    };

    let mut outcome = CoverResizeOutcome::default();
    let total = plan.items.len() as u64;
    rep.stage("Resizing standalone cover art");

    for (idx, item) in plan.items.iter().enumerate() {
        rep.check()?;
        rep.progress(idx as u64, total.max(1));

        if !is_cover_image_filename(Path::new(&item.rel_path)) {
            outcome.skipped += 1;
            outcome.notes.push(format!(
                "skipped {}: not a recognized standalone cover filename",
                item.rel_path
            ));
            continue;
        }

        let target = match resolve_safe_file_within_root(&canon_root, &item.rel_path) {
            Ok(p) => p,
            Err(e) => {
                outcome.failed += 1;
                outcome.notes.push(format!("rejected {}: {e}", item.rel_path));
                continue;
            }
        };

        let meta = match fs::symlink_metadata(&target) {
            Ok(m) => m,
            Err(e) => {
                outcome.failed += 1;
                outcome.notes.push(format!("failed {}: {e}", item.rel_path));
                continue;
            }
        };
        let orig_bytes = meta.len();
        if orig_bytes > MAX_DECODE_FILE_BYTES {
            outcome.skipped += 1;
            outcome.notes.push(format!(
                "skipped {}: file exceeds {} decode safety limit",
                item.rel_path,
                format_bytes(MAX_DECODE_FILE_BYTES)
            ));
            continue;
        }

        if let Ok(Some(hdr)) = inspect_image_header_file(&target) {
            let pixels = hdr.width as u64 * hdr.height as u64;
            if hdr.width > MAX_DECODE_DIM || hdr.height > MAX_DECODE_DIM || pixels > MAX_DECODE_PIXELS {
                outcome.skipped += 1;
                outcome.notes.push(format!(
                    "skipped {}: {}x{} exceeds decode pixel limit",
                    item.rel_path, hdr.width, hdr.height
                ));
                continue;
            }
        }

        // Decode image
        let file = match File::open(&target) {
            Ok(f) => f,
            Err(e) => {
                outcome.failed += 1;
                outcome.notes.push(format!("failed opening {}: {e}", item.rel_path));
                continue;
            }
        };
        let reader = match ImageReader::new(BufReader::new(file)).with_guessed_format() {
            Ok(r) => r,
            Err(e) => {
                outcome.failed += 1;
                outcome.notes.push(format!("failed reading {}: {e}", item.rel_path));
                continue;
            }
        };
        let decoded = match reader.decode() {
            Ok(img) => img,
            Err(e) => {
                outcome.failed += 1;
                outcome.notes.push(format!("failed decoding {}: {e}", item.rel_path));
                continue;
            }
        };

        let (cw, ch) = (decoded.width(), decoded.height());
        let (tw, th) = fit_within(cw, ch, max_dim);
        let resized = if cw > max_dim || ch > max_dim {
            decoded.resize(tw, th, FilterType::Lanczos3)
        } else {
            decoded
        };

        let mut encoded = Cursor::new(Vec::new());
        let encode_res = match item.format {
            ImageKind::Jpeg => {
                DynamicImage::ImageRgb8(resized.into_rgb8()).write_to(&mut encoded, ImageFormat::Jpeg)
            }
            ImageKind::Png => resized.write_to(&mut encoded, ImageFormat::Png),
            _ => {
                outcome.skipped += 1;
                continue;
            }
        };
        if let Err(e) = encode_res {
            outcome.failed += 1;
            outcome.notes.push(format!("failed encoding {}: {e}", item.rel_path));
            continue;
        }
        let encoded_bytes = encoded.into_inner();
        let new_len = encoded_bytes.len() as u64;

        // If dimensions did not shrink and the re-encoded bytes are not smaller, keep original untouched.
        if cw <= max_dim && ch <= max_dim && new_len >= orig_bytes {
            outcome.skipped += 1;
            outcome.notes.push(format!(
                "skipped {}: re-encoded {} is not smaller than {}",
                item.rel_path,
                format_bytes(new_len),
                format_bytes(orig_bytes)
            ));
            continue;
        }

        // Create backup if requested (never overwrite an existing .orig)
        if options.create_backup {
            let parent = target
                .parent()
                .ok_or_else(|| Error::Image("missing cover parent directory".into()))?;
            let fname = target
                .file_name()
                .and_then(|n| n.to_str())
                .ok_or_else(|| Error::Image("invalid cover filename".into()))?;
            let backup_path = parent.join(format!("{fname}.orig"));
            if fs::symlink_metadata(&backup_path).is_ok() {
                outcome.skipped += 1;
                outcome.notes.push(format!(
                    "skipped {}: backup {}.orig already exists",
                    item.rel_path, item.rel_path
                ));
                continue;
            }
            if let Err(e) = copy_file_new_synced(&target, &backup_path) {
                outcome.failed += 1;
                outcome.notes.push(format!(
                    "failed backing up {} to {}.orig: {e}",
                    item.rel_path, item.rel_path
                ));
                continue;
            }
        }

        if let Err(e) = write_atomic_sibling(&target, &encoded_bytes, idx) {
            outcome.failed += 1;
            outcome.notes.push(format!("failed writing {}: {e}", item.rel_path));
            continue;
        }

        outcome.resized += 1;
        outcome.bytes_before += orig_bytes;
        outcome.bytes_after += new_len;
        outcome.notes.push(format!(
            "resized {} ({cw}x{ch} -> {tw}x{th}, {} -> {})",
            item.rel_path,
            format_bytes(orig_bytes),
            format_bytes(new_len)
        ));
    }

    rep.progress(total.max(1), total.max(1));
    Ok(outcome)
}

fn copy_file_new_synced(src: &Path, dst: &Path) -> Result<()> {
    let mut reader = File::open(src)?;
    let mut writer = OpenOptions::new().write(true).create_new(true).open(dst)?;
    let mut buf = [0u8; 64 * 1024];
    loop {
        let n = reader.read(&mut buf)?;
        if n == 0 {
            break;
        }
        writer.write_all(&buf[..n])?;
    }
    writer.sync_all()?;
    Ok(())
}

fn write_atomic_sibling(target: &Path, bytes: &[u8], idx: usize) -> Result<()> {
    let parent = target
        .parent()
        .ok_or_else(|| Error::Image("missing target parent".into()))?;
    let fname = target
        .file_name()
        .and_then(|n| n.to_str())
        .ok_or_else(|| Error::Image("invalid target filename".into()))?;
    let tmp = parent.join(format!(".{fname}.doctor-tmp.{}.{idx}", std::process::id()));
    let write_res = (|| -> Result<()> {
        let mut f = OpenOptions::new().write(true).create_new(true).open(&tmp)?;
        f.write_all(bytes)?;
        f.sync_all()?;
        Ok(())
    })();
    if let Err(e) = write_res {
        let _ = fs::remove_file(&tmp);
        return Err(e);
    }
    if let Err(e) = fs::rename(&tmp, target) {
        let _ = fs::remove_file(&tmp);
        return Err(e.into());
    }
    Ok(())
}

/// Atomically writes a JSON report to `dest` (safe temp + rename).
pub fn export_report_json(report: &DoctorReport, dest: &Path) -> Result<()> {
    let json = report.to_json_pretty()?;
    write_report_atomic(dest, json.as_bytes())
}

/// Atomically writes a CSV report to `dest` (safe temp + rename).
pub fn export_report_csv(report: &DoctorReport, dest: &Path) -> Result<()> {
    let csv = report.to_csv();
    write_report_atomic(dest, csv.as_bytes())
}

fn write_report_atomic(dest: &Path, bytes: &[u8]) -> Result<()> {
    if let Some(parent) = dest.parent()
        && !parent.as_os_str().is_empty()
    {
        fs::create_dir_all(parent)?;
    }
    let parent = dest.parent().unwrap_or_else(|| Path::new("."));
    let fname = dest
        .file_name()
        .and_then(|n| n.to_str())
        .ok_or_else(|| Error::Image(format!("invalid export filename: {}", dest.display())))?;
    let tmp = parent.join(format!(".{fname}.tmp.{}", std::process::id()));
    let res = (|| -> Result<()> {
        let mut f = OpenOptions::new()
            .write(true)
            .create(true)
            .truncate(true)
            .open(&tmp)?;
        f.write_all(bytes)?;
        f.sync_all()?;
        Ok(())
    })();
    if let Err(e) = res {
        let _ = fs::remove_file(&tmp);
        return Err(e);
    }
    if let Err(e) = fs::rename(&tmp, dest) {
        let _ = fs::remove_file(&tmp);
        return Err(e.into());
    }
    Ok(())
}

fn sha256_file_bounded(path: &Path, limit: Option<u64>, buf: &mut [u8]) -> Result<[u8; 32]> {
    let mut f = File::open(path)?;
    let mut hasher = Sha256::new();
    let mut remaining = limit.unwrap_or(u64::MAX);
    while remaining > 0 {
        let to_read = (buf.len() as u64).min(remaining) as usize;
        let n = f.read(&mut buf[..to_read])?;
        if n == 0 {
            break;
        }
        hasher.update(&buf[..n]);
        remaining = remaining.saturating_sub(n as u64);
    }
    Ok(hasher.finalize().into())
}

fn ext_to_image_kind(ext_lower: &str) -> Option<ImageKind> {
    match ext_lower {
        "jpg" | "jpeg" => Some(ImageKind::Jpeg),
        "png" => Some(ImageKind::Png),
        "webp" => Some(ImageKind::Webp),
        "gif" => Some(ImageKind::Gif),
        "bmp" => Some(ImageKind::Bmp),
        _ => None,
    }
}

/// Inspects an image file's dimensions by reading only header bytes (never decodes pixels).
pub fn inspect_image_header_file(path: &Path) -> Result<Option<ImageHeaderInfo>> {
    let mut f = File::open(path)?;
    inspect_image_header_reader(&mut f)
}

/// Inspects image dimensions from a `Read + Seek` stream (reads at most header/marker segments).
pub fn inspect_image_header_reader<R: Read + Seek>(r: &mut R) -> Result<Option<ImageHeaderInfo>> {
    let mut head = [0u8; 32];
    let n = r.read(&mut head)?;
    if n == 0 {
        return Ok(None);
    }
    let slice = &head[..n];

    // PNG: 8-byte signature + IHDR
    if slice.len() >= 24
        && slice[..8] == [0x89, b'P', b'N', b'G', 0x0D, 0x0A, 0x1A, 0x0A]
        && &slice[12..16] == b"IHDR"
    {
        let w = u32::from_be_bytes([slice[16], slice[17], slice[18], slice[19]]);
        let h = u32::from_be_bytes([slice[20], slice[21], slice[22], slice[23]]);
        return Ok(Some(ImageHeaderInfo {
            kind: ImageKind::Png,
            width: w,
            height: h,
        }));
    }

    // GIF: GIF87a / GIF89a
    if slice.len() >= 10 && (&slice[..6] == b"GIF87a" || &slice[..6] == b"GIF89a") {
        let w = u16::from_le_bytes([slice[6], slice[7]]) as u32;
        let h = u16::from_le_bytes([slice[8], slice[9]]) as u32;
        return Ok(Some(ImageHeaderInfo {
            kind: ImageKind::Gif,
            width: w,
            height: h,
        }));
    }

    // BMP: "BM" + DIB header >= 40
    if slice.len() >= 26 && &slice[..2] == b"BM" {
        let dib_size = u32::from_le_bytes([slice[14], slice[15], slice[16], slice[17]]);
        if dib_size >= 40 {
            let w = i32::from_le_bytes([slice[18], slice[19], slice[20], slice[21]]).unsigned_abs();
            let h = i32::from_le_bytes([slice[22], slice[23], slice[24], slice[25]]).unsigned_abs();
            return Ok(Some(ImageHeaderInfo {
                kind: ImageKind::Bmp,
                width: w,
                height: h,
            }));
        }
    }

    // WebP: RIFF .... WEBP (VP8X / VP8L / VP8 )
    if slice.len() >= 30 && &slice[..4] == b"RIFF" && &slice[8..12] == b"WEBP" {
        match &slice[12..16] {
            b"VP8X" => {
                let w = (u32::from_le_bytes([slice[24], slice[25], slice[26], 0])) + 1;
                let h = (u32::from_le_bytes([slice[27], slice[28], slice[29], 0])) + 1;
                return Ok(Some(ImageHeaderInfo {
                    kind: ImageKind::Webp,
                    width: w,
                    height: h,
                }));
            }
            b"VP8L" if slice[20] == 0x2f => {
                let b = u32::from_le_bytes([slice[21], slice[22], slice[23], slice[24]]);
                let w = (b & 0x3FFF) + 1;
                let h = ((b >> 14) & 0x3FFF) + 1;
                return Ok(Some(ImageHeaderInfo {
                    kind: ImageKind::Webp,
                    width: w,
                    height: h,
                }));
            }
            b"VP8 " if slice[23..26] == [0x9d, 0x01, 0x2a] => {
                let w = (u16::from_le_bytes([slice[26], slice[27]]) & 0x3FFF) as u32;
                let h = (u16::from_le_bytes([slice[28], slice[29]]) & 0x3FFF) as u32;
                return Ok(Some(ImageHeaderInfo {
                    kind: ImageKind::Webp,
                    width: w,
                    height: h,
                }));
            }
            _ => {}
        }
    }

    // JPEG: SOI (FF D8) + marker scan
    if slice.len() >= 2 && slice[0] == 0xFF && slice[1] == 0xD8 {
        r.seek(SeekFrom::Start(2))?;
        let mut segments_seen = 0usize;
        while segments_seen < 512 {
            segments_seen += 1;
            let mut b = [0u8; 1];
            // Find next 0xFF marker prefix
            loop {
                if r.read(&mut b)? == 0 {
                    return Ok(None);
                }
                if b[0] == 0xFF {
                    break;
                }
            }
            // Skip pad 0xFF bytes
            let mut marker = 0xFFu8;
            while marker == 0xFF {
                if r.read(&mut b)? == 0 {
                    return Ok(None);
                }
                marker = b[0];
            }
            match marker {
                0x00 | 0x01 | 0xD0..=0xD8 => continue,
                0xD9 | 0xDA => return Ok(None), // EOI or SOS before SOF
                _ => {}
            }
            let mut len_buf = [0u8; 2];
            if r.read_exact(&mut len_buf).is_err() {
                return Ok(None);
            }
            let seg_len = u16::from_be_bytes(len_buf);
            if seg_len < 2 {
                return Ok(None);
            }
            let is_sof = matches!(
                marker,
                0xC0..=0xC3 | 0xC5..=0xC7 | 0xC9..=0xCB | 0xCD..=0xCF
            );
            if is_sof {
                if seg_len < 7 {
                    return Ok(None);
                }
                let mut sof = [0u8; 5];
                if r.read_exact(&mut sof).is_err() {
                    return Ok(None);
                }
                let h = u16::from_be_bytes([sof[1], sof[2]]) as u32;
                let w = u16::from_be_bytes([sof[3], sof[4]]) as u32;
                return Ok(Some(ImageHeaderInfo {
                    kind: ImageKind::Jpeg,
                    width: w,
                    height: h,
                }));
            }
            r.seek(SeekFrom::Current((seg_len - 2) as i64))?;
        }
    }

    Ok(None)
}

#[derive(Debug, Clone)]
struct EmbeddedCoverInfo {
    format: Option<ImageKind>,
    width: Option<u32>,
    height: Option<u32>,
    bytes: u64,
}

#[derive(Debug, Default)]
struct AudioInspection {
    tags_expected: bool,
    title: Option<String>,
    artist: Option<String>,
    album: Option<String>,
    duration_secs: Option<u32>,
    embedded_cover: Option<EmbeddedCoverInfo>,
    invalid_utf8: bool,
    encoding_notes: Vec<String>,
}

fn check_path_hygiene(
    path: &Path,
    rel_path: &str,
    config: &DoctorConfig,
    out: &mut Vec<TagPathIssue>,
    summary: &mut DoctorSummary,
) {
    let fname = path
        .file_name()
        .map(|s| s.to_string_lossy())
        .unwrap_or_default();

    if rel_path.len() > config.max_rel_path_bytes || fname.len() > config.max_filename_bytes {
        summary.tag_path_issue_count += 1;
        push_capped(
            out,
            &mut summary.tag_issues_truncated,
            config.max_items_per_category,
            TagPathIssue {
                rel_path: rel_path.to_string(),
                kind: TagIssueKind::LongPathOrFilename,
                severity: IssueSeverity::Warn,
                detail: format!(
                    "Path ({} B) or filename ({} B) exceeds FAT32/exFAT/MPD safe limit ({} / {} B)",
                    rel_path.len(),
                    fname.len(),
                    config.max_rel_path_bytes,
                    config.max_filename_bytes
                ),
            },
        );
    }

    if rel_path.chars().any(|c| c.is_control()) {
        summary.tag_path_issue_count += 1;
        push_capped(
            out,
            &mut summary.tag_issues_truncated,
            config.max_items_per_category,
            TagPathIssue {
                rel_path: rel_path.to_string(),
                kind: TagIssueKind::ControlChars,
                severity: IssueSeverity::Error,
                detail: "Path contains control characters".into(),
            },
        );
    }

    let mut bad_fat = false;
    for seg in rel_path.split('/') {
        if seg.chars().any(|c| matches!(c, '<' | '>' | ':' | '"' | '|' | '?' | '*'))
            || seg.ends_with(' ')
            || seg.ends_with('.')
        {
            bad_fat = true;
            break;
        }
    }
    if bad_fat {
        summary.tag_path_issue_count += 1;
        push_capped(
            out,
            &mut summary.tag_issues_truncated,
            config.max_items_per_category,
            TagPathIssue {
                rel_path: rel_path.to_string(),
                kind: TagIssueKind::UnsafeFatChars,
                severity: IssueSeverity::Warn,
                detail: "Path contains characters or trailing space/dot unsafe for FAT32/exFAT"
                    .into(),
            },
        );
    }

    if let Some(reason) = detect_mojibake(rel_path) {
        summary.tag_path_issue_count += 1;
        push_capped(
            out,
            &mut summary.tag_issues_truncated,
            config.max_items_per_category,
            TagPathIssue {
                rel_path: rel_path.to_string(),
                kind: TagIssueKind::Mojibake,
                severity: IssueSeverity::Warn,
                detail: format!("Filename/path mojibake: {reason}"),
            },
        );
    }
}

fn evaluate_tag_issues(
    _path: &Path,
    rel_path: &str,
    info: &AudioInspection,
    config: &DoctorConfig,
    out: &mut Vec<TagPathIssue>,
    summary: &mut DoctorSummary,
) {
    if info.invalid_utf8 {
        summary.tag_path_issue_count += 1;
        push_capped(
            out,
            &mut summary.tag_issues_truncated,
            config.max_items_per_category,
            TagPathIssue {
                rel_path: rel_path.to_string(),
                kind: TagIssueKind::InvalidUtf8,
                severity: IssueSeverity::Error,
                detail: "Tag metadata contains invalid UTF-8/UTF-16 sequences".into(),
            },
        );
    }

    if !info.encoding_notes.is_empty() {
        summary.tag_path_issue_count += 1;
        push_capped(
            out,
            &mut summary.tag_issues_truncated,
            config.max_items_per_category,
            TagPathIssue {
                rel_path: rel_path.to_string(),
                kind: TagIssueKind::Mojibake,
                severity: IssueSeverity::Warn,
                detail: info.encoding_notes.join("; "),
            },
        );
    }

    let fields = [
        ("title", info.title.as_deref()),
        ("artist", info.artist.as_deref()),
        ("album", info.album.as_deref()),
    ];

    let mut control_fields = Vec::new();
    let mut mojibake_fields = Vec::new();
    let mut missing_fields = Vec::new();

    for (name, val_opt) in fields {
        match val_opt.map(str::trim).filter(|s| !s.is_empty()) {
            None => missing_fields.push(name),
            Some(val) => {
                if val.chars().any(|c| c.is_control()) {
                    control_fields.push(name);
                }
                if let Some(reason) = detect_mojibake(val) {
                    mojibake_fields.push(format!("{name} ({reason})"));
                }
            }
        }
    }

    if !control_fields.is_empty() {
        summary.tag_path_issue_count += 1;
        push_capped(
            out,
            &mut summary.tag_issues_truncated,
            config.max_items_per_category,
            TagPathIssue {
                rel_path: rel_path.to_string(),
                kind: TagIssueKind::ControlChars,
                severity: IssueSeverity::Warn,
                detail: format!("Control characters in {}", control_fields.join(", ")),
            },
        );
    }

    if !mojibake_fields.is_empty() {
        summary.tag_path_issue_count += 1;
        push_capped(
            out,
            &mut summary.tag_issues_truncated,
            config.max_items_per_category,
            TagPathIssue {
                rel_path: rel_path.to_string(),
                kind: TagIssueKind::Mojibake,
                severity: IssueSeverity::Warn,
                detail: format!("Suspected mojibake in {}", mojibake_fields.join("; ")),
            },
        );
    }

    if info.tags_expected && !missing_fields.is_empty() {
        summary.tag_path_issue_count += 1;
        push_capped(
            out,
            &mut summary.tag_issues_truncated,
            config.max_items_per_category,
            TagPathIssue {
                rel_path: rel_path.to_string(),
                kind: TagIssueKind::MissingMetadata,
                severity: IssueSeverity::Warn,
                detail: format!("Missing {}", missing_fields.join(", ")),
            },
        );
    }
}

/// Detects common UTF-8-as-Latin-1, Windows-1252 C1, Shift-JIS/CP1252 garbling, and U+FFFD.
pub fn detect_mojibake(text: &str) -> Option<&'static str> {
    if text.contains('\u{FFFD}') {
        return Some("contains U+FFFD replacement character");
    }
    if text.chars().any(|c| ('\u{0080}'..='\u{009F}').contains(&c)) {
        return Some("contains C1/Windows-1252 control codepoints");
    }

    // Check classic multi-byte UTF-8 decoded as Latin-1 / Windows-1252 sequences
    let chars: Vec<char> = text.chars().collect();
    let mut utf8_as_latin1_hits = 0usize;
    for w in chars.windows(2) {
        let (a, b) = (w[0], w[1]);
        let is_pair = (a == '\u{00C3}' && ('\u{0080}'..='\u{00BF}').contains(&b)) // Ãx
            || (a == '\u{00C2}' && ('\u{00A0}'..='\u{00BF}').contains(&b)) // Âx
            || (a == '\u{00E2}' && b == '\u{20AC}') // â€ (smart quotes/dashes)
            || (a == '\u{00E3}' && matches!(b, '\u{0080}'..='\u{00BF}' | '\u{0192}' | '\u{201A}' | '\u{201E}')) // ãƒ / ã‚
            || (matches!(a, '\u{00D0}' | '\u{00D1}') && ('\u{0080}'..='\u{00BF}').contains(&b)) // Cyrillic UTF-8 as Latin-1
            || (a == '\u{00EF}' && matches!(b, '\u{00BC}' | '\u{00BD}')); // ï¼ / ï½
        if is_pair {
            utf8_as_latin1_hits += 1;
        }
    }
    if utf8_as_latin1_hits >= 1 && chars.windows(3).any(|w| w[0] == '\u{00E2}' && w[1] == '\u{20AC}') {
        return Some("UTF-8 punctuation decoded as Windows-1252");
    }
    if utf8_as_latin1_hits >= 2 {
        return Some("UTF-8 bytes decoded as Latin-1/Windows-1252");
    }
    // Single unambiguous CJK/Japanese mojibake cluster (e.g., "ãƒ", "æ–", "å¤")
    if chars.windows(2).any(|w| {
        (w[0] == '\u{00E3}' && matches!(w[1], '\u{0192}' | '\u{201A}' | '\u{0081}' | '\u{0082}' | '\u{0083}'))
            || (w[0] == '\u{00EF}' && matches!(w[1], '\u{00BC}' | '\u{00BD}'))
    }) {
        return Some("Japanese/CJK UTF-8 decoded as Latin-1/Windows-1252");
    }

    // Shift-JIS decoded as Latin-1/CP1252 often leaves high Latin-1 characters interspersed with half-width katakana or box/currency artifacts
    let has_halfwidth_kata = chars.iter().any(|c| ('\u{FF61}'..='\u{FF9F}').contains(c));
    let has_latin1_sup = chars
        .iter()
        .any(|c| ('\u{00C0}'..='\u{00FF}').contains(c) && !matches!(c, '\u{00D7}' | '\u{00F7}'));
    if has_halfwidth_kata && has_latin1_sup {
        return Some("mixed half-width katakana and Latin-1 (possible Shift-JIS mojibake)");
    }

    None
}

pub fn normalize_tag_key(raw: &str) -> String {
    let mut out = String::with_capacity(raw.len());
    let mut prev_space = true;
    for ch in raw.chars() {
        if ch.is_alphanumeric() {
            for lc in ch.to_lowercase() {
                out.push(lc);
            }
            prev_space = false;
        } else if !prev_space {
            out.push(' ');
            prev_space = true;
        }
    }
    out.trim().to_string()
}

fn inspect_audio_file(path: &Path, file_size: u64) -> Result<AudioInspection> {
    let ext = path
        .extension()
        .and_then(|e| e.to_str())
        .map(|s| s.to_ascii_lowercase())
        .unwrap_or_default();

    let mut f = File::open(path)?;
    match ext.as_str() {
        "flac" => inspect_flac(&mut f),
        "mp3" => inspect_mp3(&mut f, file_size),
        "ogg" | "opus" => inspect_ogg(&mut f),
        "m4a" => inspect_m4a(&mut f, file_size),
        "wv" | "ape" => inspect_ape(&mut f, file_size),
        "wav" | "aiff" | "aif" => Ok(AudioInspection {
            tags_expected: false,
            ..AudioInspection::default()
        }),
        _ => Ok(AudioInspection::default()),
    }
}

fn inspect_flac(f: &mut File) -> Result<AudioInspection> {
    let mut info = AudioInspection {
        tags_expected: true,
        ..AudioInspection::default()
    };
    let mut magic = [0u8; 4];
    if f.read_exact(&mut magic).is_err() || &magic != b"fLaC" {
        return Ok(info);
    }
    for _ in 0..128 {
        let mut hdr = [0u8; 4];
        if f.read_exact(&mut hdr).is_err() {
            break;
        }
        let is_last = (hdr[0] & 0x80) != 0;
        let block_type = hdr[0] & 0x7F;
        let block_len = u32::from_be_bytes([0, hdr[1], hdr[2], hdr[3]]) as u64;
        if block_len > 32 * 1024 * 1024 {
            break;
        }
        let block_start = f.stream_position()?;
        match block_type {
            0 if block_len >= 18 => {
                let mut si = [0u8; 34];
                let to_read = (block_len as usize).min(34);
                if f.read_exact(&mut si[..to_read]).is_ok() && to_read >= 18 {
                    let sr = ((si[10] as u32) << 12)
                        | ((si[11] as u32) << 4)
                        | ((si[12] as u32) >> 4);
                    let total_samples = (((si[13] & 0x0F) as u64) << 32)
                        | u32::from_be_bytes([si[14], si[15], si[16], si[17]]) as u64;
                    if sr > 0 && total_samples > 0 {
                        info.duration_secs = Some((total_samples / sr as u64) as u32);
                    }
                }
            }
            4 if block_len <= MAX_TAG_READ_BYTES as u64 => {
                let mut buf = vec![0u8; block_len as usize];
                if f.read_exact(&mut buf).is_ok() {
                    parse_vorbis_comment_block(&buf, &mut info);
                }
            }
            6 => {
                if let Some(cov) = parse_flac_picture_block(f, block_len)? {
                    replace_larger_cover(&mut info.embedded_cover, cov);
                }
            }
            _ => {}
        }
        f.seek(SeekFrom::Start(block_start.saturating_add(block_len)))?;
        if is_last {
            break;
        }
    }
    Ok(info)
}

fn replace_larger_cover(slot: &mut Option<EmbeddedCoverInfo>, candidate: EmbeddedCoverInfo) {
    let replace = match slot {
        None => true,
        Some(cur) => candidate.bytes > cur.bytes,
    };
    if replace {
        *slot = Some(candidate);
    }
}

fn parse_flac_picture_block<R: Read + Seek>(r: &mut R, block_len: u64) -> Result<Option<EmbeddedCoverInfo>> {
    if block_len < 32 {
        return Ok(None);
    }
    let start = r.stream_position()?;
    let peek_len = (block_len as usize).min(512);
    let mut buf = vec![0u8; peek_len];
    let n = r.read(&mut buf)?;
    let slice = &buf[..n];
    if slice.len() < 8 {
        return Ok(None);
    }
    let mime_len = u32::from_be_bytes([slice[4], slice[5], slice[6], slice[7]]) as usize;
    let after_mime = 8usize.saturating_add(mime_len);
    if after_mime.saturating_add(4) > slice.len() {
        return Ok(Some(EmbeddedCoverInfo {
            format: None,
            width: None,
            height: None,
            bytes: block_len,
        }));
    }
    let desc_len = u32::from_be_bytes([
        slice[after_mime],
        slice[after_mime + 1],
        slice[after_mime + 2],
        slice[after_mime + 3],
    ]) as usize;
    let meta_off = after_mime.saturating_add(4).saturating_add(desc_len);
    if meta_off.saturating_add(20) > slice.len() {
        return Ok(Some(EmbeddedCoverInfo {
            format: None,
            width: None,
            height: None,
            bytes: block_len,
        }));
    }
    let width = u32::from_be_bytes([
        slice[meta_off],
        slice[meta_off + 1],
        slice[meta_off + 2],
        slice[meta_off + 3],
    ]);
    let height = u32::from_be_bytes([
        slice[meta_off + 4],
        slice[meta_off + 5],
        slice[meta_off + 6],
        slice[meta_off + 7],
    ]);
    let data_len = u32::from_be_bytes([
        slice[meta_off + 16],
        slice[meta_off + 17],
        slice[meta_off + 18],
        slice[meta_off + 19],
    ]) as u64;
    let img_off = start + (meta_off + 20) as u64;
    r.seek(SeekFrom::Start(img_off))?;
    let hdr = inspect_image_header_reader(r).ok().flatten();
    let (w, h, fmt) = match hdr {
        Some(hinfo) => (Some(hinfo.width), Some(hinfo.height), Some(hinfo.kind)),
        None => (
            (width > 0).then_some(width),
            (height > 0).then_some(height),
            None,
        ),
    };
    Ok(Some(EmbeddedCoverInfo {
        format: fmt,
        width: w,
        height: h,
        bytes: data_len.min(block_len),
    }))
}

fn parse_vorbis_comment_block(buf: &[u8], info: &mut AudioInspection) {
    if buf.len() < 8 {
        return;
    }
    let vendor_len = u32::from_le_bytes([buf[0], buf[1], buf[2], buf[3]]) as usize;
    let list_off = 4usize.saturating_add(vendor_len);
    if list_off.saturating_add(4) > buf.len() {
        return;
    }
    let count = (u32::from_le_bytes([
        buf[list_off],
        buf[list_off + 1],
        buf[list_off + 2],
        buf[list_off + 3],
    ]) as usize)
        .min(MAX_TAG_ITEMS);
    let mut pos = list_off + 4;
    for _ in 0..count {
        if pos.saturating_add(4) > buf.len() {
            break;
        }
        let len = u32::from_le_bytes([buf[pos], buf[pos + 1], buf[pos + 2], buf[pos + 3]]) as usize;
        pos += 4;
        if pos.saturating_add(len) > buf.len() {
            break;
        }
        let entry_bytes = &buf[pos..pos + len];
        pos += len;
        let entry = match std::str::from_utf8(entry_bytes) {
            Ok(s) => s,
            Err(_) => {
                info.invalid_utf8 = true;
                continue;
            }
        };
        let Some((k, v)) = entry.split_once('=') else {
            continue;
        };
        if k.eq_ignore_ascii_case("TITLE") && info.title.is_none() {
            info.title = Some(v.to_string());
        } else if k.eq_ignore_ascii_case("ARTIST") && info.artist.is_none() {
            info.artist = Some(v.to_string());
        } else if k.eq_ignore_ascii_case("ALBUM") && info.album.is_none() {
            info.album = Some(v.to_string());
        } else if k.eq_ignore_ascii_case("METADATA_BLOCK_PICTURE") {
            let approx_bytes = (v.len() * 3 / 4) as u64;
            replace_larger_cover(
                &mut info.embedded_cover,
                EmbeddedCoverInfo {
                    format: None,
                    width: None,
                    height: None,
                    bytes: approx_bytes,
                },
            );
        }
    }
}

fn inspect_ogg(f: &mut File) -> Result<AudioInspection> {
    let mut info = AudioInspection {
        tags_expected: true,
        ..AudioInspection::default()
    };
    let mut buf = vec![0u8; 128 * 1024];
    let n = f.read(&mut buf)?;
    let slice = &buf[..n];
    if slice.len() < 27 || &slice[..4] != b"OggS" {
        return Ok(info);
    }
    // Concatenate Ogg packet payloads from initial pages (bounded 128 KiB)
    let mut pos = 0usize;
    let mut assembled = Vec::new();
    let mut pages = 0usize;
    while pos + 27 <= slice.len() && pages < 32 {
        if &slice[pos..pos + 4] != b"OggS" {
            break;
        }
        let segs = slice[pos + 26] as usize;
        if pos + 27 + segs > slice.len() {
            break;
        }
        let body_len: usize = slice[pos + 27..pos + 27 + segs]
            .iter()
            .map(|&b| b as usize)
            .sum();
        let body_start = pos + 27 + segs;
        if body_start + body_len > slice.len() {
            break;
        }
        if assembled.len() + body_len <= MAX_TAG_READ_BYTES {
            assembled.extend_from_slice(&slice[body_start..body_start + body_len]);
        }
        pos = body_start + body_len;
        pages += 1;
    }

    if let Some(off) = find_subslice(&assembled, b"\x03vorbis") {
        parse_vorbis_comment_block(&assembled[off + 7..], &mut info);
    } else if let Some(off) = find_subslice(&assembled, b"OpusTags") {
        parse_vorbis_comment_block(&assembled[off + 8..], &mut info);
    }
    Ok(info)
}

fn find_subslice(haystack: &[u8], needle: &[u8]) -> Option<usize> {
    haystack.windows(needle.len()).position(|w| w == needle)
}

fn syncsafe_u32(b: [u8; 4]) -> Option<u32> {
    if b.iter().any(|&x| (x & 0x80) != 0) {
        return None;
    }
    Some(
        ((b[0] as u32) << 21)
            | ((b[1] as u32) << 14)
            | ((b[2] as u32) << 7)
            | (b[3] as u32),
    )
}

fn inspect_mp3(f: &mut File, file_size: u64) -> Result<AudioInspection> {
    let mut info = AudioInspection {
        tags_expected: true,
        ..AudioInspection::default()
    };
    let mut hdr = [0u8; 10];
    if f.read_exact(&mut hdr).is_ok() && &hdr[..3] == b"ID3" {
        let ver = hdr[3];
        let flags = hdr[5];
        if (2..=4).contains(&ver)
            && let Some(tag_size) = syncsafe_u32([hdr[6], hdr[7], hdr[8], hdr[9]])
        {
            let tag_end = 10u64.saturating_add(tag_size as u64).min(file_size);
            if (flags & 0x40) != 0 && ver >= 3 && f.stream_position()? + 4 <= tag_end {
                let mut ext = [0u8; 4];
                if f.read_exact(&mut ext).is_ok() {
                    let ext_skip = if ver == 4 {
                        syncsafe_u32(ext).unwrap_or(0).saturating_sub(4)
                    } else {
                        u32::from_be_bytes(ext)
                    };
                    let next = f.stream_position()?.saturating_add(ext_skip as u64).min(tag_end);
                    let _ = f.seek(SeekFrom::Start(next));
                }
            }

            for _ in 0..MAX_TAG_ITEMS {
                let pos = f.stream_position()?;
                if pos >= tag_end {
                    break;
                }
                if ver == 2 {
                    if pos + 6 > tag_end {
                        break;
                    }
                    let mut fh = [0u8; 6];
                    if f.read_exact(&mut fh).is_err() || fh[0] == 0 {
                        break;
                    }
                    let frame_size = u32::from_be_bytes([0, fh[3], fh[4], fh[5]]) as u64;
                    if frame_size == 0 || pos + 6 + frame_size > tag_end {
                        break;
                    }
                    let id = &fh[..3];
                    if matches!(id, b"TT2" | b"TP1" | b"TAL") && frame_size <= MAX_SINGLE_FRAME_BYTES as u64 {
                        let mut raw = vec![0u8; frame_size as usize];
                        if f.read_exact(&mut raw).is_ok() {
                            let decoded = decode_id3_text(&raw, &mut info);
                            match id {
                                b"TT2" if info.title.is_none() => info.title = decoded,
                                b"TP1" if info.artist.is_none() => info.artist = decoded,
                                b"TAL" if info.album.is_none() => info.album = decoded,
                                _ => {}
                            }
                        }
                    } else if id == b"PIC" {
                        let cov = parse_id3_apic(f, frame_size, true)?;
                        replace_larger_cover(&mut info.embedded_cover, cov);
                    }
                    f.seek(SeekFrom::Start(pos + 6 + frame_size))?;
                } else {
                    if pos + 10 > tag_end {
                        break;
                    }
                    let mut fh = [0u8; 10];
                    if f.read_exact(&mut fh).is_err() || fh[0] == 0 {
                        break;
                    }
                    let frame_size = if ver == 4 {
                        match syncsafe_u32([fh[4], fh[5], fh[6], fh[7]]) {
                            Some(s) => s as u64,
                            None => break,
                        }
                    } else {
                        u32::from_be_bytes([fh[4], fh[5], fh[6], fh[7]]) as u64
                    };
                    if frame_size == 0 || pos + 10 + frame_size > tag_end {
                        break;
                    }
                    let id = &fh[..4];
                    if matches!(id, b"TIT2" | b"TPE1" | b"TALB")
                        && frame_size <= MAX_SINGLE_FRAME_BYTES as u64
                    {
                        let mut raw = vec![0u8; frame_size as usize];
                        if f.read_exact(&mut raw).is_ok() {
                            let decoded = decode_id3_text(&raw, &mut info);
                            match id {
                                b"TIT2" if info.title.is_none() => info.title = decoded,
                                b"TPE1" if info.artist.is_none() => info.artist = decoded,
                                b"TALB" if info.album.is_none() => info.album = decoded,
                                _ => {}
                            }
                        }
                    } else if id == b"APIC" {
                        let cov = parse_id3_apic(f, frame_size, false)?;
                        replace_larger_cover(&mut info.embedded_cover, cov);
                    }
                    f.seek(SeekFrom::Start(pos + 10 + frame_size))?;
                }
            }
        }
    }

    // Fallback to ID3v1 (last 128 bytes) if any core field missing
    if (info.title.is_none() || info.artist.is_none() || info.album.is_none()) && file_size >= 128 {
        f.seek(SeekFrom::Start(file_size - 128))?;
        let mut v1 = [0u8; 128];
        if f.read_exact(&mut v1).is_ok() && &v1[..3] == b"TAG" {
            let decode_v1 = |slice: &[u8]| -> Option<String> {
                let end = slice.iter().position(|&b| b == 0).unwrap_or(slice.len());
                let s: String = slice[..end].iter().map(|&b| b as char).collect();
                let trimmed = s.trim();
                (!trimmed.is_empty()).then(|| trimmed.to_string())
            };
            if info.title.is_none() {
                info.title = decode_v1(&v1[3..33]);
            }
            if info.artist.is_none() {
                info.artist = decode_v1(&v1[33..63]);
            }
            if info.album.is_none() {
                info.album = decode_v1(&v1[63..93]);
            }
        }
    }

    Ok(info)
}

fn parse_id3_apic(f: &mut File, frame_size: u64, is_v2_2: bool) -> Result<EmbeddedCoverInfo> {
    let start = f.stream_position()?;
    let peek = (frame_size as usize).min(512);
    let mut buf = vec![0u8; peek];
    let n = f.read(&mut buf)?;
    let slice = &buf[..n];
    if slice.is_empty() {
        return Ok(EmbeddedCoverInfo {
            format: None,
            width: None,
            height: None,
            bytes: frame_size,
        });
    }
    let enc = slice[0];
    let mut idx = 1usize;
    if is_v2_2 {
        idx = idx.saturating_add(3); // 3-byte image format ("JPG"/"PNG")
    } else {
        while idx < slice.len() && slice[idx] != 0 {
            idx += 1;
        }
        idx += 1; // skip NUL
    }
    if idx < slice.len() {
        idx += 1; // picture type
    }
    // Skip description (NUL or 00 00 for UTF-16)
    if enc == 1 || enc == 2 {
        while idx + 1 < slice.len() {
            if slice[idx] == 0 && slice[idx + 1] == 0 {
                idx += 2;
                break;
            }
            idx += 2;
        }
    } else {
        while idx < slice.len() && slice[idx] != 0 {
            idx += 1;
        }
        if idx < slice.len() {
            idx += 1;
        }
    }

    if idx < slice.len() {
        f.seek(SeekFrom::Start(start + idx as u64))?;
        let hdr = inspect_image_header_reader(f).ok().flatten();
        return Ok(EmbeddedCoverInfo {
            format: hdr.map(|h| h.kind),
            width: hdr.map(|h| h.width),
            height: hdr.map(|h| h.height),
            bytes: frame_size.saturating_sub(idx as u64),
        });
    }
    Ok(EmbeddedCoverInfo {
        format: None,
        width: None,
        height: None,
        bytes: frame_size,
    })
}

fn decode_id3_text(raw: &[u8], info: &mut AudioInspection) -> Option<String> {
    let (&enc, payload) = raw.split_first()?;
    let decoded = match enc {
        0 => {
            let trimmed = trim_nul_bytes(payload);
            if trimmed.iter().any(|&b| b >= 0x80) {
                if std::str::from_utf8(trimmed).is_ok() {
                    info.encoding_notes
                        .push("UTF-8 bytes stored in ISO-8859-1 ID3v2 frame".into());
                } else if trimmed.iter().any(|&b| (0x80..=0x9F).contains(&b)) {
                    info.encoding_notes
                        .push("Windows-1252/C1 bytes stored in ISO-8859-1 ID3v2 frame".into());
                }
            }
            trimmed.iter().map(|&b| b as char).collect::<String>()
        }
        1 => decode_utf16_with_bom(payload, &mut info.invalid_utf8),
        2 => decode_utf16_be(payload, &mut info.invalid_utf8),
        3 => {
            let trimmed = trim_nul_bytes(payload);
            match std::str::from_utf8(trimmed) {
                Ok(s) => s.to_string(),
                Err(_) => {
                    info.invalid_utf8 = true;
                    String::from_utf8_lossy(trimmed).into_owned()
                }
            }
        }
        _ => {
            info.encoding_notes
                .push(format!("unsupported ID3v2 text encoding byte {enc}"));
            return None;
        }
    };
    let s = decoded.trim().to_string();
    (!s.is_empty()).then_some(s)
}

fn trim_nul_bytes(mut b: &[u8]) -> &[u8] {
    while let Some(last) = b.last()
        && *last == 0
    {
        b = &b[..b.len() - 1];
    }
    if let Some(pos) = b.iter().position(|&x| x == 0) {
        &b[..pos]
    } else {
        b
    }
}

fn decode_utf16_with_bom(b: &[u8], invalid: &mut bool) -> String {
    if b.len() < 2 {
        return String::new();
    }
    let (le, rest) = match (b[0], b[1]) {
        (0xFF, 0xFE) => (true, &b[2..]),
        (0xFE, 0xFF) => (false, &b[2..]),
        _ => (true, b),
    };
    decode_utf16_pairs(rest, le, invalid)
}

fn decode_utf16_be(b: &[u8], invalid: &mut bool) -> String {
    decode_utf16_pairs(b, false, invalid)
}

fn decode_utf16_pairs(b: &[u8], le: bool, invalid: &mut bool) -> String {
    let mut units = Vec::with_capacity(b.len() / 2);
    for chunk in b.chunks_exact(2) {
        let u = if le {
            u16::from_le_bytes([chunk[0], chunk[1]])
        } else {
            u16::from_be_bytes([chunk[0], chunk[1]])
        };
        if u == 0 {
            break;
        }
        units.push(u);
    }
    let mut out = String::new();
    for r in char::decode_utf16(units) {
        match r {
            Ok(c) => out.push(c),
            Err(_) => {
                *invalid = true;
                out.push('\u{FFFD}');
            }
        }
    }
    out
}

fn inspect_m4a(f: &mut File, file_size: u64) -> Result<AudioInspection> {
    let mut info = AudioInspection {
        tags_expected: true,
        ..AudioInspection::default()
    };
    walk_mp4_boxes(f, 0, file_size, 0, &mut info)?;
    Ok(info)
}

fn walk_mp4_boxes(
    f: &mut File,
    start: u64,
    end: u64,
    depth: usize,
    info: &mut AudioInspection,
) -> Result<()> {
    if depth > 8 || start >= end {
        return Ok(());
    }
    let mut pos = start;
    for _ in 0..512 {
        if pos + 8 > end {
            break;
        }
        f.seek(SeekFrom::Start(pos))?;
        let mut hdr = [0u8; 8];
        if f.read_exact(&mut hdr).is_err() {
            break;
        }
        let raw_size = u32::from_be_bytes([hdr[0], hdr[1], hdr[2], hdr[3]]) as u64;
        let kind = [hdr[4], hdr[5], hdr[6], hdr[7]];
        let (box_size, header_len) = if raw_size == 1 {
            if pos + 16 > end {
                break;
            }
            let mut ext = [0u8; 8];
            if f.read_exact(&mut ext).is_err() {
                break;
            }
            (u64::from_be_bytes(ext), 16u64)
        } else if raw_size == 0 {
            (end - pos, 8u64)
        } else {
            (raw_size, 8u64)
        };
        if box_size < header_len || pos + box_size > end {
            break;
        }
        let box_end = pos + box_size;
        let payload_start = pos + header_len;

        match &kind {
            b"moov" | b"udta" | b"ilst" => {
                walk_mp4_boxes(f, payload_start, box_end, depth + 1, info)?;
            }
            b"meta" => {
                // MP4 `meta` box is a FullBox with 4-byte version+flags before child atoms
                if payload_start + 4 <= box_end {
                    walk_mp4_boxes(f, payload_start + 4, box_end, depth + 1, info)?;
                }
            }
            b"mvhd" => {
                let len = (box_end - payload_start).min(36) as usize;
                let mut mbuf = vec![0u8; len];
                if f.read_exact(&mut mbuf).is_ok() && !mbuf.is_empty() {
                    if mbuf[0] == 0 && mbuf.len() >= 20 {
                        let ts = u32::from_be_bytes([mbuf[12], mbuf[13], mbuf[14], mbuf[15]]);
                        let dur = u32::from_be_bytes([mbuf[16], mbuf[17], mbuf[18], mbuf[19]]);
                        if ts > 0 {
                            info.duration_secs = Some(dur / ts);
                        }
                    } else if mbuf[0] == 1 && mbuf.len() >= 32 {
                        let ts = u32::from_be_bytes([mbuf[20], mbuf[21], mbuf[22], mbuf[23]]);
                        let dur = u64::from_be_bytes([
                            mbuf[24], mbuf[25], mbuf[26], mbuf[27], mbuf[28], mbuf[29], mbuf[30],
                            mbuf[31],
                        ]);
                        if ts > 0 {
                            info.duration_secs = Some((dur / ts as u64) as u32);
                        }
                    }
                }
            }
            b"\xa9nam" | b"\xa9ART" | b"\xa9alb" => {
                if let Some(txt) = read_mp4_ilst_text(f, payload_start, box_end, &mut info.invalid_utf8)? {
                    match &kind {
                        b"\xa9nam" if info.title.is_none() => info.title = Some(txt),
                        b"\xa9ART" if info.artist.is_none() => info.artist = Some(txt),
                        b"\xa9alb" if info.album.is_none() => info.album = Some(txt),
                        _ => {}
                    }
                }
            }
            b"covr" => {
                if let Some(cov) = read_mp4_covr(f, payload_start, box_end)? {
                    replace_larger_cover(&mut info.embedded_cover, cov);
                }
            }
            _ => {}
        }

        pos = box_end;
    }
    Ok(())
}

fn read_mp4_ilst_text(
    f: &mut File,
    start: u64,
    end: u64,
    invalid_utf8: &mut bool,
) -> Result<Option<String>> {
    if start + 16 > end {
        return Ok(None);
    }
    f.seek(SeekFrom::Start(start))?;
    let mut dh = [0u8; 16];
    if f.read_exact(&mut dh).is_err() || &dh[4..8] != b"data" {
        return Ok(None);
    }
    let data_len = u32::from_be_bytes([dh[0], dh[1], dh[2], dh[3]]) as u64;
    if data_len < 16 || start + data_len > end {
        return Ok(None);
    }
    let text_len = (data_len - 16).min(MAX_SINGLE_FRAME_BYTES as u64) as usize;
    let mut raw = vec![0u8; text_len];
    f.read_exact(&mut raw)?;
    let s = match std::str::from_utf8(&raw) {
        Ok(s) => s.trim().to_string(),
        Err(_) => {
            *invalid_utf8 = true;
            String::from_utf8_lossy(&raw).trim().to_string()
        }
    };
    Ok((!s.is_empty()).then_some(s))
}

fn read_mp4_covr(f: &mut File, start: u64, end: u64) -> Result<Option<EmbeddedCoverInfo>> {
    if start + 16 > end {
        return Ok(None);
    }
    f.seek(SeekFrom::Start(start))?;
    let mut dh = [0u8; 16];
    if f.read_exact(&mut dh).is_err() || &dh[4..8] != b"data" {
        return Ok(None);
    }
    let data_len = u32::from_be_bytes([dh[0], dh[1], dh[2], dh[3]]) as u64;
    if data_len < 16 || start + data_len > end {
        return Ok(None);
    }
    let payload_bytes = data_len - 16;
    let hdr = inspect_image_header_reader(f).ok().flatten();
    Ok(Some(EmbeddedCoverInfo {
        format: hdr.map(|h| h.kind),
        width: hdr.map(|h| h.width),
        height: hdr.map(|h| h.height),
        bytes: payload_bytes,
    }))
}

fn inspect_ape(f: &mut File, file_size: u64) -> Result<AudioInspection> {
    let mut info = AudioInspection {
        tags_expected: true,
        ..AudioInspection::default()
    };
    if file_size < 32 {
        return Ok(info);
    }
    f.seek(SeekFrom::Start(file_size - 32))?;
    let mut footer = [0u8; 32];
    if f.read_exact(&mut footer).is_err() || &footer[..8] != b"APETAGEX" {
        return Ok(info);
    }
    let tag_size = u32::from_le_bytes([footer[12], footer[13], footer[14], footer[15]]) as u64;
    let item_count = (u32::from_le_bytes([footer[16], footer[17], footer[18], footer[19]]) as usize)
        .min(MAX_TAG_ITEMS);
    if tag_size < 32 || tag_size > MAX_TAG_READ_BYTES as u64 || tag_size > file_size {
        return Ok(info);
    }
    f.seek(SeekFrom::Start(file_size - tag_size))?;
    let body_len = (tag_size - 32) as usize;
    let mut buf = vec![0u8; body_len];
    if f.read_exact(&mut buf).is_err() {
        return Ok(info);
    }
    let mut pos = 0usize;
    for _ in 0..item_count {
        if pos + 8 > buf.len() {
            break;
        }
        let val_len = u32::from_le_bytes([buf[pos], buf[pos + 1], buf[pos + 2], buf[pos + 3]]) as usize;
        pos += 8;
        let Some(nul_rel) = buf[pos..].iter().position(|&b| b == 0) else {
            break;
        };
        let key = String::from_utf8_lossy(&buf[pos..pos + nul_rel]).to_string();
        pos += nul_rel + 1;
        if pos.saturating_add(val_len) > buf.len() {
            break;
        }
        let val_bytes = &buf[pos..pos + val_len];
        pos += val_len;
        if let Ok(val) = std::str::from_utf8(val_bytes) {
            let trimmed = val.trim();
            if !trimmed.is_empty() {
                if key.eq_ignore_ascii_case("Title") && info.title.is_none() {
                    info.title = Some(trimmed.to_string());
                } else if key.eq_ignore_ascii_case("Artist") && info.artist.is_none() {
                    info.artist = Some(trimmed.to_string());
                } else if key.eq_ignore_ascii_case("Album") && info.album.is_none() {
                    info.album = Some(trimmed.to_string());
                }
            }
        } else {
            info.invalid_utf8 = true;
        }
    }
    Ok(info)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn temp_root(tag: &str) -> PathBuf {
        let dir = std::env::temp_dir().join(format!("discfw-doctor-{tag}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    fn make_png_bytes(w: u32, h: u32) -> Vec<u8> {
        let img = DynamicImage::new_rgb8(w, h);
        let mut out = Cursor::new(Vec::new());
        img.write_to(&mut out, ImageFormat::Png).unwrap();
        out.into_inner()
    }

    fn make_jpeg_bytes(w: u32, h: u32) -> Vec<u8> {
        let img = DynamicImage::new_rgb8(w, h);
        let mut out = Cursor::new(Vec::new());
        img.write_to(&mut out, ImageFormat::Jpeg).unwrap();
        out.into_inner()
    }

    fn make_flac_bytes(title: &str, artist: &str, album: &str, sample_rate: u32, total_samples: u64) -> Vec<u8> {
        let mut out = Vec::new();
        out.extend_from_slice(b"fLaC");
        // STREAMINFO (type 0, len 34)
        out.extend_from_slice(&[0x00, 0x00, 0x00, 34]);
        let mut si = [0u8; 34];
        si[10] = ((sample_rate >> 12) & 0xFF) as u8;
        si[11] = ((sample_rate >> 4) & 0xFF) as u8;
        si[12] = ((sample_rate & 0x0F) << 4) as u8;
        si[13] = ((total_samples >> 32) & 0x0F) as u8;
        si[14..18].copy_from_slice(&((total_samples & 0xFFFF_FFFF) as u32).to_be_bytes());
        out.extend_from_slice(&si);

        // VORBIS_COMMENT (type 4, last block)
        let mut vc = Vec::new();
        vc.extend_from_slice(&0u32.to_le_bytes()); // vendor len
        let mut comments = Vec::new();
        if !title.is_empty() {
            comments.push(format!("TITLE={title}"));
        }
        if !artist.is_empty() {
            comments.push(format!("ARTIST={artist}"));
        }
        if !album.is_empty() {
            comments.push(format!("ALBUM={album}"));
        }
        vc.extend_from_slice(&(comments.len() as u32).to_le_bytes());
        for c in comments {
            vc.extend_from_slice(&(c.len() as u32).to_le_bytes());
            vc.extend_from_slice(c.as_bytes());
        }
        let len_bytes = (vc.len() as u32).to_be_bytes();
        out.extend_from_slice(&[0x84, len_bytes[1], len_bytes[2], len_bytes[3]]);
        out.extend_from_slice(&vc);
        out
    }

    fn make_id3v2_mp3(frames: &[(&[u8; 4], &[u8])]) -> Vec<u8> {
        let mut body = Vec::new();
        for (id, payload) in frames {
            body.extend_from_slice(*id);
            body.extend_from_slice(&(payload.len() as u32).to_be_bytes());
            body.extend_from_slice(&[0, 0]);
            body.extend_from_slice(payload);
        }
        let sz = body.len() as u32;
        let syncsafe = [
            ((sz >> 21) & 0x7F) as u8,
            ((sz >> 14) & 0x7F) as u8,
            ((sz >> 7) & 0x7F) as u8,
            (sz & 0x7F) as u8,
        ];
        let mut out = Vec::new();
        out.extend_from_slice(b"ID3");
        out.extend_from_slice(&[3, 0, 0]);
        out.extend_from_slice(&syncsafe);
        out.extend_from_slice(&body);
        out.extend_from_slice(b"\xFF\xFB\x90\x00"); // dummy MPEG frame sync
        out
    }

    #[test]
    fn image_header_parsers_png_and_jpeg() {
        let png = make_png_bytes(1200, 900);
        let h_png = inspect_image_header_reader(&mut Cursor::new(&png))
            .unwrap()
            .unwrap();
        assert_eq!(h_png.kind, ImageKind::Png);
        assert_eq!((h_png.width, h_png.height), (1200, 900));

        let jpg = make_jpeg_bytes(1600, 1200);
        let h_jpg = inspect_image_header_reader(&mut Cursor::new(&jpg))
            .unwrap()
            .unwrap();
        assert_eq!(h_jpg.kind, ImageKind::Jpeg);
        assert_eq!((h_jpg.width, h_jpg.height), (1600, 1200));
    }

    #[test]
    fn mojibake_detection_catches_real_patterns_and_avoids_clean_utf8() {
        assert!(detect_mojibake("Caf\u{00C3}\u{00A9} \u{00C3}\u{00A9}t\u{00C3}\u{00A9}").is_some());
        assert!(detect_mojibake("Track \u{00E2}\u{20AC}\u{2122} Title").is_some());
        assert!(detect_mojibake("Broken\u{FFFD}Name").is_some());
        assert!(detect_mojibake("\u{00E3}\u{0192}\u{00BB}").is_some());
        assert!(detect_mojibake("Joe Hisaishi - 風の通り道").is_none());
        assert!(detect_mojibake("Café Été — Björk").is_none());
    }

    #[test]
    fn full_scan_covers_tags_dups_lrc_and_reports() {
        let root = temp_root("scan");
        let album1 = root.join("ArtistA").join("Album1");
        let album2 = root.join("ArtistA").join("Album2");
        fs::create_dir_all(&album1).unwrap();
        fs::create_dir_all(&album2).unwrap();

        // Oversized standalone cover
        fs::write(album1.join("cover.jpg"), make_jpeg_bytes(1200, 1200)).unwrap();
        // Normal standalone cover (no issue)
        fs::write(album2.join("cover.png"), make_png_bytes(600, 600)).unwrap();

        // Identical duplicate FLACs
        let flac1 = make_flac_bytes("Path of the Wind", "Joe Hisaishi", "Totoro", 44100, 44100 * 180);
        fs::write(album1.join("01 Path.flac"), &flac1).unwrap();
        fs::write(album2.join("01 Path Copy.flac"), &flac1).unwrap();
        fs::write(album1.join("01 Path.lrc"), "[00:01.00]La la").unwrap();

        // Missing album + mojibake ID3v2 MP3 (UTF-8 marked as ISO-8859-1)
        let mut tit2 = vec![0u8]; // enc 0 = ISO-8859-1
        tit2.extend_from_slice("Caf\u{00E9} \u{00E9}t\u{00E9}".as_bytes());
        let mut tpe1 = vec![3u8]; // UTF-8
        tpe1.extend_from_slice(b"Artist");
        let mp3 = make_id3v2_mp3(&[(b"TIT2", &tit2), (b"TPE1", &tpe1)]);
        fs::write(album1.join("02 Track.mp3"), mp3).unwrap();

        let rep = Reporter::new(|_| {});
        let report = scan_library(&root, &DoctorConfig::default(), &rep).unwrap();

        assert_eq!(report.summary.audio_files_scanned, 3);
        assert_eq!(report.summary.image_files_scanned, 2);
        assert_eq!(report.summary.oversized_cover_count, 1);
        assert_eq!(report.summary.resize_eligible_cover_count, 1);
        assert_eq!(report.summary.exact_duplicate_groups, 1);
        assert_eq!(report.summary.tracks_with_lrc, 1);
        assert_eq!(report.summary.tracks_missing_lrc, 2);
        assert!(report.tag_path_issues.iter().any(|i| i.kind == TagIssueKind::MissingMetadata));
        assert!(report.tag_path_issues.iter().any(|i| i.kind == TagIssueKind::Mojibake));

        let json_path = root.join("report.json");
        let csv_path = root.join("report.csv");
        export_report_json(&report, &json_path).unwrap();
        export_report_csv(&report, &csv_path).unwrap();
        assert!(fs::read_to_string(&json_path).unwrap().contains("oversized_cover_count"));
        assert!(fs::read_to_string(&csv_path).unwrap().contains("duplicate_exact"));

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn cover_resize_requires_confirmation_and_creates_orig_backup() {
        let root = temp_root("resize");
        let album = root.join("Album");
        fs::create_dir_all(&album).unwrap();
        let cover_path = album.join("cover.png");
        fs::write(&cover_path, make_png_bytes(1200, 900)).unwrap();

        let rep = Reporter::new(|_| {});
        let report = scan_library(&root, &DoctorConfig::default(), &rep).unwrap();
        let plan = plan_cover_resizes(&report, 800, true);
        assert_eq!(plan.items.len(), 1);
        assert_eq!(
            (plan.items[0].target_width, plan.items[0].target_height),
            (800, 600)
        );

        // Must refuse when confirm_apply is false
        let err = apply_cover_resizes(&root, &plan, &CoverResizeApplyOptions::default(), &rep);
        assert!(err.is_err());

        // Apply with explicit confirmation
        let out = apply_cover_resizes(
            &root,
            &plan,
            &CoverResizeApplyOptions {
                confirm_apply: true,
                create_backup: true,
                max_dim: 800,
            },
            &rep,
        )
        .unwrap();
        assert_eq!(out.resized, 1);
        assert_eq!(out.failed, 0);
        assert!(album.join("cover.png.orig").is_file());

        let hdr = inspect_image_header_file(&cover_path).unwrap().unwrap();
        assert_eq!((hdr.width, hdr.height), (800, 600));

        let orig_hdr = inspect_image_header_file(&album.join("cover.png.orig"))
            .unwrap()
            .unwrap();
        assert_eq!((orig_hdr.width, orig_hdr.height), (1200, 900));

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn malformed_tag_headers_do_not_panic() {
        let root = temp_root("malformed");
        // Truncated FLAC + bogus oversized Vorbis length
        let mut bad_flac = b"fLaC\x84\x00\x00\x20".to_vec();
        bad_flac.extend_from_slice(&[0xFF; 32]);
        fs::write(root.join("bad.flac"), bad_flac).unwrap();

        // ID3v2 with huge frame length past EOF
        let mut bad_mp3 = b"ID3\x04\x00\x00\x00\x00\x00\x20".to_vec();
        bad_mp3.extend_from_slice(b"TIT2\x7F\x7F\x7F\x7F\x00\x00");
        fs::write(root.join("bad.mp3"), bad_mp3).unwrap();

        let rep = Reporter::new(|_| {});
        let report = scan_library(&root, &DoctorConfig::default(), &rep).unwrap();
        assert_eq!(report.summary.audio_files_scanned, 2);

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn resize_rejects_path_traversal() {
        let root = temp_root("escape");
        let plan = CoverResizePlan {
            items: vec![CoverResizePlanItem {
                rel_path: "../cover.jpg".into(),
                backup_rel_path: "../cover.jpg.orig".into(),
                format: ImageKind::Jpeg,
                current_width: 1000,
                current_height: 1000,
                target_width: 800,
                target_height: 800,
                current_bytes: 100,
            }],
            max_dim: 800,
            create_backup: true,
            total_current_bytes: 100,
        };
        let rep = Reporter::new(|_| {});
        let out = apply_cover_resizes(
            &root,
            &plan,
            &CoverResizeApplyOptions {
                confirm_apply: true,
                create_backup: true,
                max_dim: 800,
            },
            &rep,
        )
        .unwrap();
        assert_eq!(out.resized, 0);
        assert_eq!(out.failed, 1);
        assert!(out.notes.iter().any(|n| n.contains("rejected")));

        let _ = fs::remove_dir_all(&root);
    }
}
