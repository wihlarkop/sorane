//! Music & lyrics library sync to the Disc SD card over SSH.

use std::collections::{BTreeMap, HashSet};
use std::fs::{self, File};
use std::path::{Component, Path, PathBuf};
use std::time::Duration;

use super::client::{PasswordSource, SshSession};
use super::{RemoteShell, host_label, parse_host, posix_shell_quote};
use crate::platform::power;
use crate::{Error, Reporter, Result};

pub const DEFAULT_REMOTE_MUSIC_DIR: &str = "/media/sd/Music";
const CMD_TIMEOUT: Duration = Duration::from_secs(20);

const AUDIO_EXTS: &[&str] = &[
    "flac", "mp3", "mp2", "wav", "ogg", "oga", "opus", "aif", "aiff", "aifc", "m4a", "m4b",
    "mp4", "aac", "ape", "wv", "wma", "mka", "tta", "caf", "w64", "dsf", "dff", "mpc", "alac",
];

const LYRICS_EXTS: &[&str] = &["lrc", "elrc", "txt"];
const SIDECAR_EXTS: &[&str] = &["cue", "jpg", "jpeg", "png", "webp"];

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SyncFileKind {
    Audio,
    Lyrics,
    Other,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SyncItem {
    pub local_path: PathBuf,
    pub rel_path: String,
    pub size: u64,
    pub kind: SyncFileKind,
}

#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct SyncPlan {
    pub items: Vec<SyncItem>,
    pub total_bytes: u64,
    pub audio_count: usize,
    pub lyrics_count: usize,
    pub other_count: usize,
}

impl SyncPlan {
    pub fn describe(&self) -> String {
        let mut parts = Vec::new();
        if self.audio_count > 0 {
            parts.push(format!("{} audio", self.audio_count));
        }
        if self.lyrics_count > 0 {
            parts.push(format!("{} lyrics", self.lyrics_count));
        }
        if self.other_count > 0 {
            parts.push(format!("{} other", self.other_count));
        }
        let breakdown = if parts.is_empty() {
            String::new()
        } else {
            format!(" ({})", parts.join(", "))
        };
        format!(
            "{} file{}{breakdown} · {}",
            self.items.len(),
            if self.items.len() == 1 { "" } else { "s" },
            format_bytes(self.total_bytes)
        )
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SyncSummary {
    pub files_uploaded: usize,
    pub bytes_uploaded: u64,
    pub target_dir: String,
    pub rescan_triggered: bool,
    pub rescan_note: String,
}

impl SyncSummary {
    pub fn describe(&self) -> String {
        let mut s = format!(
            "Synced {} file{} ({}) to {}",
            self.files_uploaded,
            if self.files_uploaded == 1 { "" } else { "s" },
            format_bytes(self.bytes_uploaded),
            self.target_dir
        );
        if !self.rescan_note.is_empty() {
            s.push_str("\n\n");
            s.push_str(&self.rescan_note);
        }
        s
    }
}

pub fn format_bytes(bytes: u64) -> String {
    const KIB: f64 = 1024.0;
    const MIB: f64 = 1024.0 * 1024.0;
    const GIB: f64 = 1024.0 * 1024.0 * 1024.0;
    let b = bytes as f64;
    if b >= GIB {
        format!("{:.2} GiB", b / GIB)
    } else if b >= MIB {
        format!("{:.1} MiB", b / MIB)
    } else if b >= KIB {
        format!("{:.1} KiB", b / KIB)
    } else {
        format!("{bytes} B")
    }
}

pub fn classify_media_file(path: &Path) -> Option<SyncFileKind> {
    let ext = path.extension()?.to_str()?.to_ascii_lowercase();
    if AUDIO_EXTS.contains(&ext.as_str()) {
        Some(SyncFileKind::Audio)
    } else if LYRICS_EXTS.contains(&ext.as_str()) {
        Some(SyncFileKind::Lyrics)
    } else if SIDECAR_EXTS.contains(&ext.as_str()) {
        Some(SyncFileKind::Other)
    } else {
        None
    }
}

/// Validates and normalizes the target SD card directory on the Disc.
/// Only paths inside `/media/sd` or `/mnt/sd` are permitted; traversal and system partitions are rejected.
pub fn validate_remote_music_dir(raw: &str) -> Result<String> {
    let s = raw.trim();
    if s.is_empty() {
        return Err(Error::Image("enter a destination folder on the Disc SD card".into()));
    }
    if s.bytes().any(|b| b == 0 || b < 0x20 || b == 0x7f) {
        return Err(Error::Image("destination path contains invalid control characters".into()));
    }
    if s.contains('\\') {
        return Err(Error::Image("destination path must use forward slashes (/)".into()));
    }
    if !s.starts_with('/') {
        return Err(Error::Image("destination path must be an absolute path under /media/sd or /mnt/sd".into()));
    }
    let trimmed = s.trim_end_matches('/');
    if trimmed.is_empty() {
        return Err(Error::Image("refusing to target root filesystem (/)".into()));
    }
    let segments: Vec<&str> = trimmed[1..].split('/').collect();
    if segments.iter().any(|seg| seg.is_empty() || *seg == "." || *seg == "..") {
        return Err(Error::Image(format!("invalid or unsafe destination path {s:?}")));
    }
    let allowed = matches!(segments.as_slice(), ["media", "sd", ..] | ["mnt", "sd", ..]);
    if !allowed {
        return Err(Error::Image(format!(
            "destination {s:?} is outside the Disc SD card (/media/sd or /mnt/sd); refusing to touch system partitions"
        )));
    }
    Ok(format!("/{}", segments.join("/")))
}

/// Sanitizes a relative local file/subfolder path to a safe POSIX relative path (never `..` or absolute).
pub fn sanitize_relative_path(rel: &Path) -> Result<String> {
    if rel.is_absolute() {
        return Err(Error::Image(format!("relative path must not be absolute: {}", rel.display())));
    }
    let mut parts = Vec::new();
    for comp in rel.components() {
        match comp {
            Component::Normal(os) => {
                let s = os
                    .to_str()
                    .ok_or_else(|| Error::Image("filename is not valid UTF-8".into()))?;
                if s.is_empty()
                    || s == "."
                    || s == ".."
                    || s.contains('/')
                    || s.contains('\\')
                    || s.bytes().any(|b| b == 0 || b < 0x20 || b == 0x7f)
                {
                    return Err(Error::Image(format!("unsafe path component {s:?}")));
                }
                parts.push(s.to_string());
            }
            Component::ParentDir | Component::CurDir | Component::RootDir | Component::Prefix(_) => {
                return Err(Error::Image(format!("refusing unsafe path traversal in {}", rel.display())));
            }
        }
    }
    if parts.is_empty() {
        return Err(Error::Image("empty relative path".into()));
    }
    Ok(parts.join("/"))
}

fn is_ignored_name(name: &str) -> bool {
    name.starts_with('.')
        || name.eq_ignore_ascii_case("Thumbs.db")
        || name.eq_ignore_ascii_case("desktop.ini")
}

/// Winit provides native paths. Reject ambiguous paths before scanning the selection.
pub fn normalize_dropped_sources(paths: Vec<PathBuf>) -> Result<Vec<PathBuf>> {
    let mut normalized = Vec::new();
    let mut seen = HashSet::new();
    for path in paths {
        if !path.is_absolute() || path.components().any(|part| matches!(part, Component::ParentDir)) {
            return Err(Error::Image(format!("refusing unsafe dropped path {}", path.display())));
        }
        #[cfg(windows)]
        if let Some(Component::Prefix(prefix)) = path.components().next()
            && matches!(prefix.kind(), std::path::Prefix::DeviceNS(_) | std::path::Prefix::Verbatim(_))
        {
            return Err(Error::Image(format!("refusing device path {}", path.display())));
        }
        #[cfg(windows)]
        if path.components().any(|part| {
            matches!(part, Component::Normal(name) if name.as_encoded_bytes().contains(&b':'))
        }) {
            return Err(Error::Image(format!("refusing alternate stream path {}", path.display())));
        }
        let path: PathBuf = path.components().collect();
        if seen.insert(path.clone()) {
            normalized.push(path);
        }
    }
    Ok(normalized)
}

fn walk_dir_collect(
    root: &Path,
    cur: &Path,
    out: &mut BTreeMap<String, SyncItem>,
) -> Result<()> {
    let mut entries: Vec<_> = fs::read_dir(cur)?.collect::<std::result::Result<Vec<_>, _>>()?;
    entries.sort_by_key(|e| e.file_name());
    for entry in entries {
        let path = entry.path();
        let name = entry.file_name();
        let Some(name_str) = name.to_str() else { continue };
        if is_ignored_name(name_str) {
            continue;
        }
        let meta = fs::symlink_metadata(&path)?;
        if meta.file_type().is_symlink() {
            continue;
        }
        if meta.is_dir() {
            walk_dir_collect(root, &path, out)?;
        } else if meta.is_file() {
            let Some(kind) = classify_media_file(&path) else {
                continue;
            };
            let rel = path
                .strip_prefix(root)
                .map_err(|e| Error::Image(format!("path prefix error: {e}")))?;
            let rel_posix = sanitize_relative_path(rel)?;
            out.insert(
                rel_posix.clone(),
                SyncItem {
                    local_path: path,
                    rel_path: rel_posix,
                    size: meta.len(),
                    kind,
                },
            );
        }
    }
    Ok(())
}

/// Scans selected local folders and/or audio/lyrics files into a validated `SyncPlan`.
pub fn build_sync_plan(sources: &[PathBuf]) -> Result<SyncPlan> {
    if sources.is_empty() {
        return Err(Error::Image("choose at least one audio/lyrics file or folder to sync".into()));
    }
    let mut items_map: BTreeMap<String, SyncItem> = BTreeMap::new();
    for src in sources {
        let meta = fs::symlink_metadata(src).map_err(|e| {
            Error::Image(format!("cannot read {}: {e}", src.display()))
        })?;
        if meta.file_type().is_symlink() {
            return Err(Error::Image(format!("refusing symbolic link {}", src.display())));
        }
        if meta.is_dir() {
            walk_dir_collect(src, src, &mut items_map)?;
        } else if meta.is_file() {
            let name = src
                .file_name()
                .ok_or_else(|| Error::Image(format!("invalid file path {}", src.display())))?;
            let kind = classify_media_file(src).ok_or_else(|| {
                Error::Image(format!(
                    "{} is not a supported audio or lyrics file",
                    src.display()
                ))
            })?;
            let rel_posix = sanitize_relative_path(Path::new(name))?;
            items_map.insert(
                rel_posix.clone(),
                SyncItem {
                    local_path: src.clone(),
                    rel_path: rel_posix,
                    size: meta.len(),
                    kind,
                },
            );
        } else {
            return Err(Error::Image(format!("unsupported source {}", src.display())));
        }
    }

    if items_map.is_empty() {
        return Err(Error::Image(
            "no supported audio or lyrics files were found in the selection".into(),
        ));
    }

    let mut plan = SyncPlan::default();
    for item in items_map.into_values() {
        plan.total_bytes = plan.total_bytes.saturating_add(item.size);
        match item.kind {
            SyncFileKind::Audio => plan.audio_count += 1,
            SyncFileKind::Lyrics => plan.lyrics_count += 1,
            SyncFileKind::Other => plan.other_count += 1,
        }
        plan.items.push(item);
    }
    Ok(plan)
}

fn mount_root_for_remote_dir(dir: &str) -> &str {
    if dir == "/mnt/sd" || dir.starts_with("/mnt/sd/") {
        "/mnt/sd"
    } else {
        "/media/sd"
    }
}

fn prepare_sd_writable(shell: &mut dyn RemoteShell, mount_root: &str, rep: &Reporter) -> Result<Option<String>> {
    let q_mount = posix_shell_quote(mount_root)?;
    let probe = format!(
        "M={q_mount}; if [ -e /proc/mounts ]; then MP=$(readlink -f \"$M\" 2>/dev/null || printf '%s' \"$M\"); LINE=$(awk -v m=\"$MP\" '$2 == m {{ print $4; exit }}' /proc/mounts); if [ -z \"$LINE\" ]; then printf '__NOT_MOUNTED__:%s\\n' \"$MP\"; else case \",$LINE,\" in *,ro,*) printf '__RO__:%s\\n' \"$MP\" ;; *) printf '__RW__:%s\\n' \"$MP\" ;; esac; fi; else printf '__NO_PROC__\\n'; fi"
    );
    let out = shell.ok(&probe, CMD_TIMEOUT)?;
    let line = out.lines().next().unwrap_or("").trim();
    if let Some(mp) = line.strip_prefix("__NOT_MOUNTED__:") {
        return Err(Error::Device {
            msg: format!(
                "SD card is not mounted at {mp} on the Disc. Insert the SD card and make sure the Disc is not in USB Storage mode."
            ),
            written: false,
        });
    }
    if let Some(mp) = line.strip_prefix("__RO__:") {
        rep.log(format!("remounting {mp} read-write for sync"));
        let q_mp = posix_shell_quote(mp)?;
        shell.ok(&format!("mount -o remount,rw {q_mp}"), CMD_TIMEOUT)?;
        return Ok(Some(mp.to_string()));
    }
    Ok(None)
}

fn restore_sd_readonly(shell: &mut dyn RemoteShell, remount_ro: Option<&str>, rep: &Reporter) {
    let _ = shell.run("sync", CMD_TIMEOUT);
    if let Some(mp) = remount_ro
        && let Ok(q_mp) = posix_shell_quote(mp)
    {
        match shell.run(&format!("mount -o remount,ro {q_mp}"), CMD_TIMEOUT) {
            Ok((_, 0)) => rep.log(format!("restored {mp} read-only")),
            Ok((out, rc)) => rep.log(format!("warning: could not restore {mp} read-only ({rc}): {out}")),
            Err(e) => rep.log(format!("warning: could not restore {mp} read-only: {e}")),
        }
    }
}

fn trigger_rescan(shell: &mut dyn RemoteShell, rep: &Reporter) -> (bool, String) {
    let cmd = "if [ -S /run/mpd.sock ] && command -v mpc >/dev/null 2>&1; then mpc -q -h /run/mpd.sock update; elif command -v mpc >/dev/null 2>&1; then mpc -q update; else echo __NO_RESCAN__; exit 127; fi";
    match shell.run(cmd, CMD_TIMEOUT) {
        Ok((out, 0)) if !out.contains("__NO_RESCAN__") => {
            rep.log("triggered MPD library rescan");
            (true, "Triggered MPD library rescan on the Disc.".into())
        }
        Ok((out, rc)) => {
            let note = if out.contains("__NO_RESCAN__") || rc == 127 {
                "Library rescan command (mpc) is not available; rescan on the player if new tracks do not appear."
            } else {
                "Could not trigger MPD library rescan (player may be idle/offline); rescan on the player if new tracks do not appear."
            };
            rep.log(note);
            (false, note.into())
        }
        Err(e) => {
            let note = format!("Library rescan skipped ({e}); rescan on the player if new tracks do not appear.");
            rep.log(&note);
            (false, note)
        }
    }
}

/// Syncs `plan` to `remote_dir` using an already connected `RemoteShell`.
pub fn sync_with_shell(
    shell: &mut dyn RemoteShell,
    plan: &SyncPlan,
    remote_dir: &str,
    rep: &Reporter,
) -> Result<SyncSummary> {
    let target_dir = validate_remote_music_dir(remote_dir)?;
    if plan.items.is_empty() {
        return Err(Error::Image("no files selected to sync".into()));
    }

    rep.check()?;
    rep.stage("Checking SD card on the Disc");
    let mount_root = mount_root_for_remote_dir(&target_dir);
    let remount_ro = prepare_sd_writable(shell, mount_root, rep)?;

    let upload_res = (|| -> Result<u64> {
        let q_target = posix_shell_quote(&target_dir)?;
        shell.ok(&format!("mkdir -p {q_target}"), CMD_TIMEOUT)?;

        let total_files = plan.items.len();
        let total_bytes = plan.total_bytes.max(1);
        let mut completed_bytes = 0u64;

        rep.stage("Uploading music & lyrics over Wi-Fi");
        for (idx, item) in plan.items.iter().enumerate() {
            rep.check()?;
            let remote_path = format!("{target_dir}/{}", item.rel_path);
            let remote_tmp = format!("{remote_path}.discfw.tmp");
            if let Some((parent, _)) = remote_path.rsplit_once('/') {
                let q_parent = posix_shell_quote(parent)?;
                shell.ok(&format!("mkdir -p {q_parent}"), CMD_TIMEOUT)?;
            }
            rep.log(format!(
                "[{}/{}] {} ({})",
                idx + 1,
                total_files,
                item.rel_path,
                format_bytes(item.size)
            ));

            let mut file = File::open(&item.local_path)?;
            let mut progress_cb = |file_sent: u64| -> Result<()> {
                rep.check()?;
                let overall = completed_bytes.saturating_add(file_sent).min(total_bytes);
                rep.progress(overall, total_bytes);
                Ok(())
            };
            if let Err(e) = shell.stream_upload(&mut file, &remote_tmp, item.size, &mut progress_cb) {
                if let Ok(q_tmp) = posix_shell_quote(&remote_tmp) {
                    let _ = shell.run(&format!("rm -f {q_tmp}"), CMD_TIMEOUT);
                }
                return Err(e);
            }

            let q_tmp = posix_shell_quote(&remote_tmp)?;
            let size_out = match shell.ok(&format!("wc -c < {q_tmp}"), CMD_TIMEOUT) {
                Ok(s) => s,
                Err(e) => {
                    let _ = shell.run(&format!("rm -f {q_tmp}"), CMD_TIMEOUT);
                    return Err(e);
                }
            };
            let remote_size: u64 = size_out
                .split_whitespace()
                .next()
                .and_then(|n| n.parse().ok())
                .ok_or_else(|| Error::Net(format!("unexpected size check output for {}: {size_out:?}", item.rel_path)))?;
            if remote_size != item.size {
                let _ = shell.run(&format!("rm -f {q_tmp}"), CMD_TIMEOUT);
                return Err(Error::Net(format!(
                    "size mismatch on Disc for {}: expected {} bytes, got {} bytes",
                    item.rel_path, item.size, remote_size
                )));
            }

            let q_dst = posix_shell_quote(&remote_path)?;
            shell.ok(&format!("mv -f {q_tmp} {q_dst}"), CMD_TIMEOUT)?;
            completed_bytes = completed_bytes.saturating_add(item.size);
            rep.progress(completed_bytes.min(total_bytes), total_bytes);
        }
        Ok(completed_bytes)
    })();

    restore_sd_readonly(shell, remount_ro.as_deref(), rep);
    let bytes_uploaded = upload_res?;

    rep.stage("Updating Disc music library");
    let (rescan_triggered, rescan_note) = trigger_rescan(shell, rep);

    Ok(SyncSummary {
        files_uploaded: plan.items.len(),
        bytes_uploaded,
        target_dir,
        rescan_triggered,
        rescan_note,
    })
}

/// Connects to the Disc over SSH and syncs `sources` to `remote_dir`.
pub fn sync_over_ssh(
    sources: &[PathBuf],
    remote_dir: &str,
    host_input: &str,
    password: PasswordSource<'_>,
    rep: &Reporter,
) -> Result<SyncSummary> {
    let target_dir = validate_remote_music_dir(remote_dir)?;
    rep.stage("Scanning selected files");
    let plan = build_sync_plan(sources)?;
    rep.log(format!("selected {}", plan.describe()));

    let (host, port) = parse_host(host_input)?;
    let label = host_label(&host, port);
    let _awake = power::keep_awake();

    rep.stage("Connecting to the Disc over Wi-Fi");
    rep.log(format!("ssh root@{label}"));
    let mut ssh = SshSession::connect(&host, port, password, rep)?;
    sync_with_shell(&mut ssh, &plan, &target_dir, rep)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Read;
    use std::sync::{Arc, Mutex};

    struct MockSdShell {
        root: PathBuf,
        mounted: bool,
        read_only: bool,
        remount_calls: Vec<String>,
        commands: Vec<String>,
        has_mpc: bool,
        corrupt_size: bool,
    }

    impl MockSdShell {
        fn new(root: PathBuf) -> Self {
            Self {
                root,
                mounted: true,
                read_only: true,
                remount_calls: Vec::new(),
                commands: Vec::new(),
                has_mpc: true,
                corrupt_size: false,
            }
        }

        fn map_remote(&self, remote: &str) -> PathBuf {
            let trimmed = remote.trim_start_matches('/');
            self.root.join(trimmed)
        }
    }

    fn unquote_first_arg(cmd: &str, prefix: &str) -> Option<String> {
        let rest = cmd.strip_prefix(prefix)?.trim();
        parse_posix_quoted_tokens(rest).into_iter().next()
    }

    fn parse_posix_quoted_tokens(s: &str) -> Vec<String> {
        let mut tokens = Vec::new();
        let mut chars = s.chars().peekable();
        while let Some(&c) = chars.peek() {
            if c.is_whitespace() {
                chars.next();
                continue;
            }
            if c == '\'' {
                chars.next();
                let mut cur = String::new();
                while let Some(ch) = chars.next() {
                    if ch == '\'' {
                        // handle '\'' idiom
                        if chars.peek() == Some(&'\\') {
                            let mut clone = chars.clone();
                            clone.next();
                            if clone.peek() == Some(&'\'') && {
                                clone.next();
                                clone.peek() == Some(&'\'')
                            } {
                                chars.next();
                                chars.next();
                                chars.next();
                                cur.push('\'');
                                continue;
                            }
                        }
                        break;
                    }
                    cur.push(ch);
                }
                tokens.push(cur);
            } else {
                let mut cur = String::new();
                while let Some(&ch) = chars.peek() {
                    if ch.is_whitespace() {
                        break;
                    }
                    cur.push(ch);
                    chars.next();
                }
                tokens.push(cur);
            }
        }
        tokens
    }

    impl RemoteShell for MockSdShell {
        fn run(&mut self, cmd: &str, _timeout: Duration) -> Result<(String, i32)> {
            self.commands.push(cmd.to_string());
            if cmd.starts_with("M=") && cmd.contains("/proc/mounts") {
                if !self.mounted {
                    return Ok(("__NOT_MOUNTED__:/media/sd".into(), 0));
                }
                if self.read_only {
                    return Ok(("__RO__:/media/sd".into(), 0));
                }
                return Ok(("__RW__:/media/sd".into(), 0));
            }
            if let Some(arg) = unquote_first_arg(cmd, "mount -o remount,rw ") {
                self.read_only = false;
                self.remount_calls.push(format!("rw:{arg}"));
                return Ok((String::new(), 0));
            }
            if let Some(arg) = unquote_first_arg(cmd, "mount -o remount,ro ") {
                self.read_only = true;
                self.remount_calls.push(format!("ro:{arg}"));
                return Ok((String::new(), 0));
            }
            if cmd == "sync" {
                return Ok((String::new(), 0));
            }
            if let Some(arg) = unquote_first_arg(cmd, "mkdir -p ") {
                if self.read_only {
                    return Ok(("Read-only file system".into(), 1));
                }
                fs::create_dir_all(self.map_remote(&arg))?;
                return Ok((String::new(), 0));
            }
            if let Some(arg) = unquote_first_arg(cmd, "wc -c < ") {
                let p = self.map_remote(&arg);
                let len = fs::metadata(p)?.len();
                let reported = if self.corrupt_size { len.saturating_sub(1) } else { len };
                return Ok((format!("{reported}"), 0));
            }
            if let Some(rest) = cmd.strip_prefix("mv -f ") {
                let toks = parse_posix_quoted_tokens(rest);
                let src = self.map_remote(&toks[0]);
                let dst = self.map_remote(&toks[1]);
                if let Some(parent) = dst.parent() {
                    fs::create_dir_all(parent)?;
                }
                fs::rename(src, dst)?;
                return Ok((String::new(), 0));
            }
            if let Some(arg) = unquote_first_arg(cmd, "rm -f ") {
                let _ = fs::remove_file(self.map_remote(&arg));
                return Ok((String::new(), 0));
            }
            if cmd.contains("mpc") {
                if self.has_mpc {
                    return Ok((String::new(), 0));
                }
                return Ok(("__NO_RESCAN__".into(), 127));
            }
            Ok((String::new(), 0))
        }

        fn stream_upload(
            &mut self,
            reader: &mut dyn Read,
            remote_path: &str,
            _size: u64,
            on_progress: &mut dyn FnMut(u64) -> Result<()>,
        ) -> Result<()> {
            if self.read_only {
                return Err(Error::Net("Read-only file system".into()));
            }
            let p = self.map_remote(remote_path);
            if let Some(parent) = p.parent() {
                fs::create_dir_all(parent)?;
            }
            let mut data = Vec::new();
            reader.read_to_end(&mut data)?;
            on_progress(data.len() as u64)?;
            fs::write(p, &data)?;
            Ok(())
        }

        fn download_bytes(&mut self, remote_path: &str, _timeout: Duration) -> Result<Vec<u8>> {
            Ok(fs::read(self.map_remote(remote_path))?)
        }
    }

    fn temp_dir(tag: &str) -> PathBuf {
        let dir = std::env::temp_dir().join(format!("discfw-sync-{tag}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    #[test]
    fn dropped_folder_and_audio_files_use_the_normal_sync_plan() {
        let root = temp_dir("drop-sources");
        let folder = root.join("Music Collection");
        fs::create_dir_all(folder.join("Album")).unwrap();
        fs::write(folder.join("Album/Song.FLAC"), b"audio").unwrap();
        fs::write(folder.join("Album/Song.lrc"), b"lyrics").unwrap();
        let single = root.join("Single.mp3");
        fs::write(&single, b"audio").unwrap();
        let sources = normalize_dropped_sources(vec![
            root.join("./Music Collection"),
            single.clone(),
            folder.clone(),
        ]).unwrap();
        assert_eq!(sources, [folder, single]);
        let plan = build_sync_plan(&sources).unwrap();
        let paths: Vec<_> = plan.items.iter().map(|item| item.rel_path.as_str()).collect();
        assert_eq!(paths, ["Album/Song.FLAC", "Album/Song.lrc", "Single.mp3"]);
        fs::remove_dir_all(&root).unwrap();
    }

    #[test]
    fn dropped_paths_reject_traversal_relative_paths_and_unsupported_files() {
        let root = temp_dir("drop-unsafe");
        assert!(normalize_dropped_sources(vec![root.join("dir/../Song.mp3")]).is_err());
        assert!(normalize_dropped_sources(vec![PathBuf::from("Song.mp3")]).is_err());
        #[cfg(windows)]
        assert!(normalize_dropped_sources(vec![root.join("file.txt:stream.mp3")]).is_err());
        let unsupported = root.join("invalid.exe");
        fs::write(&unsupported, b"not supported").unwrap();
        let sources = normalize_dropped_sources(vec![unsupported]).unwrap();
        assert!(build_sync_plan(&sources).is_err());
        fs::remove_dir_all(&root).unwrap();
    }

    #[test]
    fn validates_remote_music_dir_and_rejects_traversal_and_system_paths() {
        assert_eq!(validate_remote_music_dir("/media/sd/Music/").unwrap(), "/media/sd/Music");
        assert_eq!(validate_remote_music_dir("/mnt/sd/Music").unwrap(), "/mnt/sd/Music");
        assert_eq!(validate_remote_music_dir("/media/sd").unwrap(), "/media/sd");

        for bad in [
            "",
            "Music",
            "/",
            "/etc",
            "/usr/data/discfw",
            "/media/sd/../etc",
            "/mnt/sd/./Music",
            "/media/other/Music",
            "/media/sd/Music\nrm -rf /",
            "/media/sd\\Music",
            "/media//sd/Music",
        ] {
            assert!(validate_remote_music_dir(bad).is_err(), "should reject {bad:?}");
        }
    }

    #[test]
    fn sanitizes_relative_paths_including_unicode_and_rejects_escapes() {
        assert_eq!(
            sanitize_relative_path(Path::new("久石譲/01 - Summer.flac")).unwrap(),
            "久石譲/01 - Summer.flac"
        );
        assert!(sanitize_relative_path(Path::new("../escape.flac")).is_err());
        assert!(sanitize_relative_path(Path::new("Artist/../../etc/passwd")).is_err());
        assert!(sanitize_relative_path(Path::new("/abs/song.flac")).is_err());
        assert!(sanitize_relative_path(Path::new("./song.flac")).is_err());
    }

    #[test]
    fn collects_folder_preserving_subfolders_and_filtering_junk() {
        let dir = temp_dir("collect");
        let src = dir.join("Library");
        fs::create_dir_all(src.join("Artist/Album")).unwrap();
        fs::create_dir_all(src.join(".hidden")).unwrap();
        fs::write(src.join("Artist/Album/01 - Track's.flac"), b"flac-data").unwrap();
        fs::write(src.join("Artist/Album/01 - Track's.lrc"), b"[00:01.00]hi").unwrap();
        fs::write(src.join("Artist/Album/Thumbs.db"), b"junk").unwrap();
        fs::write(src.join(".hidden/secret.mp3"), b"skip").unwrap();
        fs::write(src.join("notes.exe"), b"skip").unwrap();

        let plan = build_sync_plan(std::slice::from_ref(&src)).unwrap();
        assert_eq!(plan.items.len(), 2);
        assert_eq!(plan.audio_count, 1);
        assert_eq!(plan.lyrics_count, 1);
        assert_eq!(plan.items[0].rel_path, "Artist/Album/01 - Track's.flac");
        assert_eq!(plan.items[1].rel_path, "Artist/Album/01 - Track's.lrc");

        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn syncs_files_verifies_sizes_restores_ro_and_triggers_rescan() {
        let dir = temp_dir("mock-sync");
        let src = dir.join("src");
        let remote = dir.join("remote");
        fs::create_dir_all(src.join("Joe Hisaishi/Summer")).unwrap();
        fs::write(src.join("Joe Hisaishi/Summer/01 'Theme'.flac"), b"0123456789abcdef").unwrap();
        fs::write(src.join("Joe Hisaishi/Summer/01 'Theme'.lrc"), b"[00:00.00]la").unwrap();

        let plan = build_sync_plan(std::slice::from_ref(&src)).unwrap();
        let mut shell = MockSdShell::new(remote.clone());
        let events = Arc::new(Mutex::new(Vec::new()));
        let ev_sink = events.clone();
        let rep = Reporter::new(move |e| ev_sink.lock().unwrap().push(e));

        let summary = sync_with_shell(&mut shell, &plan, "/media/sd/Music", &rep).unwrap();
        assert_eq!(summary.files_uploaded, 2);
        assert_eq!(summary.bytes_uploaded, 28);
        assert!(summary.rescan_triggered);
        assert!(shell.read_only, "SD card must be restored to read-only");
        assert_eq!(shell.remount_calls, vec!["rw:/media/sd", "ro:/media/sd"]);
        assert_eq!(
            fs::read(remote.join("media/sd/Music/Joe Hisaishi/Summer/01 'Theme'.flac")).unwrap(),
            b"0123456789abcdef"
        );
        assert_eq!(
            fs::read(remote.join("media/sd/Music/Joe Hisaishi/Summer/01 'Theme'.lrc")).unwrap(),
            b"[00:00.00]la"
        );

        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn sync_handles_missing_mpc_gracefully_and_aborts_on_size_mismatch_or_unmounted() {
        let dir = temp_dir("edge-sync");
        let src = dir.join("track.mp3");
        fs::write(&src, b"mp3bytes").unwrap();
        let plan = build_sync_plan(std::slice::from_ref(&src)).unwrap();
        let rep = Reporter::new(|_| {});

        // 1. Missing mpc -> still succeeds with rescan_triggered = false
        let remote1 = dir.join("r1");
        let mut shell1 = MockSdShell::new(remote1.clone());
        shell1.has_mpc = false;
        let summary = sync_with_shell(&mut shell1, &plan, "/media/sd/Music", &rep).unwrap();
        assert!(!summary.rescan_triggered);
        assert!(summary.rescan_note.contains("mpc"));
        assert!(shell1.read_only);

        // 2. Size mismatch -> fails, deletes tmp, restores RO
        let remote2 = dir.join("r2");
        let mut shell2 = MockSdShell::new(remote2.clone());
        shell2.corrupt_size = true;
        assert!(sync_with_shell(&mut shell2, &plan, "/media/sd/Music", &rep).is_err());
        assert!(shell2.read_only);
        assert!(!remote2.join("media/sd/Music/track.mp3").exists());
        assert!(!remote2.join("media/sd/Music/track.mp3.discfw.tmp").exists());

        // 3. Unmounted SD -> refuses without writing
        let remote3 = dir.join("r3");
        let mut shell3 = MockSdShell::new(remote3);
        shell3.mounted = false;
        let err = sync_with_shell(&mut shell3, &plan, "/media/sd/Music", &rep).unwrap_err();
        assert!(err.to_string().contains("not mounted"));

        let _ = fs::remove_dir_all(&dir);
    }
}
