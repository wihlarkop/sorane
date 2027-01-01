//! Safe export, import, validation, diff preview, and application of `.sorane-pack` preset packs.
//!
//! Strictly allowlists non-sensitive display, lock, playback, audio filter, library, and power-profile
//! keys from `src/common/settings_schema.c` plus optional `sky_preset` IDs from `sky_preset.rs`.
//! Secrets, credentials, network/OTA/hardware-safety keys, shell metacharacters, control chars,
//! symlinks, and path traversal are unconditionally rejected.

use std::collections::{BTreeMap, BTreeSet};
use std::fs::{self, OpenOptions};
use std::io::Write;
use std::path::{Component, Path, PathBuf};
use std::time::Duration;

use serde_json::{Map, Value};
use sha2::{Digest, Sha256};

use super::client::{PasswordSource, SshSession};
use super::settings_backup::{REMOTE_DATA_DIR, backup_settings_with_shell};
use super::sky_preset::{self, SkyPreset};
use super::{RemoteShell, host_label, parse_host, posix_shell_quote};
use crate::image::hex;
use crate::platform::power;
use crate::{Error, Reporter, Result, cache, utc_now_iso8601};

pub const PACK_SCHEMA_V1: &str = "sorane-preset-pack/v1";
pub const PACK_FILE_EXT: &str = "sorane-pack";
pub const MAX_PACK_BYTES: usize = 256 * 1024;
pub const MAX_NAME_LEN: usize = 80;
pub const MAX_AUTHOR_LEN: usize = 80;
pub const MAX_DESCRIPTION_LEN: usize = 512;
pub const MAX_CREATED_AT_LEN: usize = 40;
pub const MAX_KEY_LEN: usize = 64;
pub const MAX_VALUE_LEN: usize = 64;

const CMD_TIMEOUT: Duration = Duration::from_secs(20);
const REMOTE_SETTINGS_FILE: &str = "/usr/data/discfw/settings";

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SettingKind {
    Bool,
    Int { min: i64, max: i64 },
    Enum(&'static [&'static str]),
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct SettingDef {
    pub key: &'static str,
    pub label: &'static str,
    pub default: &'static str,
    pub kind: SettingKind,
}

const ROTATION_CHOICES: &[&str] = &["0", "90", "180", "270"];
const FONT_CHOICES: &[&str] = &["small", "medium", "large"];
const THEME_CHOICES: &[&str] = &["discfw-dark", "opensky", "opensky-light", "opensky-dark"];
const ACCENT_CHOICES: &[&str] = &[
    "theme", "teal", "cyan", "blue", "purple", "pink", "red", "orange", "amber", "green",
];
const COVER_MODE_CHOICES: &[&str] = &["none", "static", "rotating", "vinyl"];
const START_SCREEN_CHOICES: &[&str] = &["last", "home", "folders", "nowplaying"];
const MARQUEE_CHOICES: &[&str] = &["all", "active", "off"];
const SAVER_IDLE_CHOICES: &[&str] = &["0", "60", "120", "300"];
const LOCK_UNSYNCED_CHOICES: &[&str] = &["hide", "mark", "show"];
const PLAY_ORDER_CHOICES: &[&str] = &["seq", "random", "noloop", "single", "once"];
const PLAY_RESUME_CHOICES: &[&str] = &["off", "song", "position"];
const REPLAYGAIN_CHOICES: &[&str] = &["off", "track", "album", "auto"];
const SLEEP_ACTION_CHOICES: &[&str] = &["pause", "poweroff"];
const PL_GROUP_CHOICES: &[&str] = &["none", "album", "folder", "both"];
const AUDIO_FILTER_CHOICES: &[&str] = &[
    "fast_ll", "slow_ll", "slow_pc", "fast_pc", "nos", "wideband",
];
const ARTIST_TAG_CHOICES: &[&str] = &["artist", "albumartist"];
const PLAYLIST_SORT_CHOICES: &[&str] = &["folder", "tags"];
const POWER_PROFILE_CHOICES: &[&str] = &["saver", "balanced", "performance", "custom"];

/// Exact non-sensitive allowlist verified against `src/common/settings_schema.c`.
pub const ALLOWLIST: &[SettingDef] = &[
    // Display & theme
    SettingDef { key: "ui.brightness", label: "Brightness", default: "30", kind: SettingKind::Int { min: 1, max: 40 } },
    SettingDef { key: "ui.rotation", label: "Screen rotation", default: "0", kind: SettingKind::Enum(ROTATION_CHOICES) },
    SettingDef { key: "ui.font", label: "Font size", default: "medium", kind: SettingKind::Enum(FONT_CHOICES) },
    SettingDef { key: "ui.theme", label: "Theme", default: "opensky", kind: SettingKind::Enum(THEME_CHOICES) },
    SettingDef { key: "ui.accent", label: "Accent color", default: "theme", kind: SettingKind::Enum(ACCENT_CHOICES) },
    SettingDef { key: "ui.cover_mode", label: "Cover mode", default: "static", kind: SettingKind::Enum(COVER_MODE_CHOICES) },
    SettingDef { key: "ui.anim_fps", label: "Animation frame rate", default: "12", kind: SettingKind::Int { min: 4, max: 30 } },
    SettingDef { key: "ui.start_screen", label: "Start screen", default: "last", kind: SettingKind::Enum(START_SCREEN_CHOICES) },
    SettingDef { key: "ui.index", label: "Letter index in lists", default: "1", kind: SettingKind::Bool },
    SettingDef { key: "ui.marquee", label: "Scroll long names", default: "active", kind: SettingKind::Enum(MARQUEE_CHOICES) },
    SettingDef { key: "ui.lyrics_awake", label: "Keep screen on with lyrics", default: "0", kind: SettingKind::Bool },
    SettingDef { key: "saver.idle", label: "Clock screensaver", default: "0", kind: SettingKind::Enum(SAVER_IDLE_CHOICES) },
    SettingDef { key: "ui.back_px", label: "Back swipe distance", default: "60", kind: SettingKind::Int { min: 30, max: 120 } },
    SettingDef { key: "ui.edge_px", label: "Edge zone width", default: "24", kind: SettingKind::Int { min: 12, max: 48 } },
    // Lock screen
    SettingDef { key: "lock.enabled", label: "Lock screen", default: "1", kind: SettingKind::Bool },
    SettingDef { key: "lock.song", label: "Lock screen: show song", default: "1", kind: SettingKind::Bool },
    SettingDef { key: "lock.cover", label: "Lock screen: show cover", default: "0", kind: SettingKind::Bool },
    SettingDef { key: "lock.time", label: "Lock screen: show time", default: "1", kind: SettingKind::Bool },
    SettingDef { key: "lock.date", label: "Lock screen: show date", default: "1", kind: SettingKind::Bool },
    SettingDef { key: "lock.battery", label: "Lock screen: show battery", default: "1", kind: SettingKind::Bool },
    SettingDef { key: "lock.unsynced", label: "Time before clock sync", default: "mark", kind: SettingKind::Enum(LOCK_UNSYNCED_CHOICES) },
    SettingDef { key: "lock.buttons", label: "Lock Play and volume buttons", default: "0", kind: SettingKind::Bool },
    // Playback & crossfade
    SettingDef { key: "play.order", label: "Play order", default: "seq", kind: SettingKind::Enum(PLAY_ORDER_CHOICES) },
    SettingDef { key: "play.resume", label: "Resume after power-on", default: "position", kind: SettingKind::Enum(PLAY_RESUME_CHOICES) },
    SettingDef { key: "play.recursive", label: "Folder play includes subfolders", default: "0", kind: SettingKind::Bool },
    SettingDef { key: "play.listen_recording", label: "Record listening history", default: "1", kind: SettingKind::Bool },
    SettingDef { key: "play.through_folders", label: "Play through folders", default: "1", kind: SettingKind::Bool },
    SettingDef { key: "play.replaygain", label: "ReplayGain", default: "off", kind: SettingKind::Enum(REPLAYGAIN_CHOICES) },
    SettingDef { key: "play.crossfade", label: "Crossfade (s)", default: "0", kind: SettingKind::Int { min: 0, max: 12 } },
    SettingDef { key: "play.crossfade_skip_album", label: "Skip crossfade within albums", default: "0", kind: SettingKind::Bool },
    SettingDef { key: "play.mixramp", label: "MixRamp overlap", default: "0", kind: SettingKind::Bool },
    SettingDef { key: "play.mixramp_db", label: "MixRamp level (dB)", default: "-17", kind: SettingKind::Int { min: -40, max: 0 } },
    SettingDef { key: "play.sleep_action", label: "Sleep timer action", default: "pause", kind: SettingKind::Enum(SLEEP_ACTION_CHOICES) },
    SettingDef { key: "pl.group", label: "Group playlist and queue by", default: "album", kind: SettingKind::Enum(PL_GROUP_CHOICES) },
    // Audio & DAC filter
    SettingDef { key: "audio.vol_step", label: "Volume step (%)", default: "2", kind: SettingKind::Int { min: 1, max: 10 } },
    SettingDef { key: "audio.vol_max", label: "Maximum volume (%)", default: "100", kind: SettingKind::Int { min: 10, max: 100 } },
    SettingDef { key: "audio.dac_range", label: "Volume range (dB)", default: "80", kind: SettingKind::Int { min: 30, max: 120 } },
    SettingDef { key: "audio.balance", label: "Balance (0.5 dB)", default: "0", kind: SettingKind::Int { min: -20, max: 20 } },
    SettingDef { key: "audio.filter", label: "DAC filter", default: "fast_ll", kind: SettingKind::Enum(AUDIO_FILTER_CHOICES) },
    SettingDef { key: "audio.dre", label: "Dynamic range enhancement", default: "0", kind: SettingKind::Bool },
    SettingDef { key: "audio.pause_bt_loss", label: "Pause when Bluetooth disconnects", default: "1", kind: SettingKind::Bool },
    SettingDef { key: "audio.pause_jack_out", label: "Pause when headphones unplugged", default: "1", kind: SettingKind::Bool },
    SettingDef { key: "eq.bt_per_device", label: "Equalizer per Bluetooth device", default: "1", kind: SettingKind::Bool },
    // Library preferences
    SettingDef { key: "lib.artist_tag", label: "Artist list by", default: "albumartist", kind: SettingKind::Enum(ARTIST_TAG_CHOICES) },
    SettingDef { key: "lib.playlist_sort", label: "New playlist order", default: "folder", kind: SettingKind::Enum(PLAYLIST_SORT_CHOICES) },
    SettingDef { key: "lib.hidden", label: "Show hidden files", default: "0", kind: SettingKind::Bool },
    SettingDef { key: "lib.history", label: "Play history", default: "1", kind: SettingKind::Bool },
    // Power profile selection & display timers (never battery/lowbat hardware cutoffs)
    SettingDef { key: "power.battery", label: "Profile on battery", default: "balanced", kind: SettingKind::Enum(POWER_PROFILE_CHOICES) },
    SettingDef { key: "power.charger", label: "Profile on charger", default: "performance", kind: SettingKind::Enum(POWER_PROFILE_CHOICES) },
    SettingDef { key: "power.saver.dim_s", label: "Saver: dim screen (s)", default: "10", kind: SettingKind::Int { min: 0, max: 600 } },
    SettingDef { key: "power.saver.off_s", label: "Saver: screen off (s)", default: "20", kind: SettingKind::Int { min: 0, max: 3600 } },
    SettingDef { key: "power.saver.anim", label: "Saver: animations", default: "0", kind: SettingKind::Bool },
    SettingDef { key: "power.balanced.dim_s", label: "Balanced: dim screen (s)", default: "20", kind: SettingKind::Int { min: 0, max: 600 } },
    SettingDef { key: "power.balanced.off_s", label: "Balanced: screen off (s)", default: "45", kind: SettingKind::Int { min: 0, max: 3600 } },
    SettingDef { key: "power.balanced.anim", label: "Balanced: animations", default: "1", kind: SettingKind::Bool },
    SettingDef { key: "power.performance.dim_s", label: "Performance: dim screen (s)", default: "60", kind: SettingKind::Int { min: 0, max: 600 } },
    SettingDef { key: "power.performance.off_s", label: "Performance: screen off (s)", default: "300", kind: SettingKind::Int { min: 0, max: 3600 } },
    SettingDef { key: "power.performance.anim", label: "Performance: animations", default: "1", kind: SettingKind::Bool },
    SettingDef { key: "power.custom.dim_s", label: "Custom: dim screen (s)", default: "30", kind: SettingKind::Int { min: 0, max: 600 } },
    SettingDef { key: "power.custom.off_s", label: "Custom: screen off (s)", default: "60", kind: SettingKind::Int { min: 0, max: 3600 } },
    SettingDef { key: "power.custom.anim", label: "Custom: animations", default: "1", kind: SettingKind::Bool },
];

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PresetPack {
    pub schema: String,
    pub name: String,
    pub author: String,
    pub description: String,
    pub created_at: Option<String>,
    pub sky_preset: Option<String>,
    pub settings: BTreeMap<String, String>,
}

impl PresetPack {
    pub fn describe(&self) -> String {
        let sky_part = self
            .sky_preset
            .as_deref()
            .and_then(find_sky_preset)
            .map(|p| format!(" · Sky: {}", p.name))
            .unwrap_or_default();
        format!(
            "{} by {} ({} setting{}{sky_part})",
            self.name,
            self.author,
            self.settings.len(),
            if self.settings.len() == 1 { "" } else { "s" }
        )
    }

    pub fn to_json_pretty(&self) -> Result<String> {
        validate_pack(self)?;
        let mut settings_obj = Map::new();
        for (k, v) in &self.settings {
            settings_obj.insert(k.clone(), Value::String(v.clone()));
        }
        let mut root = Map::new();
        root.insert("schema".into(), Value::String(self.schema.clone()));
        root.insert("name".into(), Value::String(self.name.clone()));
        root.insert("author".into(), Value::String(self.author.clone()));
        root.insert("description".into(), Value::String(self.description.clone()));
        if let Some(ts) = &self.created_at {
            root.insert("created_at".into(), Value::String(ts.clone()));
        }
        if let Some(sky) = &self.sky_preset {
            root.insert("sky_preset".into(), Value::String(sky.clone()));
        }
        root.insert("settings".into(), Value::Object(settings_obj));
        let mut out = serde_json::to_string_pretty(&Value::Object(root))
            .map_err(|e| Error::Image(format!("serialize preset pack: {e}")))?;
        out.push('\n');
        if out.len() > MAX_PACK_BYTES {
            return Err(Error::Image(format!(
                "preset pack exceeds maximum size of {} KiB",
                MAX_PACK_BYTES / 1024
            )));
        }
        Ok(out)
    }

    pub fn from_json_bytes(bytes: &[u8]) -> Result<Self> {
        parse_and_validate_pack_bytes(bytes)
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PackDiffEntry {
    pub key: String,
    pub label: String,
    pub current_value: String,
    pub new_value: String,
    pub unchanged: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PackPreview {
    pub pack: PresetPack,
    pub entries: Vec<PackDiffEntry>,
    pub sky_current: Option<String>,
    pub sky_new: Option<String>,
    pub sky_unchanged: bool,
}

impl PackPreview {
    pub fn changed_count(&self) -> usize {
        let setting_changes = self.entries.iter().filter(|e| !e.unchanged).count();
        let sky_change = usize::from(self.sky_new.is_some() && !self.sky_unchanged);
        setting_changes + sky_change
    }

    pub fn unchanged_count(&self) -> usize {
        let setting_same = self.entries.iter().filter(|e| e.unchanged).count();
        let sky_same = usize::from(self.sky_new.is_some() && self.sky_unchanged);
        setting_same + sky_same
    }

    pub fn describe(&self) -> String {
        let changed = self.changed_count();
        let unchanged = self.unchanged_count();
        if changed == 0 {
            format!(
                "No changes needed ({unchanged} setting{} already match)",
                if unchanged == 1 { "" } else { "s" }
            )
        } else {
            format!(
                "{changed} setting{} will change ({unchanged} unchanged)",
                if changed == 1 { "" } else { "s" }
            )
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ApplyStatus {
    Applied,
    Skipped,
    Failed,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ApplyKeyOutcome {
    pub key: String,
    pub status: ApplyStatus,
    pub detail: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ApplySummary {
    pub pack_name: String,
    pub host: String,
    pub backup_dir: Option<PathBuf>,
    pub previous_sky: Option<String>,
    pub outcomes: Vec<ApplyKeyOutcome>,
    pub applied_count: usize,
    pub skipped_count: usize,
    pub failed_count: usize,
}

impl ApplySummary {
    pub fn outcome_status(&self) -> &'static str {
        if self.failed_count == 0 {
            "DONE"
        } else if self.applied_count > 0 {
            "PARTIAL"
        } else {
            "FAILED"
        }
    }

    pub fn describe(&self) -> String {
        let mut msg = format!(
            "[{}] Applied preset pack \"{}\" on {}: {} applied, {} skipped (unchanged), {} failed.",
            self.outcome_status(),
            self.pack_name,
            self.host,
            self.applied_count,
            self.skipped_count,
            self.failed_count
        );
        if self.failed_count > 0 {
            let failed_keys: Vec<String> = self
                .outcomes
                .iter()
                .filter(|o| o.status == ApplyStatus::Failed)
                .map(|o| format!("{} ({})", o.key, o.detail))
                .collect();
            msg.push_str("\n\nFailed keys: ");
            msg.push_str(&failed_keys.join("; "));
        }
        if let Some(dir) = &self.backup_dir {
            msg.push_str(&format!("\n\nPre-apply settings backup saved to {}", dir.display()));
        }
        msg
    }
}

pub fn lookup_setting(key: &str) -> Option<&'static SettingDef> {
    ALLOWLIST.iter().find(|d| d.key == key)
}

pub fn find_sky_preset(id: &str) -> Option<SkyPreset> {
    sky_preset::PRESETS.iter().copied().find(|p| p.id == id)
}

/// Returns built-in community sample preset packs (validated against the strict allowlist).
pub fn builtin_packs() -> Vec<PresetPack> {
    let mut tokyo_settings = BTreeMap::new();
    for (k, v) in [
        ("ui.theme", "opensky-dark"),
        ("ui.accent", "amber"),
        ("ui.brightness", "18"),
        ("ui.cover_mode", "vinyl"),
        ("ui.anim_fps", "16"),
        ("ui.marquee", "active"),
        ("saver.idle", "60"),
        ("lock.cover", "1"),
        ("audio.filter", "slow_pc"),
        ("play.crossfade", "2"),
        ("power.battery", "balanced"),
    ] {
        tokyo_settings.insert(k.to_string(), v.to_string());
    }

    let mut alpine_settings = BTreeMap::new();
    for (k, v) in [
        ("ui.theme", "opensky-light"),
        ("ui.accent", "pink"),
        ("ui.brightness", "32"),
        ("ui.font", "medium"),
        ("ui.cover_mode", "static"),
        ("ui.anim_fps", "12"),
        ("saver.idle", "120"),
        ("audio.filter", "fast_ll"),
        ("play.replaygain", "album"),
        ("power.battery", "balanced"),
    ] {
        alpine_settings.insert(k.to_string(), v.to_string());
    }

    let mut nordic_settings = BTreeMap::new();
    for (k, v) in [
        ("ui.theme", "discfw-dark"),
        ("ui.accent", "cyan"),
        ("ui.brightness", "22"),
        ("ui.cover_mode", "static"),
        ("ui.anim_fps", "10"),
        ("saver.idle", "300"),
        ("audio.filter", "nos"),
        ("audio.dre", "1"),
        ("audio.vol_step", "1"),
        ("play.crossfade", "0"),
        ("play.replaygain", "track"),
        ("power.battery", "saver"),
    ] {
        nordic_settings.insert(k.to_string(), v.to_string());
    }

    vec![
        PresetPack {
            schema: PACK_SCHEMA_V1.into(),
            name: "Tokyo Dusk Minimal".into(),
            author: "Sorane Community".into(),
            description: "Warm violet-amber dusk sky, dark Open Sky UI, vinyl cover spin, and gentle 2 s crossfade.".into(),
            created_at: None,
            sky_preset: Some("tokyo-dusk".into()),
            settings: tokyo_settings,
        },
        PresetPack {
            schema: PACK_SCHEMA_V1.into(),
            name: "Alpine Morning".into(),
            author: "Sorane Community".into(),
            description: "Crisp daylight Open Sky Light theme with rose accents, album ReplayGain, and fast low-latency filter.".into(),
            created_at: None,
            sky_preset: Some("alpine-dawn".into()),
            settings: alpine_settings,
        },
        PresetPack {
            schema: PACK_SCHEMA_V1.into(),
            name: "Nordic Audiophile".into(),
            author: "Sorane Community".into(),
            description: "High-contrast dark interface with NOS DAC filter, 1% fine volume steps, DRE enabled, and Nordic Snow sky.".into(),
            created_at: None,
            sky_preset: Some("nordic-snow".into()),
            settings: nordic_settings,
        },
    ]
}

fn has_control_chars(s: &str) -> bool {
    s.bytes().any(|b| b == 0 || b < 0x20 || b == 0x7f)
}

fn has_shell_metachar(s: &str) -> bool {
    s.bytes().any(|b| {
        matches!(
            b,
            b';' | b'&' | b'|' | b'$' | b'`' | b'<' | b'>' | b'(' | b')' | b'{' | b'}'
                | b'\\' | b'\'' | b'"' | b'!' | b'*' | b'?' | b'~' | b'#'
        )
    })
}

fn has_path_traversal(s: &str) -> bool {
    s.contains("..") || s.contains('/') || s.contains('\\')
}

/// Identifies secret, credential, or device-identifying keys that must NEVER be exported or imported.
pub fn is_secret_or_device_key(key: &str) -> bool {
    let k = key.trim().to_ascii_lowercase();
    matches!(
        k.as_str(),
        "net.ssh_password"
            | "net.mpd_password"
            | "net.airplay_name"
            | "net.rtp_name"
            | "net.mpd"
            | "net.ssh"
            | "net.rtp_rates"
            | "net.rtp_buffer_ms"
            | "wifi.enabled"
            | "ota.channel"
            | "weather.city"
            | "weather.enabled"
    ) || k.contains("password")
        || k.contains("secret")
        || k.contains("token")
        || k.contains("api_key")
        || k.contains("session_key")
        || k.contains("private")
        || k.contains("authorized_keys")
        || k.contains("psk")
        || k.contains("pin")
        || k.contains("mac")
        || k.contains("ssh")
        || k.contains("wpa")
        || k.starts_with("mtd")
        || k.contains(".mtd")
        || k.starts_with("ota.")
}

fn validate_metadata_field(field: &str, value: &str, max_len: usize, allow_punctuation: bool) -> Result<String> {
    if has_control_chars(value) {
        return Err(Error::Image(format!(
            "preset pack {field} contains invalid control characters"
        )));
    }
    let trimmed = value.trim();
    if trimmed.is_empty() && field != "description" {
        return Err(Error::Image(format!("preset pack {field} must not be empty")));
    }
    if trimmed.chars().count() > max_len {
        return Err(Error::Image(format!(
            "preset pack {field} exceeds maximum length of {max_len} characters"
        )));
    }
    if !allow_punctuation && (has_shell_metachar(trimmed) || has_path_traversal(trimmed)) {
        return Err(Error::Image(format!(
            "preset pack {field} contains disallowed characters or path separators"
        )));
    }
    if allow_punctuation && (trimmed.contains("..") || trimmed.contains('\\')) {
        return Err(Error::Image(format!(
            "preset pack {field} contains disallowed path traversal sequence"
        )));
    }
    Ok(trimmed.to_string())
}

fn validate_created_at(raw: &str) -> Result<String> {
    if has_control_chars(raw) {
        return Err(Error::Image("created_at contains invalid control characters".into()));
    }
    let trimmed = raw.trim();
    if trimmed.is_empty() || trimmed.len() > MAX_CREATED_AT_LEN {
        return Err(Error::Image("created_at has invalid length".into()));
    }
    if !trimmed
        .bytes()
        .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'-' | b':' | b'.' | b'+'))
    {
        return Err(Error::Image("created_at contains invalid characters".into()));
    }
    Ok(trimmed.to_string())
}

pub fn validate_setting_kv(key: &str, value: &str) -> Result<&'static SettingDef> {
    if key.is_empty() || key.len() > MAX_KEY_LEN || has_control_chars(key) {
        return Err(Error::Image(format!("invalid setting key {key:?}")));
    }
    if is_secret_or_device_key(key) {
        return Err(Error::Image(format!(
            "refusing secret or device-identifying key {key:?}"
        )));
    }
    if has_shell_metachar(key) || has_path_traversal(key) {
        return Err(Error::Image(format!(
            "refusing unsafe characters in setting key {key:?}"
        )));
    }
    let def = lookup_setting(key).ok_or_else(|| {
        Error::Image(format!(
            "unknown or non-allowlisted setting key {key:?}"
        ))
    })?;

    if value.len() > MAX_VALUE_LEN || has_control_chars(value) {
        return Err(Error::Image(format!(
            "invalid value length or control character for {key:?}"
        )));
    }
    if has_shell_metachar(value) || has_path_traversal(value) {
        return Err(Error::Image(format!(
            "refusing unsafe characters or path traversal in value for {key:?}"
        )));
    }

    match def.kind {
        SettingKind::Bool => {
            if value != "0" && value != "1" {
                return Err(Error::Image(format!(
                    "setting {key:?} must be \"0\" or \"1\", got {value:?}"
                )));
            }
        }
        SettingKind::Int { min, max } => {
            let valid_chars = value
                .strip_prefix('-')
                .unwrap_or(value);
            if valid_chars.is_empty()
                || !valid_chars.bytes().all(|b| b.is_ascii_digit())
                || value == "-0"
                || (valid_chars.starts_with('0') && valid_chars.len() > 1)
            {
                return Err(Error::Image(format!(
                    "setting {key:?} must be a canonical integer between {min} and {max}, got {value:?}"
                )));
            }
            let parsed: i64 = value.parse().map_err(|_| {
                Error::Image(format!("setting {key:?} integer out of range: {value:?}"))
            })?;
            if parsed < min || parsed > max {
                return Err(Error::Image(format!(
                    "setting {key:?} value {parsed} is out of range ({min}..={max})"
                )));
            }
        }
        SettingKind::Enum(choices) => {
            if !choices.contains(&value) {
                return Err(Error::Image(format!(
                    "setting {key:?} value {value:?} is not one of [{}]",
                    choices.join(", ")
                )));
            }
        }
    }

    Ok(def)
}

pub fn validate_sky_preset_id(id: &str) -> Result<SkyPreset> {
    if has_control_chars(id) || has_shell_metachar(id) || has_path_traversal(id) {
        return Err(Error::Image(format!("unsafe sky_preset value {id:?}")));
    }
    find_sky_preset(id).ok_or_else(|| {
        Error::Image(format!(
            "unknown sky_preset {id:?}; expected one of: default, tokyo-dusk, alpine-dawn, nordic-snow"
        ))
    })
}

pub fn validate_pack(pack: &PresetPack) -> Result<()> {
    if pack.schema != PACK_SCHEMA_V1 {
        return Err(Error::Image(format!(
            "unsupported preset pack schema {:?}; expected {:?}",
            pack.schema, PACK_SCHEMA_V1
        )));
    }
    let _ = validate_metadata_field("name", &pack.name, MAX_NAME_LEN, false)?;
    let _ = validate_metadata_field("author", &pack.author, MAX_AUTHOR_LEN, false)?;
    let _ = validate_metadata_field("description", &pack.description, MAX_DESCRIPTION_LEN, true)?;
    if let Some(ts) = &pack.created_at {
        let _ = validate_created_at(ts)?;
    }
    if let Some(sky) = &pack.sky_preset {
        let _ = validate_sky_preset_id(sky)?;
    }
    if pack.settings.is_empty() && pack.sky_preset.is_none() {
        return Err(Error::Image(
            "preset pack must contain at least one setting or a sky_preset".into(),
        ));
    }
    for (k, v) in &pack.settings {
        let _ = validate_setting_kv(k, v)?;
    }
    Ok(())
}

pub fn parse_and_validate_pack_bytes(bytes: &[u8]) -> Result<PresetPack> {
    if bytes.len() > MAX_PACK_BYTES {
        return Err(Error::Image(format!(
            "preset pack file is too large ({} bytes; max {} KiB)",
            bytes.len(),
            MAX_PACK_BYTES / 1024
        )));
    }
    if bytes.contains(&0) {
        return Err(Error::Image("preset pack contains NUL bytes".into()));
    }
    let val: Value = serde_json::from_slice(bytes)
        .map_err(|e| Error::Image(format!("invalid preset pack JSON: {e}")))?;
    let obj = val
        .as_object()
        .ok_or_else(|| Error::Image("preset pack root must be a JSON object".into()))?;

    const ALLOWED_TOP_KEYS: &[&str] = &[
        "schema",
        "name",
        "author",
        "description",
        "created_at",
        "sky_preset",
        "settings",
    ];
    for k in obj.keys() {
        if is_secret_or_device_key(k) {
            return Err(Error::Image(format!(
                "refusing secret or device-identifying field {k:?}"
            )));
        }
        if !ALLOWED_TOP_KEYS.contains(&k.as_str()) {
            return Err(Error::Image(format!(
                "unknown top-level preset pack field {k:?}"
            )));
        }
    }

    let req_str = |field: &str| -> Result<String> {
        obj.get(field)
            .and_then(|v| v.as_str())
            .map(str::to_string)
            .ok_or_else(|| Error::Image(format!("preset pack missing string field {field:?}")))
    };

    let schema = req_str("schema")?;
    if schema != PACK_SCHEMA_V1 {
        return Err(Error::Image(format!(
            "unsupported preset pack schema {schema:?}; expected {PACK_SCHEMA_V1:?}"
        )));
    }

    let name = validate_metadata_field("name", &req_str("name")?, MAX_NAME_LEN, false)?;
    let author = validate_metadata_field("author", &req_str("author")?, MAX_AUTHOR_LEN, false)?;
    let description = match obj.get("description") {
        Some(Value::String(s)) => {
            validate_metadata_field("description", s, MAX_DESCRIPTION_LEN, true)?
        }
        Some(_) => return Err(Error::Image("preset pack \"description\" must be a string".into())),
        None => String::new(),
    };
    let created_at = match obj.get("created_at") {
        Some(Value::Null) | None => None,
        Some(Value::String(s)) => Some(validate_created_at(s)?),
        Some(_) => return Err(Error::Image("preset pack \"created_at\" must be a string".into())),
    };
    let sky_preset = match obj.get("sky_preset") {
        Some(Value::Null) | None => None,
        Some(Value::String(s)) => {
            let trimmed = s.trim();
            if trimmed.is_empty() {
                None
            } else {
                Some(validate_sky_preset_id(trimmed)?.id.to_string())
            }
        }
        Some(_) => return Err(Error::Image("preset pack \"sky_preset\" must be a string".into())),
    };

    let settings_obj = match obj.get("settings") {
        Some(Value::Object(m)) => m,
        Some(_) => return Err(Error::Image("preset pack \"settings\" must be a JSON object".into())),
        None => return Err(Error::Image("preset pack missing \"settings\" object".into())),
    };

    let mut settings = BTreeMap::new();
    for (k, v) in settings_obj {
        let val_str = v.as_str().ok_or_else(|| {
            Error::Image(format!(
                "setting {k:?} must be a JSON string value"
            ))
        })?;
        let _ = validate_setting_kv(k, val_str)?;
        settings.insert(k.clone(), val_str.to_string());
    }

    let pack = PresetPack {
        schema,
        name,
        author,
        description,
        created_at,
        sky_preset,
        settings,
    };
    validate_pack(&pack)?;
    Ok(pack)
}

/// Validates a local `.sorane-pack` file path against traversal, control chars, and symlinks.
pub fn validate_local_pack_path(path: &Path) -> Result<()> {
    let s = path.to_string_lossy();
    if s.trim().is_empty() {
        return Err(Error::Image("choose a .sorane-pack file path".into()));
    }
    if has_control_chars(&s) {
        return Err(Error::Image("pack file path contains control characters".into()));
    }
    for comp in path.components() {
        if matches!(comp, Component::ParentDir) {
            return Err(Error::Image(format!(
                "refusing unsafe path traversal in {}",
                path.display()
            )));
        }
    }
    if let Ok(meta) = fs::symlink_metadata(path)
        && meta.file_type().is_symlink()
    {
        return Err(Error::Image(format!(
            "refusing symbolic link {}",
            path.display()
        )));
    }
    Ok(())
}

pub fn load_pack_from_file(path: &Path) -> Result<PresetPack> {
    validate_local_pack_path(path)?;
    let meta = fs::symlink_metadata(path)
        .map_err(|e| Error::Image(format!("cannot read {}: {e}", path.display())))?;
    if meta.file_type().is_symlink() {
        return Err(Error::Image(format!("refusing symbolic link {}", path.display())));
    }
    if !meta.file_type().is_file() {
        return Err(Error::Image(format!("{} is not a regular file", path.display())));
    }
    if meta.len() > MAX_PACK_BYTES as u64 {
        return Err(Error::Image(format!(
            "{} is too large ({} bytes; max {} KiB)",
            path.display(),
            meta.len(),
            MAX_PACK_BYTES / 1024
        )));
    }
    let bytes = fs::read(path)
        .map_err(|e| Error::Image(format!("cannot read {}: {e}", path.display())))?;
    parse_and_validate_pack_bytes(&bytes)
}

pub fn save_pack_to_file(pack: &PresetPack, path: &Path) -> Result<()> {
    validate_local_pack_path(path)?;
    let json = pack.to_json_pretty()?;
    if let Some(parent) = path.parent()
        && !parent.as_os_str().is_empty()
    {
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
        let mut f = opts.open(&tmp)?;
        f.write_all(json.as_bytes())?;
        f.sync_all()?;
    }
    if let Err(e) = fs::rename(&tmp, path) {
        let _ = fs::remove_file(&tmp);
        return Err(e.into());
    }
    Ok(())
}

fn read_remote_settings_raw_if_present(shell: &mut dyn RemoteShell) -> Result<Option<String>> {
    let q_dir = posix_shell_quote(REMOTE_DATA_DIR)?;
    let q_file = posix_shell_quote(REMOTE_SETTINGS_FILE)?;
    let probe = format!(
        "D={q_dir}; F={q_file}; [ ! -L \"$D\" ] && [ ! -L \"$F\" ] || exit 1; \
         if [ ! -e \"$F\" ]; then echo __MISSING__; exit 0; fi; \
         [ -f \"$F\" ] && N=$(wc -c < \"$F\") && [ \"$N\" -le {MAX_PACK_BYTES} ] && echo __EXISTS__"
    );
    let out = shell.ok(&probe, CMD_TIMEOUT)?;
    if out.contains("__MISSING__") {
        return Ok(None);
    }
    if !out.contains("__EXISTS__") {
        return Err(Error::Net(format!(
            "unexpected probe response reading {REMOTE_SETTINGS_FILE}"
        )));
    }
    let bytes = shell.download_bytes(REMOTE_SETTINGS_FILE, CMD_TIMEOUT)?;
    if bytes.len() > MAX_PACK_BYTES {
        return Err(Error::Net(format!(
            "remote settings file exceeds {} KiB safety cap",
            MAX_PACK_BYTES / 1024
        )));
    }
    Ok(Some(String::from_utf8_lossy(&bytes).into_owned()))
}

fn parse_allowlisted_from_settings_text(raw: &str) -> BTreeMap<String, String> {
    let mut map: BTreeMap<String, String> = ALLOWLIST
        .iter()
        .map(|d| (d.key.to_string(), d.default.to_string()))
        .collect();
    for line in raw.lines() {
        let trimmed = line.trim_end_matches('\r');
        if trimmed.trim_start().is_empty() || trimmed.trim_start().starts_with('#') {
            continue;
        }
        let Some((key, val)) = trimmed.split_once('=') else {
            continue;
        };
        let key = key.trim();
        let val = val.trim();
        // Strictly ignore secret keys and non-allowlisted keys; never retain them.
        if validate_setting_kv(key, val).is_ok() {
            map.insert(key.to_string(), val.to_string());
        }
    }
    map
}

/// Reads allowlisted non-secret settings + active Sky preset from the Disc without touching secrets.
pub fn read_device_preset_state_with_shell(
    shell: &mut dyn RemoteShell,
) -> Result<(BTreeMap<String, String>, Option<String>)> {
    let raw = read_remote_settings_raw_if_present(shell)?;
    let settings = match raw.as_deref() {
        Some(text) => parse_allowlisted_from_settings_text(text),
        None => parse_allowlisted_from_settings_text(""),
    };
    let sky = match sky_preset::read_sky_preset_with_shell(shell) {
        Ok(p) => Some(p.id.to_string()),
        Err(_) => None,
    };
    Ok((settings, sky))
}

/// Pure diff builder comparing `pack` against `current_settings` and `current_sky`.
pub fn preview_against_device_state(
    pack: &PresetPack,
    current_settings: &BTreeMap<String, String>,
    current_sky: Option<&str>,
) -> PackPreview {
    let mut entries = Vec::with_capacity(pack.settings.len());
    for (key, new_val) in &pack.settings {
        let def = lookup_setting(key);
        let label = def.map(|d| d.label).unwrap_or(key.as_str()).to_string();
        let default_val = def.map(|d| d.default).unwrap_or("");
        let current_val = current_settings
            .get(key)
            .map(String::as_str)
            .unwrap_or(default_val)
            .to_string();
        let unchanged = &current_val == new_val;
        entries.push(PackDiffEntry {
            key: key.clone(),
            label,
            current_value: current_val,
            new_value: new_val.clone(),
            unchanged,
        });
    }
    let sky_current = current_sky.map(str::to_string);
    let sky_new = pack.sky_preset.clone();
    let sky_unchanged = match (&sky_current, &sky_new) {
        (Some(cur), Some(new)) => cur == new,
        (None, None) => true,
        _ => false,
    };
    PackPreview {
        pack: pack.clone(),
        entries,
        sky_current,
        sky_new,
        sky_unchanged,
    }
}

pub fn export_preset_pack_with_shell(
    shell: &mut dyn RemoteShell,
    name: &str,
    author: &str,
    description: &str,
    out_path: &Path,
    rep: &Reporter,
) -> Result<PresetPack> {
    validate_local_pack_path(out_path)?;
    let clean_name = validate_metadata_field("name", name, MAX_NAME_LEN, false)?;
    let clean_author = validate_metadata_field("author", author, MAX_AUTHOR_LEN, false)?;
    let clean_desc = validate_metadata_field("description", description, MAX_DESCRIPTION_LEN, true)?;

    rep.check()?;
    rep.stage("Reading non-secret settings & Sky preset from Disc");
    let (settings, sky_preset) = read_device_preset_state_with_shell(shell)?;
    let pack = PresetPack {
        schema: PACK_SCHEMA_V1.into(),
        name: clean_name,
        author: clean_author,
        description: clean_desc,
        created_at: Some(utc_now_iso8601()),
        sky_preset,
        settings,
    };
    validate_pack(&pack)?;

    rep.check()?;
    rep.stage("Writing .sorane-pack JSON file");
    save_pack_to_file(&pack, out_path)?;
    rep.log(format!("exported {} to {}", pack.describe(), out_path.display()));
    Ok(pack)
}

pub fn preview_preset_pack_with_shell(
    shell: &mut dyn RemoteShell,
    pack: &PresetPack,
    rep: &Reporter,
) -> Result<PackPreview> {
    validate_pack(pack)?;
    rep.check()?;
    rep.stage("Reading current Disc settings for preview diff");
    let (current_settings, current_sky) = read_device_preset_state_with_shell(shell)?;
    let preview = preview_against_device_state(pack, &current_settings, current_sky.as_deref());
    rep.log(preview.describe());
    Ok(preview)
}

fn has_live_discsys(shell: &mut dyn RemoteShell) -> bool {
    let cmd = "if [ -S /run/discsys.sock ] && command -v discfw >/dev/null 2>&1; then echo __LIVE__; fi";
    shell
        .run(cmd, CMD_TIMEOUT)
        .map(|(out, rc)| rc == 0 && out.contains("__LIVE__"))
        .unwrap_or(false)
}

fn build_updated_settings_file(
    existing_raw: Option<&str>,
    updates: &BTreeMap<String, String>,
) -> String {
    let mut updated_keys = BTreeSet::new();
    let mut lines = Vec::new();
    if let Some(raw) = existing_raw {
        for line in raw.lines() {
            let trimmed = line.trim_end_matches('\r');
            if let Some((key, _)) = trimmed.split_once('=')
                && !trimmed.trim_start().starts_with('#')
            {
                let k = key.trim();
                if let Some(new_val) = updates.get(k) {
                    updated_keys.insert(k.to_string());
                    let is_def = lookup_setting(k).is_some_and(|d| d.default == new_val);
                    if !is_def {
                        lines.push(format!("{k}={new_val}"));
                    }
                    continue;
                }
            }
            lines.push(trimmed.to_string());
        }
    }
    for (k, new_val) in updates {
        if updated_keys.contains(k) {
            continue;
        }
        let is_def = lookup_setting(k).is_some_and(|d| d.default == new_val);
        if !is_def {
            lines.push(format!("{k}={new_val}"));
        }
    }
    let mut out = lines.join("\n");
    if !out.is_empty() {
        out.push('\n');
    }
    out
}

fn write_remote_settings_atomic(shell: &mut dyn RemoteShell, payload: &[u8], rep: &Reporter) -> Result<()> {
    let q_dir = posix_shell_quote(REMOTE_DATA_DIR)?;
    let q_file = posix_shell_quote(REMOTE_SETTINGS_FILE)?;
    let remote_tmp = format!("{REMOTE_SETTINGS_FILE}.discfw.tmp");
    let q_tmp = posix_shell_quote(&remote_tmp)?;

    shell.ok(
        &format!(
            "D={q_dir}; F={q_file}; [ ! -L \"$D\" ] && mkdir -p \"$D\" && [ ! -L \"$F\" ] && {{ [ ! -e \"$F\" ] || [ -f \"$F\" ]; }}"
        ),
        CMD_TIMEOUT,
    )?;

    let mut cursor = std::io::Cursor::new(payload);
    let mut noop = |_| rep.check();
    if let Err(e) = shell.stream_upload(&mut cursor, &remote_tmp, payload.len() as u64, &mut noop) {
        let _ = shell.run(&format!("rm -f {q_tmp}"), CMD_TIMEOUT);
        return Err(e);
    }

    let expected_len = payload.len();
    let expected_sha = hex(&Sha256::digest(payload));
    let verify_cmd = format!(
        "[ \"$(wc -c < {q_tmp})\" -eq {expected_len} ] && \
         H=$(sha256sum {q_tmp}) && [ \"${{H%% *}}\" = '{expected_sha}' ] && \
         chmod 0600 {q_tmp} && mv -f {q_tmp} {q_file}"
    );
    if let Err(e) = shell.ok(&verify_cmd, CMD_TIMEOUT) {
        let _ = shell.run(&format!("rm -f {q_tmp}"), CMD_TIMEOUT);
        return Err(e);
    }
    let _ = shell.run("sync", CMD_TIMEOUT);
    Ok(())
}

/// Applies `pack` safely over `shell`, optionally creating a pre-apply backup in `backup_dir` first.
/// Returns explicit per-key outcomes (`Applied`, `Skipped`, `Failed`).
pub fn apply_preset_pack_with_shell(
    shell: &mut dyn RemoteShell,
    pack: &PresetPack,
    host_label: &str,
    device_label: Option<&str>,
    backup_dir: Option<&Path>,
    rep: &Reporter,
) -> Result<ApplySummary> {
    validate_pack(pack)?;
    rep.check()?;

    let backed_up_dir = if let Some(dir) = backup_dir {
        rep.stage("Backing up current Disc settings before applying pack");
        backup_settings_with_shell(shell, dir, host_label, device_label, rep)?;
        Some(dir.to_path_buf())
    } else {
        None
    };

    rep.check()?;
    rep.stage("Comparing preset pack with current Disc settings");
    let raw_existing = read_remote_settings_raw_if_present(shell)?;
    let current_settings = match raw_existing.as_deref() {
        Some(text) => parse_allowlisted_from_settings_text(text),
        None => parse_allowlisted_from_settings_text(""),
    };
    let current_sky = sky_preset::read_sky_preset_with_shell(shell)
        .ok()
        .map(|p| p.id.to_string());

    let preview = preview_against_device_state(pack, &current_settings, current_sky.as_deref());
    let mut outcomes = Vec::new();
    let mut to_apply: BTreeMap<String, String> = BTreeMap::new();

    for entry in &preview.entries {
        if entry.unchanged {
            outcomes.push(ApplyKeyOutcome {
                key: entry.key.clone(),
                status: ApplyStatus::Skipped,
                detail: format!("already {}", entry.current_value),
            });
        } else {
            to_apply.insert(entry.key.clone(), entry.new_value.clone());
        }
    }

    rep.check()?;
    rep.stage("Applying preset pack settings to Disc");
    if !to_apply.is_empty() {
        if has_live_discsys(shell) {
            for (k, v) in &to_apply {
                rep.check()?;
                let q_k = posix_shell_quote(k)?;
                let q_v = posix_shell_quote(v)?;
                match shell.run(&format!("discfw set {q_k} {q_v}"), CMD_TIMEOUT) {
                    Ok((_, 0)) => {
                        rep.log(format!("set {k}={v}"));
                        outcomes.push(ApplyKeyOutcome {
                            key: k.clone(),
                            status: ApplyStatus::Applied,
                            detail: format!("set to {v}"),
                        });
                    }
                    Ok((out, rc)) => {
                        let detail = out.lines().last().unwrap_or("").trim().to_string();
                        let msg = if detail.is_empty() {
                            format!("discfw set failed ({rc})")
                        } else {
                            detail
                        };
                        rep.log(format!("failed {k}: {msg}"));
                        outcomes.push(ApplyKeyOutcome {
                            key: k.clone(),
                            status: ApplyStatus::Failed,
                            detail: msg,
                        });
                    }
                    Err(e) => {
                        let msg = e.to_string();
                        rep.log(format!("failed {k}: {msg}"));
                        outcomes.push(ApplyKeyOutcome {
                            key: k.clone(),
                            status: ApplyStatus::Failed,
                            detail: msg,
                        });
                    }
                }
            }
        } else {
            let next_text = build_updated_settings_file(raw_existing.as_deref(), &to_apply);
            match write_remote_settings_atomic(shell, next_text.as_bytes(), rep) {
                Ok(()) => {
                    for (k, v) in &to_apply {
                        rep.log(format!("wrote {k}={v}"));
                        outcomes.push(ApplyKeyOutcome {
                            key: k.clone(),
                            status: ApplyStatus::Applied,
                            detail: format!("saved {v}"),
                        });
                    }
                }
                Err(e) => {
                    let msg = e.to_string();
                    for k in to_apply.keys() {
                        outcomes.push(ApplyKeyOutcome {
                            key: k.clone(),
                            status: ApplyStatus::Failed,
                            detail: msg.clone(),
                        });
                    }
                }
            }
        }
    }

    if let Some(sky_id) = &pack.sky_preset {
        if current_sky.as_deref() == Some(sky_id.as_str()) {
            outcomes.push(ApplyKeyOutcome {
                key: "sky.preset".into(),
                status: ApplyStatus::Skipped,
                detail: format!("already {sky_id}"),
            });
        } else {
            match sky_preset::apply_sky_preset_with_shell(shell, sky_id) {
                Ok(preset) => {
                    rep.log(format!("applied Sky preset {}", preset.name));
                    outcomes.push(ApplyKeyOutcome {
                        key: "sky.preset".into(),
                        status: ApplyStatus::Applied,
                        detail: format!("set to {}", preset.id),
                    });
                }
                Err(e) => {
                    let msg = e.to_string();
                    rep.log(format!("failed sky.preset: {msg}"));
                    outcomes.push(ApplyKeyOutcome {
                        key: "sky.preset".into(),
                        status: ApplyStatus::Failed,
                        detail: msg,
                    });
                }
            }
        }
    }

    outcomes.sort_by(|a, b| a.key.cmp(&b.key));
    let applied_count = outcomes.iter().filter(|o| o.status == ApplyStatus::Applied).count();
    let skipped_count = outcomes.iter().filter(|o| o.status == ApplyStatus::Skipped).count();
    let failed_count = outcomes.iter().filter(|o| o.status == ApplyStatus::Failed).count();

    Ok(ApplySummary {
        pack_name: pack.name.clone(),
        host: host_label.to_string(),
        backup_dir: backed_up_dir,
        previous_sky: current_sky,
        outcomes,
        applied_count,
        skipped_count,
        failed_count,
    })
}

fn new_pack_backup_dir(root: &Path) -> Result<PathBuf> {
    fs::create_dir_all(root)?;
    let timestamp = utc_now_iso8601().replace(':', "-");
    for suffix in 0..100 {
        let name = if suffix == 0 {
            format!("preset-pack-{timestamp}")
        } else {
            format!("preset-pack-{timestamp}-{suffix}")
        };
        let dir = root.join(name);
        match fs::create_dir(&dir) {
            Ok(()) => return Ok(dir),
            Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => continue,
            Err(e) => return Err(e.into()),
        }
    }
    Err(Error::Io(std::io::Error::new(
        std::io::ErrorKind::AlreadyExists,
        "could not reserve a unique preset pack backup folder",
    )))
}

fn connect(host_input: &str, password: PasswordSource<'_>, rep: &Reporter) -> Result<(SshSession, String)> {
    let (host, port) = parse_host(host_input)?;
    let label = host_label(&host, port);
    rep.check()?;
    rep.stage("Connecting to the Disc over Wi-Fi");
    rep.log(format!("ssh root@{label}"));
    let ssh = SshSession::connect(&host, port, password, rep)?;
    Ok((ssh, label))
}

pub fn export_preset_pack_over_ssh(
    host_input: &str,
    password: PasswordSource<'_>,
    name: &str,
    author: &str,
    description: &str,
    out_path: &Path,
    rep: &Reporter,
) -> Result<PresetPack> {
    validate_local_pack_path(out_path)?;
    let _awake = power::keep_awake();
    let (mut ssh, _) = connect(host_input, password, rep)?;
    export_preset_pack_with_shell(&mut ssh, name, author, description, out_path, rep)
}

pub fn preview_preset_pack_over_ssh(
    host_input: &str,
    password: PasswordSource<'_>,
    pack: &PresetPack,
    rep: &Reporter,
) -> Result<PackPreview> {
    validate_pack(pack)?;
    let _awake = power::keep_awake();
    let (mut ssh, _) = connect(host_input, password, rep)?;
    preview_preset_pack_with_shell(&mut ssh, pack, rep)
}

pub fn apply_preset_pack_over_ssh(
    host_input: &str,
    password: PasswordSource<'_>,
    pack: &PresetPack,
    device_label: Option<&str>,
    backup_before_apply: bool,
    rep: &Reporter,
) -> Result<ApplySummary> {
    validate_pack(pack)?;
    let _awake = power::keep_awake();
    let backup_dir = if backup_before_apply {
        let root = cache::data_dir()?.join("settings-backups");
        Some(new_pack_backup_dir(&root)?)
    } else {
        None
    };
    let (mut ssh, label) = connect(host_input, password, rep)?;
    apply_preset_pack_with_shell(
        &mut ssh,
        pack,
        &label,
        device_label,
        backup_dir.as_deref(),
        rep,
    )
}

pub fn rollback_preset_pack_over_ssh(
    host_input: &str,
    password: PasswordSource<'_>,
    backup_dir: &Path,
    previous_sky: Option<&str>,
    rep: &Reporter,
) -> Result<String> {
    if let Some(sky) = previous_sky {
        let _ = validate_sky_preset_id(sky)?;
    }
    let _awake = power::keep_awake();
    let (mut ssh, label) = connect(host_input, password, rep)?;
    let restore = super::settings_backup::restore_settings_with_shell(&mut ssh, backup_dir, &label, rep)?;
    let mut msg = restore.describe();
    if let Some(sky) = previous_sky {
        let preset = sky_preset::apply_sky_preset_with_shell(&mut ssh, sky)?;
        msg.push_str(&format!("\n\nRestored Sky preset to {}.", preset.name));
    }
    Ok(msg)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Read;

    struct MockPresetShell {
        remote_root: PathBuf,
        live_discsys: bool,
        discfw_fail_key: Option<String>,
        commands: Vec<String>,
    }

    impl MockPresetShell {
        fn new(remote_root: PathBuf) -> Self {
            Self {
                remote_root,
                live_discsys: false,
                discfw_fail_key: None,
                commands: Vec::new(),
            }
        }

        fn map_remote(&self, remote: &str) -> PathBuf {
            let rel = remote
                .strip_prefix(REMOTE_DATA_DIR)
                .unwrap_or(remote)
                .trim_start_matches('/');
            self.remote_root.join(rel)
        }
    }

    fn parse_quoted(s: &str) -> Vec<String> {
        let mut out = Vec::new();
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
                out.push(cur);
            } else {
                let mut cur = String::new();
                while let Some(&ch) = chars.peek() {
                    if ch.is_whitespace() {
                        break;
                    }
                    cur.push(ch);
                    chars.next();
                }
                out.push(cur);
            }
        }
        out
    }

    impl RemoteShell for MockPresetShell {
        fn run(&mut self, cmd: &str, _timeout: Duration) -> Result<(String, i32)> {
            self.commands.push(cmd.to_string());
            if cmd.contains("sky.preset") {
                if cmd.contains("mktemp") {
                    let selected = sky_preset::PRESETS
                        .iter()
                        .find(|p| cmd.contains(&format!("printf '%s\\n' '{}' > \"$T\"", p.id)))
                        .expect("allowlisted sky preset");
                    fs::create_dir_all(&self.remote_root)?;
                    fs::write(self.remote_root.join("sky.preset"), format!("{}\n", selected.id))?;
                    return Ok((String::new(), 0));
                }
                let p = self.remote_root.join("sky.preset");
                if !p.is_file() {
                    return Ok((String::new(), 3));
                }
                let contents = fs::read_to_string(p)?;
                return Ok((
                    format!(
                        "{} {}",
                        contents.len(),
                        hex(&Sha256::digest(contents.as_bytes()))
                    ),
                    0,
                ));
            }
            if cmd.contains("/run/discsys.sock") {
                return Ok((if self.live_discsys { "__LIVE__\n".into() } else { String::new() }, 0));
            }
            if let Some(rest) = cmd.strip_prefix("discfw set ") {
                let toks = parse_quoted(rest);
                let k = &toks[0];
                let v = &toks[1];
                if self.discfw_fail_key.as_deref() == Some(k.as_str()) {
                    return Ok(("err msg=\"invalid value\"".into(), 1));
                }
                let settings_path = self.remote_root.join("settings");
                let existing = fs::read_to_string(&settings_path).ok();
                let mut one = BTreeMap::new();
                one.insert(k.clone(), v.clone());
                let updated = build_updated_settings_file(existing.as_deref(), &one);
                fs::create_dir_all(&self.remote_root)?;
                fs::write(settings_path, updated)?;
                return Ok(("ok\n".into(), 0));
            }
            if cmd.contains("settings") && cmd.contains("__MISSING__") {
                let p = self.remote_root.join("settings");
                if !p.exists() {
                    return Ok(("__MISSING__\n".into(), 0));
                }
                return Ok(("__EXISTS__\n".into(), 0));
            }
            if cmd.starts_with("D=") && cmd.contains("find") {
                let mut found = Vec::new();
                if self.remote_root.join("settings").is_file() {
                    found.push("settings".to_string());
                }
                return Ok((found.join("\n"), 0));
            }
            if cmd.contains("sha256sum") && cmd.contains("mv -f ") {
                let mv_part = cmd.split("mv -f ").nth(1).unwrap();
                let toks = parse_quoted(mv_part);
                let src = self.map_remote(&toks[0]);
                let dst = self.map_remote(&toks[1]);
                let bytes = fs::read(&src)?;
                let got_sha = hex(&Sha256::digest(&bytes));
                assert!(cmd.contains(&format!("'{got_sha}'")));
                fs::rename(src, dst)?;
                return Ok((String::new(), 0));
            }
            if let Some(rest) = cmd.strip_prefix("rm -f ") {
                for tok in parse_quoted(rest) {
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
        let dir = std::env::temp_dir().join(format!("discfw-pack-{tag}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    #[test]
    fn builtin_packs_all_validate_and_roundtrip() {
        let packs = builtin_packs();
        assert_eq!(packs.len(), 3);
        for pack in packs {
            validate_pack(&pack).unwrap();
            let json = pack.to_json_pretty().unwrap();
            let parsed = PresetPack::from_json_bytes(json.as_bytes()).unwrap();
            assert_eq!(parsed, pack);
        }
    }

    #[test]
    fn rejects_secrets_unknown_keys_bad_ranges_and_injection() {
        let bad_cases = [
            // Wrong schema
            r#"{"schema":"sorane-preset-pack/v2","name":"X","author":"A","settings":{"ui.brightness":"20"}}"#,
            // Unknown top-level key
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","exec":"id","settings":{"ui.brightness":"20"}}"#,
            // Secret keys
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{"net.ssh_password":"abc"}}"#,
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{"net.mpd_password":"abc"}}"#,
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{"wifi.psk":"abc"}}"#,
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{"scrobbler.session_key":"abc"}}"#,
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{"web.pin":"1234"}}"#,
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{"ota.channel":"nightly"}}"#,
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{"battery.temp_max":"60"}}"#,
            // Unknown setting key
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{"ui.unknown":"1"}}"#,
            // Out-of-range integer
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{"ui.brightness":"99"}}"#,
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{"ui.brightness":"0"}}"#,
            // Invalid enum
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{"ui.theme":"sd:../../etc"}}"#,
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{"audio.filter":"magic"}}"#,
            // Invalid bool
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{"audio.dre":"yes"}}"#,
            // Shell metacharacters & traversal
            r#"{"schema":"sorane-preset-pack/v1","name":"X;id","author":"A","settings":{"ui.brightness":"20"}}"#,
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"../A","settings":{"ui.brightness":"20"}}"#,
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","sky_preset":"default';reboot","settings":{}}"#,
            // Non-string setting value
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{"ui.brightness":20}}"#,
            // Empty settings & no sky_preset
            r#"{"schema":"sorane-preset-pack/v1","name":"X","author":"A","settings":{}}"#,
        ];

        for raw in bad_cases {
            assert!(
                parse_and_validate_pack_bytes(raw.as_bytes()).is_err(),
                "expected rejection for: {raw}"
            );
        }

        // Oversized pack (> 256 KiB)
        let big = vec![b' '; MAX_PACK_BYTES + 1];
        assert!(parse_and_validate_pack_bytes(&big).is_err());

        // Path traversal on local file paths
        assert!(validate_local_pack_path(Path::new("../escape.sorane-pack")).is_err());
    }

    #[test]
    fn export_never_leaks_secrets_and_preview_apply_preserves_device_secrets() {
        let dir = temp_dir("roundtrip");
        let remote = dir.join("remote");
        let backup_dir = dir.join("backup");
        let export_path = dir.join("exported.sorane-pack");

        fs::create_dir_all(&remote).unwrap();
        fs::write(
            remote.join("settings"),
            "ui.theme=discfw-dark\nui.brightness=15\nnet.ssh_password=keepsecret\nnet.mpd_password=mpdkeep\n",
        )
        .unwrap();
        fs::write(remote.join("sky.preset"), "default\n").unwrap();

        let mut shell = MockPresetShell::new(remote.clone());
        let rep = Reporter::new(|_| {});

        let exported = export_preset_pack_with_shell(
            &mut shell,
            "My Setup",
            "Tester",
            "Clean export test",
            &export_path,
            &rep,
        )
        .unwrap();
        let exported_text = fs::read_to_string(&export_path).unwrap();
        assert!(!exported_text.contains("keepsecret"));
        assert!(!exported_text.contains("mpdkeep"));
        assert!(!exported_text.contains("net.ssh_password"));
        assert!(!exported_text.contains("net.mpd_password"));
        assert_eq!(exported.settings.get("ui.theme").map(String::as_str), Some("discfw-dark"));
        assert_eq!(exported.settings.get("ui.brightness").map(String::as_str), Some("15"));
        assert_eq!(exported.sky_preset.as_deref(), Some("default"));

        // Import & preview Tokyo Dusk Minimal against current state
        let pack = builtin_packs().into_iter().next().unwrap();
        let preview = preview_preset_pack_with_shell(&mut shell, &pack, &rep).unwrap();
        assert!(preview.changed_count() > 0);
        assert!(!preview.sky_unchanged);

        // Apply with pre-apply backup (atomic file path)
        let summary = apply_preset_pack_with_shell(
            &mut shell,
            &pack,
            "snowsky-disk-a4c2.local",
            None,
            Some(&backup_dir),
            &rep,
        )
        .unwrap();
        assert_eq!(summary.failed_count, 0);
        assert!(summary.applied_count > 0);
        assert!(backup_dir.join("manifest.json").is_file());

        // Device secrets were preserved untouched on the Disc
        let remote_settings = fs::read_to_string(remote.join("settings")).unwrap();
        assert!(remote_settings.contains("net.ssh_password=keepsecret"));
        assert!(remote_settings.contains("net.mpd_password=mpdkeep"));
        assert!(remote_settings.contains("ui.theme=opensky-dark"));
        assert_eq!(fs::read_to_string(remote.join("sky.preset")).unwrap(), "tokyo-dusk\n");

        // Re-applying same pack skips everything
        let second = apply_preset_pack_with_shell(
            &mut shell,
            &pack,
            "snowsky-disk-a4c2.local",
            None,
            None,
            &rep,
        )
        .unwrap();
        assert_eq!(second.applied_count, 0);
        assert_eq!(second.failed_count, 0);
        assert!(second.skipped_count > 0);

        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn live_discsys_apply_reports_partial_outcomes_explicitly() {
        let dir = temp_dir("partial");
        let remote = dir.join("remote");
        fs::create_dir_all(&remote).unwrap();
        fs::write(remote.join("settings"), "ui.brightness=30\n").unwrap();

        let mut shell = MockPresetShell::new(remote.clone());
        shell.live_discsys = true;
        shell.discfw_fail_key = Some("audio.filter".into());

        let mut settings = BTreeMap::new();
        settings.insert("ui.brightness".into(), "20".into());
        settings.insert("audio.filter".into(), "nos".into());
        settings.insert("ui.theme".into(), "opensky".into()); // already default -> skipped

        let pack = PresetPack {
            schema: PACK_SCHEMA_V1.into(),
            name: "Partial Test".into(),
            author: "Tester".into(),
            description: String::new(),
            created_at: None,
            sky_preset: None,
            settings,
        };
        let rep = Reporter::new(|_| {});
        let summary = apply_preset_pack_with_shell(
            &mut shell,
            &pack,
            "192.168.1.42",
            None,
            None,
            &rep,
        )
        .unwrap();
        assert_eq!(summary.outcome_status(), "PARTIAL");
        assert_eq!(summary.applied_count, 1);
        assert_eq!(summary.skipped_count, 1);
        assert_eq!(summary.failed_count, 1);

        let _ = fs::remove_dir_all(&dir);
    }
}
