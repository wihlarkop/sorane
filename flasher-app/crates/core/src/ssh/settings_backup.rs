//! Backup and restore `/usr/data/discfw/` settings, EQ presets, and playlists over SSH.
//! Explicitly excludes SSH keys, Wi-Fi PSKs, Bluetooth keys, passwords, and system/boot artifacts.

use std::collections::BTreeSet;
use std::fs::{self, OpenOptions};
use std::io::Write;
use std::path::{Component, Path};
use std::time::Duration;

use serde_json::{Value, json};
use sha2::{Digest, Sha256};

use super::client::{PasswordSource, SshSession};
use super::sync::format_bytes;
use super::{RemoteShell, host_label, parse_host, posix_shell_quote};
use crate::image::hex;
use crate::platform::power;
use crate::{Error, Reporter, Result, utc_now_iso8601};

pub const REMOTE_DATA_DIR: &str = "/usr/data/discfw";
pub const MANIFEST_FILE: &str = "manifest.json";
pub const FILES_DIR: &str = "files";
const MANIFEST_VERSION: u32 = 1;
const CMD_TIMEOUT: Duration = Duration::from_secs(20);

const EXACT_ALLOWED_FILES: &[&str] = &[
    "settings",
    "sorane.state",
    "ui.state",
    "state",
    "TZ",
    "hostname",
    "mode.default",
];

const EXCLUDED_SUMMARY: &[&str] = &[
    "ssh/",
    "wifi/",
    "bluetooth/",
    "bluealsa/",
    "boot/",
    "mpd/database",
    "net.ssh_password",
    "net.mpd_password",
];

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SettingsBackupFile {
    pub path: String,
    pub size: u64,
    pub sha256: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SettingsBackupManifest {
    pub version: u32,
    pub created_at: String,
    pub device_host: String,
    pub device_label: Option<String>,
    pub remote_root: String,
    pub excluded: Vec<String>,
    pub files: Vec<SettingsBackupFile>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SettingsRestoreSummary {
    pub files_restored: usize,
    pub bytes_restored: u64,
    pub host: String,
}

impl SettingsRestoreSummary {
    pub fn describe(&self) -> String {
        format!(
            "Restored {} setting/preset/playlist file{} ({}) to {} on {}. Restart the Disc if UI or system settings do not reload immediately.",
            self.files_restored,
            if self.files_restored == 1 { "" } else { "s" },
            format_bytes(self.bytes_restored),
            REMOTE_DATA_DIR,
            self.host
        )
    }
}

impl SettingsBackupManifest {
    pub fn total_bytes(&self) -> u64 {
        self.files.iter().map(|f| f.size).sum()
    }

    pub fn eq_count(&self) -> usize {
        self.files.iter().filter(|f| f.path.starts_with("eq/")).count()
    }

    pub fn playlist_count(&self) -> usize {
        self.files
            .iter()
            .filter(|f| f.path.starts_with("mpd/playlists/"))
            .count()
    }

    pub fn describe(&self) -> String {
        let has_settings = self.files.iter().any(|f| f.path == "settings");
        let eq = self.eq_count();
        let pl = self.playlist_count();
        let mut parts = Vec::new();
        if has_settings {
            parts.push("settings".to_string());
        }
        if eq > 0 {
            parts.push(format!("{eq} EQ preset{}", if eq == 1 { "" } else { "s" }));
        }
        if pl > 0 {
            parts.push(format!("{pl} playlist{}", if pl == 1 { "" } else { "s" }));
        }
        let detail = if parts.is_empty() {
            String::new()
        } else {
            format!(" ({})", parts.join(", "))
        };
        format!(
            "{} file{}{detail} · {}",
            self.files.len(),
            if self.files.len() == 1 { "" } else { "s" },
            format_bytes(self.total_bytes())
        )
    }

    pub fn to_json_pretty(&self) -> Result<String> {
        let files: Vec<Value> = self
            .files
            .iter()
            .map(|f| {
                json!({
                    "path": f.path,
                    "size": f.size,
                    "sha256": f.sha256,
                })
            })
            .collect();
        let v = json!({
            "version": self.version,
            "created_at": self.created_at,
            "device_host": self.device_host,
            "device_label": self.device_label,
            "remote_root": self.remote_root,
            "excluded": self.excluded,
            "files": files,
        });
        serde_json::to_string_pretty(&v)
            .map(|mut s| {
                s.push('\n');
                s
            })
            .map_err(|e| Error::Image(format!("serialize settings manifest: {e}")))
    }

    pub fn from_json_bytes(bytes: &[u8]) -> Result<Self> {
        let v: Value = serde_json::from_slice(bytes)
            .map_err(|e| Error::Image(format!("invalid settings {MANIFEST_FILE}: {e}")))?;
        let obj = v
            .as_object()
            .ok_or_else(|| Error::Image(format!("settings {MANIFEST_FILE} is not a JSON object")))?;
        let version = obj
            .get("version")
            .and_then(|x| x.as_u64())
            .and_then(|x| u32::try_from(x).ok())
            .ok_or_else(|| Error::Image("missing version in settings manifest".into()))?;
        if version != MANIFEST_VERSION {
            return Err(Error::Image(format!("unsupported settings manifest version {version}")));
        }
        let req_str = |k: &str| -> Result<String> {
            obj.get(k)
                .and_then(|x| x.as_str())
                .map(str::to_string)
                .ok_or_else(|| Error::Image(format!("settings {MANIFEST_FILE} missing {k}")))
        };
        let created_at = req_str("created_at")?;
        let device_host = req_str("device_host")?;
        let device_label = obj
            .get("device_label")
            .and_then(|x| x.as_str())
            .map(str::to_string)
            .filter(|s| !s.is_empty());
        let remote_root = req_str("remote_root")?;
        if remote_root != REMOTE_DATA_DIR {
            return Err(Error::Image(format!(
                "unsupported remote_root {remote_root:?} in settings manifest"
            )));
        }
        let excluded = obj
            .get("excluded")
            .and_then(|x| x.as_array())
            .map(|arr| {
                arr.iter()
                    .filter_map(|x| x.as_str().map(str::to_string))
                    .collect()
            })
            .unwrap_or_default();
        let files_arr = obj
            .get("files")
            .and_then(|x| x.as_array())
            .ok_or_else(|| Error::Image(format!("settings {MANIFEST_FILE} missing files array")))?;
        let mut files = Vec::with_capacity(files_arr.len());
        let mut seen = BTreeSet::new();
        for item in files_arr {
            let fobj = item
                .as_object()
                .ok_or_else(|| Error::Image("invalid file entry in settings manifest".into()))?;
            let raw_path = fobj
                .get("path")
                .and_then(|x| x.as_str())
                .ok_or_else(|| Error::Image("file entry missing path".into()))?;
            let path = validate_settings_rel_path(raw_path)?;
            if !seen.insert(path.clone()) {
                return Err(Error::Image(format!("duplicate path {path:?} in settings manifest")));
            }
            let size = fobj
                .get("size")
                .and_then(|x| x.as_u64())
                .ok_or_else(|| Error::Image(format!("file entry {path:?} missing size")))?;
            let sha256 = fobj
                .get("sha256")
                .and_then(|x| x.as_str())
                .ok_or_else(|| Error::Image(format!("file entry {path:?} missing sha256")))?;
            if sha256.len() != 64 || !sha256.bytes().all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b)) {
                return Err(Error::Image(format!("invalid sha256 for {path:?}")));
            }
            files.push(SettingsBackupFile {
                path,
                size,
                sha256: sha256.to_string(),
            });
        }
        if files.is_empty() {
            return Err(Error::Image("settings backup manifest contains no files".into()));
        }
        Ok(Self {
            version,
            created_at,
            device_host,
            device_label,
            remote_root,
            excluded,
            files,
        })
    }
}

fn contains_secret_token(lower: &str) -> bool {
    lower.contains("authorized_keys")
        || lower.contains("wpa_supplicant")
        || lower.contains("dropbear")
        || lower.contains("id_ed25519")
        || lower.contains("id_rsa")
        || lower.contains("private")
        || lower.contains("secret")
        || lower.contains("password")
        || lower.ends_with(".pem")
        || lower.ends_with(".key")
}

/// Validates a relative path inside `/usr/data/discfw/` against traversal and secret exclusions.
pub fn validate_settings_rel_path(rel: &str) -> Result<String> {
    let s = rel.trim();
    if s.is_empty() {
        return Err(Error::Image("empty settings path".into()));
    }
    if s.bytes().any(|b| b == 0 || b < 0x20 || b == 0x7f) {
        return Err(Error::Image("settings path contains control characters".into()));
    }
    if s.starts_with('/') || s.contains('\\') {
        return Err(Error::Image(format!("settings path must be relative POSIX: {s:?}")));
    }
    let mut parts = Vec::new();
    for seg in s.split('/') {
        if seg.is_empty() || seg == "." || seg == ".." || seg.starts_with('.') {
            return Err(Error::Image(format!("unsafe settings path {s:?}")));
        }
        parts.push(seg);
    }
    let normalized = parts.join("/");
    let lower = normalized.to_ascii_lowercase();
    if lower == "ssh"
        || lower.starts_with("ssh/")
        || lower == "wifi"
        || lower.starts_with("wifi/")
        || lower == "bluetooth"
        || lower.starts_with("bluetooth/")
        || lower == "bluealsa"
        || lower.starts_with("bluealsa/")
        || lower == "boot"
        || lower.starts_with("boot/")
        || contains_secret_token(&lower)
    {
        return Err(Error::Image(format!(
            "refusing sensitive or excluded path {normalized:?}"
        )));
    }
    if lower.ends_with(".new") || lower.ends_with(".tmp") || lower.ends_with(".bad") {
        return Err(Error::Image(format!("refusing transient file {normalized:?}")));
    }

    let allowed = EXACT_ALLOWED_FILES.contains(&normalized.as_str())
        || (parts.len() >= 2 && parts[0] == "eq")
        || (parts.len() >= 3 && parts[0] == "mpd" && parts[1] == "playlists");
    if !allowed {
        return Err(Error::Image(format!(
            "path {normalized:?} is outside backed-up settings, EQ presets, and playlists"
        )));
    }

    // Also verify Path component parsing agrees (defense in depth).
    for comp in Path::new(&normalized).components() {
        if !matches!(comp, Component::Normal(_)) {
            return Err(Error::Image(format!("unsafe path component in {normalized:?}")));
        }
    }
    Ok(normalized)
}

fn is_secret_setting_key(key: &str) -> bool {
    let k = key.trim().to_ascii_lowercase();
    k == "net.ssh_password"
        || k == "net.mpd_password"
        || k.contains("password")
        || k.contains("secret")
        || k.contains("token")
        || k.contains("private_key")
        || k.contains("psk")
}

/// Removes password and secret entries from `/usr/data/discfw/settings`.
pub fn sanitize_settings_contents(raw: &str) -> (String, usize) {
    let mut out = String::new();
    let mut redacted = 0usize;
    for line in raw.lines() {
        let trimmed = line.trim_end_matches('\r');
        if let Some((key, _)) = trimmed.split_once('=')
            && !trimmed.trim_start().starts_with('#')
            && is_secret_setting_key(key)
        {
            redacted += 1;
            continue;
        }
        out.push_str(trimmed);
        out.push('\n');
    }
    (out, redacted)
}

/// Preserves any secret lines (`net.ssh_password`, `net.mpd_password`, etc.) currently on the device
/// when writing sanitized settings back, without ever persisting those secrets locally.
pub fn merge_device_secrets(sanitized_settings: &str, existing_device_settings: &str) -> String {
    let mut out = sanitized_settings.to_string();
    if !out.is_empty() && !out.ends_with('\n') {
        out.push('\n');
    }
    for line in existing_device_settings.lines() {
        let trimmed = line.trim_end_matches('\r');
        if let Some((key, val)) = trimmed.split_once('=')
            && !trimmed.trim_start().starts_with('#')
            && is_secret_setting_key(key)
            && !val.is_empty()
        {
            out.push_str(trimmed);
            out.push('\n');
        }
    }
    out
}

fn write_atomic_private(path: &Path, bytes: &[u8]) -> Result<()> {
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)?;
    }
    let nanos = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_nanos())
        .unwrap_or(0);
    let tmp = path.with_extension(format!("tmp.{}.{nanos}", std::process::id()));
    {
        let mut opts = OpenOptions::new();
        opts.write(true).create_new(true);
        #[cfg(unix)]
        {
            use std::os::unix::fs::OpenOptionsExt;
            opts.mode(0o600);
        }
        let mut f = opts.open(&tmp)?;
        f.write_all(bytes)?;
        f.sync_all()?;
    }
    if let Err(e) = fs::rename(&tmp, path) {
        let _ = fs::remove_file(&tmp);
        return Err(e.into());
    }
    Ok(())
}

/// Archives `/usr/data/discfw/` settings, EQ presets, and playlists into `dir` using `shell`.
pub fn backup_settings_with_shell(
    shell: &mut dyn RemoteShell,
    dir: &Path,
    host_label: &str,
    device_label: Option<&str>,
    rep: &Reporter,
) -> Result<SettingsBackupManifest> {
    if dir.join(MANIFEST_FILE).exists() || dir.join(FILES_DIR).exists() {
        return Err(Error::Image(format!(
            "{} already contains a settings backup; choose an empty folder",
            dir.display()
        )));
    }
    fs::create_dir_all(dir)?;

    rep.check()?;
    rep.stage("Discovering settings, EQ presets, and playlists on Disc");
    let q_root = posix_shell_quote(REMOTE_DATA_DIR)?;
    let list_cmd = format!(
        "D={q_root}; [ -d \"$D\" ] || {{ echo __NO_DATA__; exit 2; }}; cd \"$D\" && {{ for f in settings sorane.state ui.state state TZ hostname mode.default; do [ -f \"$f\" ] && [ ! -L \"$f\" ] && printf '%s\\n' \"$f\"; done; for sub in eq mpd/playlists; do [ -d \"$sub\" ] && find \"$sub\" -type f | sort; done; }}"
    );
    let (list_out, rc) = shell.run(&list_cmd, CMD_TIMEOUT)?;
    if rc != 0 || list_out.contains("__NO_DATA__") {
        return Err(Error::Device {
            msg: format!("{REMOTE_DATA_DIR} does not exist on the Disc"),
            written: false,
        });
    }

    let mut rel_paths = Vec::new();
    let mut seen = BTreeSet::new();
    for line in list_out.lines() {
        let candidate = line.trim().trim_start_matches("./");
        if candidate.is_empty() {
            continue;
        }
        match validate_settings_rel_path(candidate) {
            Ok(valid) if seen.insert(valid.clone()) => rel_paths.push(valid),
            Ok(_) => {}
            Err(e) => rep.log(format!("skipped excluded/unsupported path {candidate}: {e}")),
        }
    }
    if rel_paths.is_empty() {
        return Err(Error::Device {
            msg: format!("no settings, EQ presets, or playlists found in {REMOTE_DATA_DIR}"),
            written: false,
        });
    }

    let files_root = dir.join(FILES_DIR);
    fs::create_dir_all(&files_root)?;

    let mut manifest_files = Vec::with_capacity(rel_paths.len());
    let total = rel_paths.len() as u64;
    rep.stage("Downloading settings & playlists");
    for (idx, rel) in rel_paths.iter().enumerate() {
        rep.check()?;
        let remote_path = format!("{REMOTE_DATA_DIR}/{rel}");
        rep.log(format!("[{}/{total}] {rel}", idx + 1));
        let mut bytes = shell.download_bytes(&remote_path, CMD_TIMEOUT)?;
        if rel == "settings" {
            let text = String::from_utf8_lossy(&bytes);
            let (clean, redacted) = sanitize_settings_contents(&text);
            if redacted > 0 {
                rep.log(format!(
                    "redacted {redacted} password/secret key(s) from settings backup"
                ));
            }
            bytes = clean.into_bytes();
        }
        let sha = hex(&Sha256::digest(&bytes));
        let size = bytes.len() as u64;
        let local_dest = files_root.join(rel);
        write_atomic_private(&local_dest, &bytes)?;
        manifest_files.push(SettingsBackupFile {
            path: rel.clone(),
            size,
            sha256: sha,
        });
        rep.progress((idx + 1) as u64, total);
    }

    let manifest = SettingsBackupManifest {
        version: MANIFEST_VERSION,
        created_at: utc_now_iso8601(),
        device_host: host_label.to_string(),
        device_label: device_label.map(str::to_string).filter(|s| !s.is_empty()),
        remote_root: REMOTE_DATA_DIR.to_string(),
        excluded: EXCLUDED_SUMMARY.iter().map(|s| (*s).to_string()).collect(),
        files: manifest_files,
    };
    let manifest_json = manifest.to_json_pretty()?;
    write_atomic_private(&dir.join(MANIFEST_FILE), manifest_json.as_bytes())?;
    rep.log(format!("saved {}", manifest.describe()));
    Ok(manifest)
}

/// Validates a local settings backup folder (`manifest.json` + all file sizes and SHA-256 hashes).
pub fn inspect_settings_backup(dir: &Path) -> Result<SettingsBackupManifest> {
    let manifest_path = dir.join(MANIFEST_FILE);
    let bytes = fs::read(&manifest_path)
        .map_err(|e| Error::Image(format!("{}: {e}", manifest_path.display())))?;
    let manifest = SettingsBackupManifest::from_json_bytes(&bytes)?;
    let files_root = dir.join(FILES_DIR);

    for entry in &manifest.files {
        let rel = validate_settings_rel_path(&entry.path)?;
        let local = files_root.join(&rel);
        let meta = fs::symlink_metadata(&local)
            .map_err(|e| Error::Image(format!("missing backup file {}: {e}", local.display())))?;
        if !meta.file_type().is_file() {
            return Err(Error::Image(format!(
                "refusing non-regular backup file (symlink or special file): {}",
                local.display()
            )));
        }
        let data = fs::read(&local)
            .map_err(|e| Error::Image(format!("missing backup file {}: {e}", local.display())))?;
        if data.len() as u64 != entry.size {
            return Err(Error::Image(format!(
                "{} is {} bytes, manifest expects {} bytes",
                local.display(),
                data.len(),
                entry.size
            )));
        }
        let got_sha = hex(&Sha256::digest(&data));
        if got_sha != entry.sha256 {
            return Err(Error::Image(format!(
                "{} sha256 mismatch (got {got_sha}, expected {})",
                local.display(),
                entry.sha256
            )));
        }
    }
    Ok(manifest)
}

/// Restores a verified settings backup folder to `/usr/data/discfw/` over `shell`.
pub fn restore_settings_with_shell(
    shell: &mut dyn RemoteShell,
    dir: &Path,
    host_label: &str,
    rep: &Reporter,
) -> Result<SettingsRestoreSummary> {
    let manifest = inspect_settings_backup(dir)?;
    let files_root = dir.join(FILES_DIR);
    let total = manifest.files.len() as u64;
    let mut restored_bytes = 0u64;

    rep.check()?;
    rep.stage("Preparing /usr/data/discfw on Disc");
    let q_root = posix_shell_quote(REMOTE_DATA_DIR)?;
    shell.ok(&format!("mkdir -p {q_root} {q_root}/eq {q_root}/mpd/playlists"), CMD_TIMEOUT)?;

    rep.stage("Restoring settings, EQ presets, and playlists");
    for (idx, entry) in manifest.files.iter().enumerate() {
        rep.check()?;
        let rel = validate_settings_rel_path(&entry.path)?;
        let local_path = files_root.join(&rel);
        let raw_bytes = fs::read(&local_path)?;

        let payload = if rel == "settings" {
            let (clean, _) = sanitize_settings_contents(&String::from_utf8_lossy(&raw_bytes));
            let remote_settings = format!("{REMOTE_DATA_DIR}/settings");
            let q_settings = posix_shell_quote(&remote_settings)?;
            let probe = shell.ok(
                &format!("if [ -f {q_settings} ]; then echo __EXISTS__; else echo __MISSING__; fi"),
                CMD_TIMEOUT,
            )?;
            let existing = if probe.contains("__EXISTS__") {
                let bytes = shell.download_bytes(&remote_settings, CMD_TIMEOUT)?;
                String::from_utf8_lossy(&bytes).into_owned()
            } else if probe.contains("__MISSING__") {
                String::new()
            } else {
                return Err(Error::Net(format!(
                    "unexpected response checking existing {remote_settings}: {probe:?}"
                )));
            };
            merge_device_secrets(&clean, &existing).into_bytes()
        } else {
            raw_bytes
        };

        let remote_dst = format!("{REMOTE_DATA_DIR}/{rel}");
        let remote_tmp = format!("{remote_dst}.discfw.tmp");
        if let Some((parent, _)) = remote_dst.rsplit_once('/') {
            let q_parent = posix_shell_quote(parent)?;
            shell.ok(&format!("mkdir -p {q_parent}"), CMD_TIMEOUT)?;
        }

        rep.log(format!("[{}/{total}] {rel} ({})", idx + 1, format_bytes(payload.len() as u64)));
        let mut cursor = std::io::Cursor::new(&payload);
        let mut noop_prog = |_| rep.check();
        if let Err(e) = shell.stream_upload(&mut cursor, &remote_tmp, payload.len() as u64, &mut noop_prog) {
            if let Ok(q_tmp) = posix_shell_quote(&remote_tmp) {
                let _ = shell.run(&format!("rm -f {q_tmp}"), CMD_TIMEOUT);
            }
            return Err(e);
        }

        let q_tmp = posix_shell_quote(&remote_tmp)?;
        let size_out = shell.ok(&format!("wc -c < {q_tmp}"), CMD_TIMEOUT)?;
        let remote_size: u64 = size_out
            .split_whitespace()
            .next()
            .and_then(|n| n.parse().ok())
            .ok_or_else(|| Error::Net(format!("unexpected size output for {rel}: {size_out:?}")))?;
        if remote_size != payload.len() as u64 {
            let _ = shell.run(&format!("rm -f {q_tmp}"), CMD_TIMEOUT);
            return Err(Error::Net(format!(
                "size mismatch restoring {rel}: expected {} bytes, got {remote_size} bytes",
                payload.len()
            )));
        }

        let q_dst = posix_shell_quote(&remote_dst)?;
        let chmod_part = if rel == "settings" {
            format!("chmod 600 {q_tmp} && ")
        } else {
            String::new()
        };
        shell.ok(&format!("{chmod_part}mv -f {q_tmp} {q_dst}"), CMD_TIMEOUT)?;
        restored_bytes = restored_bytes.saturating_add(payload.len() as u64);
        rep.progress((idx + 1) as u64, total);
    }

    let _ = shell.run("sync", CMD_TIMEOUT);
    Ok(SettingsRestoreSummary {
        files_restored: manifest.files.len(),
        bytes_restored: restored_bytes,
        host: host_label.to_string(),
    })
}

pub fn backup_settings_over_ssh(
    dir: &Path,
    host_input: &str,
    device_label: Option<&str>,
    password: PasswordSource<'_>,
    rep: &Reporter,
) -> Result<SettingsBackupManifest> {
    let (host, port) = parse_host(host_input)?;
    let label = host_label(&host, port);
    let _awake = power::keep_awake();

    rep.stage("Connecting to the Disc over Wi-Fi");
    rep.log(format!("ssh root@{label}"));
    let mut ssh = SshSession::connect(&host, port, password, rep)?;
    backup_settings_with_shell(&mut ssh, dir, &label, device_label, rep)
}

pub fn restore_settings_over_ssh(
    dir: &Path,
    host_input: &str,
    password: PasswordSource<'_>,
    rep: &Reporter,
) -> Result<SettingsRestoreSummary> {
    rep.stage("Verifying local settings backup");
    let _manifest = inspect_settings_backup(dir)?;

    let (host, port) = parse_host(host_input)?;
    let label = host_label(&host, port);
    let _awake = power::keep_awake();

    rep.stage("Connecting to the Disc over Wi-Fi");
    rep.log(format!("ssh root@{label}"));
    let mut ssh = SshSession::connect(&host, port, password, rep)?;
    restore_settings_with_shell(&mut ssh, dir, &label, rep)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Read;
    use std::path::PathBuf;

    struct MockDiscDataShell {
        remote_root: PathBuf,
    }

    impl MockDiscDataShell {
        fn map_remote(&self, remote: &str) -> PathBuf {
            let rel = remote
                .strip_prefix(REMOTE_DATA_DIR)
                .unwrap_or(remote)
                .trim_start_matches('/');
            self.remote_root.join(rel)
        }
    }

    fn parse_quoted_args(s: &str) -> Vec<String> {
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

    impl RemoteShell for MockDiscDataShell {
        fn run(&mut self, cmd: &str, _timeout: Duration) -> Result<(String, i32)> {
            if cmd.starts_with("D=") && cmd.contains("find") {
                if !self.remote_root.exists() {
                    return Ok(("__NO_DATA__".into(), 2));
                }
                let mut found = Vec::new();
                for name in EXACT_ALLOWED_FILES {
                    let p = self.remote_root.join(name);
                    if p.is_file() {
                        found.push((*name).to_string());
                    }
                }
                for sub in ["eq", "mpd/playlists"] {
                    let dir = self.remote_root.join(sub);
                    if dir.is_dir() {
                        let mut items: Vec<_> = fs::read_dir(&dir)?
                            .filter_map(|e| e.ok())
                            .filter(|e| e.path().is_file())
                            .map(|e| format!("{sub}/{}", e.file_name().to_string_lossy()))
                            .collect();
                        items.sort();
                        found.extend(items);
                    }
                }
                return Ok((found.join("\n"), 0));
            }
            if let Some(rest) = cmd.strip_prefix("if [ -f ") {
                let path = parse_quoted_args(rest).into_iter().next().unwrap_or_default();
                let tag = if self.map_remote(&path).is_file() { "__EXISTS__" } else { "__MISSING__" };
                return Ok((tag.into(), 0));
            }
            if let Some(rest) = cmd.strip_prefix("mkdir -p ") {
                for tok in parse_quoted_args(rest) {
                    fs::create_dir_all(self.map_remote(&tok))?;
                }
                return Ok((String::new(), 0));
            }
            if let Some(rest) = cmd.strip_prefix("wc -c < ") {
                let tok = parse_quoted_args(rest).into_iter().next().unwrap();
                let len = fs::metadata(self.map_remote(&tok))?.len();
                return Ok((format!("{len}"), 0));
            }
            if cmd.contains("mv -f ") {
                let mv_part = cmd.split("mv -f ").nth(1).unwrap();
                let toks = parse_quoted_args(mv_part);
                let src = self.map_remote(&toks[0]);
                let dst = self.map_remote(&toks[1]);
                if let Some(parent) = dst.parent() {
                    fs::create_dir_all(parent)?;
                }
                fs::rename(src, dst)?;
                return Ok((String::new(), 0));
            }
            if let Some(rest) = cmd.strip_prefix("rm -f ") {
                if let Some(tok) = parse_quoted_args(rest).into_iter().next() {
                    let _ = fs::remove_file(self.map_remote(&tok));
                }
                return Ok((String::new(), 0));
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
            let p = self.map_remote(remote_path);
            if let Some(parent) = p.parent() {
                fs::create_dir_all(parent)?;
            }
            let mut buf = Vec::new();
            reader.read_to_end(&mut buf)?;
            on_progress(buf.len() as u64)?;
            fs::write(p, &buf)?;
            Ok(())
        }

        fn download_bytes(&mut self, remote_path: &str, _timeout: Duration) -> Result<Vec<u8>> {
            Ok(fs::read(self.map_remote(remote_path))?)
        }
    }

    fn temp_dir(tag: &str) -> PathBuf {
        let dir = std::env::temp_dir().join(format!("discfw-setbak-{tag}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    #[test]
    fn rejects_sensitive_and_traversal_paths() {
        for ok in [
            "settings",
            "sorane.state",
            "ui.state",
            "state",
            "TZ",
            "hostname",
            "mode.default",
            "eq/Warm.txt",
            "mpd/playlists/Road Trip.m3u",
        ] {
            assert_eq!(validate_settings_rel_path(ok).unwrap(), ok);
        }

        for bad in [
            "",
            "/etc/passwd",
            "../etc/shadow",
            "eq/../ssh/id_ed25519",
            "ssh/root/authorized_keys",
            "ssh/dropbear_ed25519_host_key",
            "wifi/wpa_supplicant.conf",
            "bluetooth/linkkeys",
            "bluealsa/state",
            "boot/rootfs.sqfs",
            "mpd/database",
            "eq/secret_key.pem",
            "eq/.hidden.txt",
            "settings.new",
        ] {
            assert!(validate_settings_rel_path(bad).is_err(), "should reject {bad:?}");
        }
    }

    #[test]
    fn scrubs_passwords_from_settings_and_preserves_device_secrets_on_restore() {
        let raw = "ui.theme=opensky\nnet.ssh_password=hunter2\nnet.mpd_password=mpdsecret\naudio.filter=nos\n";
        let (clean, redacted) = sanitize_settings_contents(raw);
        assert_eq!(redacted, 2);
        assert!(!clean.contains("hunter2"));
        assert!(!clean.contains("mpdsecret"));
        assert!(!clean.contains("net.ssh_password"));
        assert!(!clean.contains("net.mpd_password"));
        assert!(clean.contains("ui.theme=opensky\n"));
        assert!(clean.contains("audio.filter=nos\n"));

        let merged = merge_device_secrets(&clean, "ui.theme=discfw-dark\nnet.ssh_password=devicepw\n");
        assert!(merged.contains("ui.theme=opensky\n"));
        assert!(merged.contains("net.ssh_password=devicepw\n"));
        assert!(!merged.contains("discfw-dark"));
    }

    #[test]
    fn backup_inspect_and_restore_roundtrip_excludes_secrets() {
        let dir = temp_dir("roundtrip");
        let remote = dir.join("remote");
        let backup_dir = dir.join("backup");

        fs::create_dir_all(remote.join("eq")).unwrap();
        fs::create_dir_all(remote.join("mpd/playlists")).unwrap();
        fs::create_dir_all(remote.join("ssh/root")).unwrap();
        fs::create_dir_all(remote.join("wifi")).unwrap();

        fs::write(
            remote.join("settings"),
            "ui.theme=opensky\nnet.ssh_password=supersecret\nnet.mpd_password=mpdpass\naudio.vol_step=2\n",
        )
        .unwrap();
        fs::write(remote.join("eq/Studio.txt"), "Preamp: -2.0 dB\n").unwrap();
        fs::write(remote.join("mpd/playlists/Chill.m3u"), "Music/Track1.flac\n").unwrap();
        fs::write(remote.join("sorane.state"), "fav\tMusic/Track1.flac\t0\n").unwrap();
        fs::write(remote.join("ssh/root/authorized_keys"), "ssh-ed25519 AAAA\n").unwrap();
        fs::write(remote.join("ssh/dropbear_ed25519_host_key"), b"PRIVATE").unwrap();
        fs::write(remote.join("wifi/wpa_supplicant.conf"), "psk=deadbeef\n").unwrap();

        let mut shell = MockDiscDataShell {
            remote_root: remote.clone(),
        };
        let rep = Reporter::new(|_| {});
        let manifest = backup_settings_with_shell(
            &mut shell,
            &backup_dir,
            "snowsky-disk-a4c2.local",
            Some("Snowsky Disc A4C2"),
            &rep,
        )
        .unwrap();

        assert_eq!(manifest.files.len(), 4);
        assert!(!backup_dir.join("files/ssh").exists());
        assert!(!backup_dir.join("files/wifi").exists());
        let saved_settings = fs::read_to_string(backup_dir.join("files/settings")).unwrap();
        assert!(!saved_settings.contains("supersecret"));
        assert!(!saved_settings.contains("mpdpass"));
        assert!(saved_settings.contains("ui.theme=opensky"));
        let manifest_text = fs::read_to_string(backup_dir.join(MANIFEST_FILE)).unwrap();
        assert!(!manifest_text.contains("supersecret"));

        // Inspect succeeds cleanly.
        let inspected = inspect_settings_backup(&backup_dir).unwrap();
        assert_eq!(inspected, manifest);

        // Mutate remote settings (with a new device SSH password) and delete EQ preset, then restore.
        fs::write(
            remote.join("settings"),
            "ui.theme=discfw-dark\nnet.ssh_password=keepme\n",
        )
        .unwrap();
        fs::remove_file(remote.join("eq/Studio.txt")).unwrap();

        let restored = restore_settings_with_shell(
            &mut shell,
            &backup_dir,
            "snowsky-disk-a4c2.local",
            &rep,
        )
        .unwrap();
        assert_eq!(restored.files_restored, 4);
        assert_eq!(
            fs::read_to_string(remote.join("eq/Studio.txt")).unwrap(),
            "Preamp: -2.0 dB\n"
        );
        let remote_settings = fs::read_to_string(remote.join("settings")).unwrap();
        assert!(remote_settings.contains("ui.theme=opensky"));
        assert!(remote_settings.contains("net.ssh_password=keepme"));

        // Tamper detection on inspect.
        fs::write(backup_dir.join("files/eq/Studio.txt"), "tampered").unwrap();
        assert!(inspect_settings_backup(&backup_dir).is_err());

        let _ = fs::remove_dir_all(&dir);
    }
}
