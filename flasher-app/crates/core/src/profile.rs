//! Persistent Disc companion profile and bounded operation history (no secrets).

use std::fs::{self, OpenOptions};
use std::io::Write;
use std::path::{Path, PathBuf};

use serde_json::{Value, json};

use crate::{Error, Result, cache, utc_now_iso8601};

pub const PROFILE_FILE: &str = "profile.json";
pub const MAX_HISTORY: usize = 10;
const PROFILE_VERSION: u64 = 1;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LastUpdate {
    pub descriptor: String,
    pub sha_prefix: String,
    pub timestamp: String,
    pub action: String,
    pub transport: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LastBackup {
    pub dir: String,
    pub descriptor: String,
    pub sha_prefix: String,
    pub timestamp: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LastSync {
    pub target_dir: String,
    pub descriptor: String,
    pub timestamp: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LastSettingsBackup {
    pub dir: String,
    pub descriptor: String,
    pub timestamp: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct HistoryEntry {
    pub timestamp: String,
    pub action: String,
    pub transport: String,
    pub image: String,
    pub sha_prefix: String,
    pub result: String,
    pub ok: bool,
}

#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct Profile {
    pub host: Option<String>,
    pub label: Option<String>,
    pub last_update: Option<LastUpdate>,
    pub last_backup: Option<LastBackup>,
    pub last_sync: Option<LastSync>,
    pub last_settings_backup: Option<LastSettingsBackup>,
    pub light_theme: bool,
    pub history: Vec<HistoryEntry>,
}

pub fn default_path() -> Result<PathBuf> {
    Ok(cache::data_dir()?.join(PROFILE_FILE))
}

pub fn sha_prefix(sha: &str) -> String {
    sha.trim().chars().take(12).collect()
}

pub fn short_result(text: &str) -> String {
    let first = text
        .lines()
        .map(str::trim)
        .find(|l| !l.is_empty())
        .unwrap_or("")
        .trim();
    const MAX: usize = 140;
    if first.chars().count() <= MAX {
        first.to_string()
    } else {
        let mut s: String = first.chars().take(MAX - 1).collect();
        s.push('…');
        s
    }
}

fn sanitize_opt_str(v: Option<&Value>) -> Option<String> {
    v.and_then(|x| x.as_str())
        .map(str::trim)
        .filter(|s| !s.is_empty() && !s.bytes().any(|b| b.is_ascii_control()))
        .map(str::to_string)
}

fn set_private_mode(path: &Path) {
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        let _ = fs::set_permissions(path, fs::Permissions::from_mode(0o600));
    }
    #[cfg(not(unix))]
    let _ = path;
}

impl Profile {
    pub fn is_empty(&self) -> bool {
        self.host.is_none()
            && self.label.is_none()
            && self.last_update.is_none()
            && self.last_backup.is_none()
            && self.last_sync.is_none()
            && self.last_settings_backup.is_none()
            && !self.light_theme
            && self.history.is_empty()
    }

    pub fn load_default() -> Self {
        let Ok(path) = default_path() else {
            return Self::default();
        };
        Self::load_from(&path).unwrap_or_default()
    }

    pub fn save_default(&self) -> Result<()> {
        let path = default_path()?;
        self.save_to(&path)
    }

    pub fn load_from(path: &Path) -> Result<Self> {
        if !path.exists() {
            return Ok(Self::default());
        }
        let bytes = fs::read(path)?;
        Self::from_json_bytes(&bytes)
    }

    pub fn save_to(&self, path: &Path) -> Result<()> {
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)?;
        }
        let json = self.to_json_pretty()?;
        let tmp = path.with_extension(format!("json.tmp.{}", std::process::id()));
        {
            let mut opts = OpenOptions::new();
            opts.write(true).create(true).truncate(true);
            #[cfg(unix)]
            {
                use std::os::unix::fs::OpenOptionsExt;
                opts.mode(0o600);
            }
            let mut f = opts.open(&tmp)?;
            f.write_all(json.as_bytes())?;
            f.sync_all()?;
        }
        if let Err(e) = fs::rename(&tmp, path) {
            let _ = fs::remove_file(&tmp);
            return Err(e.into());
        }
        set_private_mode(path);
        Ok(())
    }

    pub fn to_json_pretty(&self) -> Result<String> {
        let last_update = self.last_update.as_ref().map(|u| {
            json!({
                "descriptor": u.descriptor,
                "sha_prefix": u.sha_prefix,
                "timestamp": u.timestamp,
                "action": u.action,
                "transport": u.transport,
            })
        });
        let last_backup = self.last_backup.as_ref().map(|b| {
            json!({
                "dir": b.dir,
                "descriptor": b.descriptor,
                "sha_prefix": b.sha_prefix,
                "timestamp": b.timestamp,
            })
        });
        let last_sync = self.last_sync.as_ref().map(|s| {
            json!({
                "target_dir": s.target_dir,
                "descriptor": s.descriptor,
                "timestamp": s.timestamp,
            })
        });
        let last_settings_backup = self.last_settings_backup.as_ref().map(|b| {
            json!({
                "dir": b.dir,
                "descriptor": b.descriptor,
                "timestamp": b.timestamp,
            })
        });
        let history: Vec<Value> = self
            .history
            .iter()
            .take(MAX_HISTORY)
            .map(|h| {
                json!({
                    "timestamp": h.timestamp,
                    "action": h.action,
                    "transport": h.transport,
                    "image": h.image,
                    "sha_prefix": h.sha_prefix,
                    "result": h.result,
                    "ok": h.ok,
                })
            })
            .collect();
        let v = json!({
            "version": PROFILE_VERSION,
            "host": self.host,
            "label": self.label,
            "last_update": last_update,
            "last_backup": last_backup,
            "last_sync": last_sync,
            "last_settings_backup": last_settings_backup,
            "theme": if self.light_theme { "light" } else { "dark" },
            "history": history,
        });
        serde_json::to_string_pretty(&v)
            .map(|mut s| {
                s.push('\n');
                s
            })
            .map_err(|e| Error::Image(format!("serialize profile: {e}")))
    }

    pub fn from_json_bytes(bytes: &[u8]) -> Result<Self> {
        let v: Value = serde_json::from_slice(bytes)
            .map_err(|e| Error::Image(format!("invalid {PROFILE_FILE}: {e}")))?;
        let obj = v
            .as_object()
            .ok_or_else(|| Error::Image(format!("{PROFILE_FILE} is not a JSON object")))?;

        let host = sanitize_opt_str(obj.get("host"));
        let label = sanitize_opt_str(obj.get("label"));

        let last_update = obj
            .get("last_update")
            .and_then(|u| u.as_object())
            .and_then(|u| {
                Some(LastUpdate {
                    descriptor: sanitize_opt_str(u.get("descriptor"))?,
                    sha_prefix: sanitize_opt_str(u.get("sha_prefix")).unwrap_or_default(),
                    timestamp: sanitize_opt_str(u.get("timestamp"))?,
                    action: sanitize_opt_str(u.get("action")).unwrap_or_else(|| "Update".into()),
                    transport: sanitize_opt_str(u.get("transport")).unwrap_or_default(),
                })
            });

        let last_backup = obj
            .get("last_backup")
            .and_then(|b| b.as_object())
            .and_then(|b| {
                Some(LastBackup {
                    dir: sanitize_opt_str(b.get("dir"))?,
                    descriptor: sanitize_opt_str(b.get("descriptor")).unwrap_or_default(),
                    sha_prefix: sanitize_opt_str(b.get("sha_prefix")).unwrap_or_default(),
                    timestamp: sanitize_opt_str(b.get("timestamp"))?,
                })
            });

        let last_sync = obj
            .get("last_sync")
            .and_then(|s| s.as_object())
            .and_then(|s| {
                Some(LastSync {
                    target_dir: sanitize_opt_str(s.get("target_dir"))?,
                    descriptor: sanitize_opt_str(s.get("descriptor")).unwrap_or_default(),
                    timestamp: sanitize_opt_str(s.get("timestamp"))?,
                })
            });

        let last_settings_backup = obj
            .get("last_settings_backup")
            .and_then(|b| b.as_object())
            .and_then(|b| {
                Some(LastSettingsBackup {
                    dir: sanitize_opt_str(b.get("dir"))?,
                    descriptor: sanitize_opt_str(b.get("descriptor")).unwrap_or_default(),
                    timestamp: sanitize_opt_str(b.get("timestamp"))?,
                })
            });

        let light_theme = obj
            .get("theme")
            .and_then(|x| x.as_str())
            .is_some_and(|s| s.eq_ignore_ascii_case("light"));

        let mut history = Vec::new();
        if let Some(arr) = obj.get("history").and_then(|h| h.as_array()) {
            for item in arr.iter().take(MAX_HISTORY) {
                let Some(h) = item.as_object() else { continue };
                let Some(timestamp) = sanitize_opt_str(h.get("timestamp")) else { continue };
                let Some(action) = sanitize_opt_str(h.get("action")) else { continue };
                history.push(HistoryEntry {
                    timestamp,
                    action,
                    transport: sanitize_opt_str(h.get("transport")).unwrap_or_default(),
                    image: sanitize_opt_str(h.get("image")).unwrap_or_default(),
                    sha_prefix: sanitize_opt_str(h.get("sha_prefix")).unwrap_or_default(),
                    result: sanitize_opt_str(h.get("result")).unwrap_or_default(),
                    ok: h.get("ok").and_then(|x| x.as_bool()).unwrap_or(false),
                });
            }
        }

        Ok(Self {
            host,
            label,
            last_update,
            last_backup,
            last_sync,
            last_settings_backup,
            light_theme,
            history,
        })
    }

    pub fn set_wifi_host(&mut self, host: &str, label: Option<&str>) {
        let h = host.trim();
        if !h.is_empty() && !h.bytes().any(|b| b.is_ascii_control()) {
            self.host = Some(h.to_string());
        }
        if let Some(l) = label.map(str::trim).filter(|s| !s.is_empty()) {
            self.label = Some(l.to_string());
        } else if self.label.is_none()
            && let Some(derived) = h.strip_suffix(".local").filter(|s| !s.is_empty())
        {
            self.label = Some(derived.to_string());
        }
    }

    pub fn push_history(&mut self, entry: HistoryEntry) {
        self.history.insert(0, entry);
        self.history.truncate(MAX_HISTORY);
    }

    pub fn record_firmware_op(
        &mut self,
        action: &str,
        transport: &str,
        descriptor: &str,
        sha256: &str,
        result: &str,
        ok: bool,
        host: Option<&str>,
        label: Option<&str>,
    ) {
        self.record_firmware_op_at(
            action,
            transport,
            descriptor,
            sha256,
            result,
            ok,
            host,
            label,
            utc_now_iso8601(),
        );
    }

    #[allow(clippy::too_many_arguments)]
    pub fn record_firmware_op_at(
        &mut self,
        action: &str,
        transport: &str,
        descriptor: &str,
        sha256: &str,
        result: &str,
        ok: bool,
        host: Option<&str>,
        label: Option<&str>,
        timestamp: String,
    ) {
        let prefix = sha_prefix(sha256);
        if let Some(h) = host {
            self.set_wifi_host(h, label);
        }
        if ok {
            self.last_update = Some(LastUpdate {
                descriptor: descriptor.to_string(),
                sha_prefix: prefix.clone(),
                timestamp: timestamp.clone(),
                action: action.to_string(),
                transport: transport.to_string(),
            });
        }
        self.push_history(HistoryEntry {
            timestamp,
            action: action.to_string(),
            transport: transport.to_string(),
            image: descriptor.to_string(),
            sha_prefix: prefix,
            result: short_result(result),
            ok,
        });
    }

    pub fn record_backup(
        &mut self,
        dir: &Path,
        descriptor: &str,
        sha256: &str,
        result: &str,
        ok: bool,
    ) {
        self.record_backup_at(dir, descriptor, sha256, result, ok, utc_now_iso8601());
    }

    pub fn record_backup_at(
        &mut self,
        dir: &Path,
        descriptor: &str,
        sha256: &str,
        result: &str,
        ok: bool,
        timestamp: String,
    ) {
        let prefix = sha_prefix(sha256);
        let dir_str = dir.display().to_string();
        if ok {
            self.last_backup = Some(LastBackup {
                dir: dir_str.clone(),
                descriptor: descriptor.to_string(),
                sha_prefix: prefix.clone(),
                timestamp: timestamp.clone(),
            });
        }
        self.push_history(HistoryEntry {
            timestamp,
            action: "Backup".into(),
            transport: "Mask-ROM".into(),
            image: if descriptor.is_empty() { dir_str } else { descriptor.to_string() },
            sha_prefix: prefix,
            result: short_result(result),
            ok,
        });
    }

    pub fn record_sync(
        &mut self,
        target_dir: &str,
        descriptor: &str,
        result: &str,
        ok: bool,
        host: Option<&str>,
        label: Option<&str>,
    ) {
        self.record_sync_at(
            target_dir,
            descriptor,
            result,
            ok,
            host,
            label,
            utc_now_iso8601(),
        );
    }

    #[allow(clippy::too_many_arguments)]
    pub fn record_sync_at(
        &mut self,
        target_dir: &str,
        descriptor: &str,
        result: &str,
        ok: bool,
        host: Option<&str>,
        label: Option<&str>,
        timestamp: String,
    ) {
        if let Some(h) = host {
            self.set_wifi_host(h, label);
        }
        if ok {
            self.last_sync = Some(LastSync {
                target_dir: target_dir.to_string(),
                descriptor: descriptor.to_string(),
                timestamp: timestamp.clone(),
            });
        }
        self.push_history(HistoryEntry {
            timestamp,
            action: "Music sync".into(),
            transport: "Wi-Fi".into(),
            image: descriptor.to_string(),
            sha_prefix: String::new(),
            result: short_result(result),
            ok,
        });
    }

    pub fn record_settings_backup(
        &mut self,
        dir: &Path,
        descriptor: &str,
        result: &str,
        ok: bool,
        host: Option<&str>,
        label: Option<&str>,
    ) {
        self.record_settings_backup_at(
            dir,
            descriptor,
            result,
            ok,
            host,
            label,
            utc_now_iso8601(),
        );
    }

    #[allow(clippy::too_many_arguments)]
    pub fn record_settings_backup_at(
        &mut self,
        dir: &Path,
        descriptor: &str,
        result: &str,
        ok: bool,
        host: Option<&str>,
        label: Option<&str>,
        timestamp: String,
    ) {
        if let Some(h) = host {
            self.set_wifi_host(h, label);
        }
        let dir_str = dir.display().to_string();
        if ok {
            self.last_settings_backup = Some(LastSettingsBackup {
                dir: dir_str.clone(),
                descriptor: descriptor.to_string(),
                timestamp: timestamp.clone(),
            });
        }
        self.push_history(HistoryEntry {
            timestamp,
            action: "Settings backup".into(),
            transport: "Wi-Fi".into(),
            image: if descriptor.is_empty() { dir_str } else { descriptor.to_string() },
            sha_prefix: String::new(),
            result: short_result(result),
            ok,
        });
    }

    pub fn record_settings_restore(
        &mut self,
        descriptor: &str,
        result: &str,
        ok: bool,
        host: Option<&str>,
        label: Option<&str>,
    ) {
        self.record_settings_restore_at(descriptor, result, ok, host, label, utc_now_iso8601());
    }

    pub fn record_settings_restore_at(
        &mut self,
        descriptor: &str,
        result: &str,
        ok: bool,
        host: Option<&str>,
        label: Option<&str>,
        timestamp: String,
    ) {
        if let Some(h) = host {
            self.set_wifi_host(h, label);
        }
        self.push_history(HistoryEntry {
            timestamp,
            action: "Settings restore".into(),
            transport: "Wi-Fi".into(),
            image: descriptor.to_string(),
            sha_prefix: String::new(),
            result: short_result(result),
            ok,
        });
    }

    #[allow(clippy::too_many_arguments)]
    pub fn record_hotreload(
        &mut self,
        action: &str,
        descriptor: &str,
        sha256: &str,
        result: &str,
        ok: bool,
        host: Option<&str>,
        label: Option<&str>,
    ) {
        if let Some(h) = host {
            self.set_wifi_host(h, label);
        }
        self.push_history(HistoryEntry {
            timestamp: utc_now_iso8601(),
            action: action.to_string(),
            transport: "Wi-Fi".into(),
            image: descriptor.to_string(),
            sha_prefix: sha_prefix(sha256),
            result: short_result(result),
            ok,
        });
    }

    #[allow(clippy::too_many_arguments)]
    pub fn record_preset_pack(
        &mut self,
        action: &str,
        descriptor: &str,
        result: &str,
        ok: bool,
        host: Option<&str>,
        label: Option<&str>,
    ) {
        if let Some(h) = host {
            self.set_wifi_host(h, label);
        }
        self.push_history(HistoryEntry {
            timestamp: utc_now_iso8601(),
            action: action.to_string(),
            transport: "Wi-Fi".into(),
            image: descriptor.to_string(),
            sha_prefix: String::new(),
            result: short_result(result),
            ok,
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn temp_profile_path(tag: &str) -> PathBuf {
        std::env::temp_dir()
            .join(format!("discfw-profile-{tag}-{}", std::process::id()))
            .join(PROFILE_FILE)
    }

    #[test]
    fn roundtrip_and_missing_file() {
        let path = temp_profile_path("roundtrip");
        let dir = path.parent().unwrap().to_path_buf();
        let _ = fs::remove_dir_all(&dir);

        let empty = Profile::load_from(&path).unwrap();
        assert!(empty.is_empty());

        let mut p = Profile::default();
        p.record_firmware_op_at(
            "Update",
            "Wi-Fi",
            "discfw 1.0.2-sorane (182 blocks)",
            "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08",
            "Updated 117 of 182 blocks",
            true,
            Some("snowsky-disk-a4c2.local"),
            Some("Snowsky Disc A4C2"),
            "2026-12-30T17:15:00Z".into(),
        );
        p.record_backup_at(
            Path::new("/backups/disc"),
            "mtd2 backup (1024 blocks)",
            "a1b2c3d4e5f600001111222233334444",
            "Backup saved",
            true,
            "2026-12-30T17:20:00Z".into(),
        );
        p.save_to(&path).unwrap();

        let loaded = Profile::load_from(&path).unwrap();
        assert_eq!(loaded, p);
        assert_eq!(loaded.host.as_deref(), Some("snowsky-disk-a4c2.local"));
        assert_eq!(loaded.label.as_deref(), Some("Snowsky Disc A4C2"));
        assert_eq!(loaded.last_update.as_ref().unwrap().sha_prefix, "9f86d081884c");
        assert_eq!(loaded.last_backup.as_ref().unwrap().dir, "/backups/disc");
        assert_eq!(loaded.history.len(), 2);
        assert_eq!(loaded.history[0].action, "Backup");
        assert_eq!(loaded.history[1].action, "Update");

        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn history_is_capped_and_newest_first() {
        let mut p = Profile::default();
        for i in 0..15 {
            p.record_firmware_op_at(
                "Update",
                "USB",
                &format!("img-{i}"),
                "abcdef0123456789",
                &format!("ok {i}"),
                true,
                None,
                None,
                format!("2026-12-30T17:00:{i:02}Z"),
            );
        }
        assert_eq!(p.history.len(), MAX_HISTORY);
        assert_eq!(p.history[0].image, "img-14");
        assert_eq!(p.history[MAX_HISTORY - 1].image, "img-5");
    }

    #[test]
    fn never_serializes_or_retains_passwords() {
        let mut p = Profile::default();
        p.set_wifi_host("192.168.1.42", None);
        let raw = p.to_json_pretty().unwrap();
        assert!(!raw.contains("password"));
        assert!(!raw.contains("secret"));

        let injected = br#"{
            "version": 1,
            "host": "192.168.1.42",
            "password": "hunter2",
            "ssh_password": "secret",
            "history": []
        }"#;
        let parsed = Profile::from_json_bytes(injected).unwrap();
        let reserialized = parsed.to_json_pretty().unwrap();
        assert!(!reserialized.contains("hunter2"));
        assert!(!reserialized.contains("password"));
        assert!(!reserialized.contains("secret"));
    }

    #[test]
    fn records_sync_and_settings_backup_summaries_without_secrets() {
        let mut p = Profile::default();
        p.record_sync_at(
            "/media/sd/Music",
            "12 files (10 audio, 2 lyrics) · 84.2 MiB",
            "Synced 12 files",
            true,
            Some("snowsky-disk-a4c2.local"),
            Some("Snowsky Disc A4C2"),
            "2026-12-30T18:00:00Z".into(),
        );
        p.record_settings_backup_at(
            Path::new("C:/Backups/disc-settings"),
            "4 files (settings, 1 EQ preset, 1 playlist) · 2.1 KiB",
            "Saved 4 files",
            true,
            Some("snowsky-disk-a4c2.local"),
            None,
            "2026-12-30T18:05:00Z".into(),
        );
        p.record_settings_restore_at(
            "4 files (settings, 1 EQ preset, 1 playlist) · 2.1 KiB",
            "Restored 4 files",
            true,
            Some("snowsky-disk-a4c2.local"),
            None,
            "2026-12-30T18:10:00Z".into(),
        );
        let raw = p.to_json_pretty().unwrap();
        let parsed = Profile::from_json_bytes(raw.as_bytes()).unwrap();
        assert_eq!(parsed, p);
        assert_eq!(parsed.last_sync.as_ref().unwrap().target_dir, "/media/sd/Music");
        assert_eq!(parsed.last_settings_backup.as_ref().unwrap().dir, "C:/Backups/disc-settings");
        assert_eq!(parsed.history.len(), 3);
        assert_eq!(parsed.history[0].action, "Settings restore");
        assert_eq!(parsed.history[1].action, "Settings backup");
        assert_eq!(parsed.history[2].action, "Music sync");
    }

    #[test]
    fn theme_defaults_dark_and_roundtrips_light() {
        let dark = Profile::from_json_bytes(br#"{"version": 1, "history": []}"#).unwrap();
        assert!(!dark.light_theme);
        assert!(dark.is_empty());

        let mut light = Profile::default();
        light.light_theme = true;
        assert!(!light.is_empty());
        let raw = light.to_json_pretty().unwrap();
        assert!(raw.contains("\"theme\": \"light\""));
        let parsed = Profile::from_json_bytes(raw.as_bytes()).unwrap();
        assert!(parsed.light_theme);
    }
}
