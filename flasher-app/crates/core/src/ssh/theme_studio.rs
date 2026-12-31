//! Sorane SD theme authoring. Keep the file schema and defaults in sync with
//! src/sorane/theme_file.c and the discFW Dark preset in src/sorane/theme.c.

use std::fmt::{self, Write as _};
use std::fs::{self, Metadata, OpenOptions};
use std::io::{Read, Write as _};
use std::path::Path;
use std::time::Duration;

use super::client::SshSession;
use super::{RemoteShell, host_label, parse_host, posix_shell_quote};
use crate::{Error, Reporter, Result, sha256_hex};

pub const MAX_THEME_BYTES: usize = 4096;
pub const SD_THEME_DIR: &str = "/media/sd/.discfw/themes";
const TIMEOUT: Duration = Duration::from_secs(20);
const MIN_CONTRAST: f64 = 4.5;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Rgb(pub [u8; 3]);

const fn rgb(hex: u32) -> Rgb {
    Rgb([(hex >> 16) as u8, (hex >> 8) as u8, hex as u8])
}

impl Rgb {
    pub fn parse(value: &str) -> Result<Self> {
        let hex = value.strip_prefix('#').filter(|s| {
            s.len() == 6 && s.bytes().all(|b| b.is_ascii_hexdigit())
        });
        hex.and_then(|s| u32::from_str_radix(s, 16).ok())
            .map(rgb)
            .ok_or_else(|| Error::Image("Expected a color in #RRGGBB form.".into()))
    }
}

impl fmt::Display for Rgb {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let [r, g, b] = self.0;
        write!(f, "#{r:02X}{g:02X}{b:02X}")
    }
}

// Use one list per field type for defaults, file I/O, and editor ordering.
macro_rules! theme_schema {
    (
        colors { $($color:ident: $hex:literal),+ $(,)? }
        flags { $($flag:ident: $enabled:literal),+ $(,)? }
        geometry { $($number:ident: $default:literal),+ $(,)? }
    ) => {
        #[derive(Clone, Copy, Debug, PartialEq, Eq)]
        pub struct ThemeTokens {
            $(pub $color: Rgb,)+
            $(pub $flag: bool,)+
            $(pub $number: i32,)+
        }

        pub const COLOR_KEYS: &[&str] = &[$(stringify!($color)),+];
        pub const GEOMETRY_KEYS: &[&str] = &[$(stringify!($number)),+];

        const DISCFW_DARK: ThemeTokens = ThemeTokens {
            $($color: rgb($hex),)+
            $($flag: $enabled,)+
            $($number: $default,)+
        };

        impl ThemeTokens {
            pub fn colors(&self) -> [Rgb; COLOR_KEYS.len()] {
                [$(self.$color),+]
            }

            pub fn geometry(&self) -> [i32; GEOMETRY_KEYS.len()] {
                [$(self.$number),+]
            }

            pub fn set_field(&mut self, key: &str, value: &str) -> Result<()> {
                match key {
                    $(stringify!($color) => self.$color = Rgb::parse(value)?,)+
                    $(stringify!($flag) => self.$flag = value.parse()
                        .map_err(|_| Error::Image("Expected true or false.".into()))?,)+
                    $(stringify!($number) => self.$number = value.parse()
                        .map_err(|_| Error::Image("Expected a signed 32-bit decimal integer.".into()))?,)+
                    _ => return Err(Error::Image(format!("Unknown theme key {key:?}."))),
                }
                Ok(())
            }

            fn write_fields(&self, out: &mut String) {
                $(writeln!(out, "{}={}", stringify!($color), self.$color).unwrap();)+
                $(writeln!(out, "{}={}", stringify!($flag), self.$flag).unwrap();)+
                $(writeln!(out, "{}={}", stringify!($number), self.$number).unwrap();)+
            }
        }
    };
}

theme_schema! {
    colors {
        bg: 0x000000, bg_grad_top: 0x000000,
        surface: 0x1A1A1A, surface_alt: 0x262626, border: 0x383838,
        text_primary: 0xFFFFFF, text_muted: 0x9A9A9A, text_faint: 0x6A6A6A,
        accent: 0x009688, accent_soft: 0x143D39, on_accent: 0x000000,
        danger: 0xF44336, warning: 0xFFC107, ok: 0x4CAF50,
    }
    flags { is_dark: true, allow_accent_override: true }
    geometry {
        radius_compact: 12, radius_card: 18, radius_pill: 999,
        space_xs: 4, space_sm: 8, space_md: 12, space_lg: 16, space_xl: 24,
        font_xs: 13, font_sm: 16, font_md: 19, font_lg: 23,
        font_title: 22, font_clock: 72,
        screen_w: 360, screen_h: 360, screen_cx: 180, screen_cy: 180, screen_radius: 180,
        safe_margin: 10, min_touch_px: 44,
        ring_radius: 175, ring_stroke: 6, ring_start_deg: 127, ring_end_deg: 413,
    }
}

pub struct Starter {
    pub id: &'static str,
    pub name: &'static str,
    pub tokens: ThemeTokens,
}

const OPEN_SKY_GEOMETRY: ThemeTokens = ThemeTokens {
    radius_card: 22, font_sm: 14, font_md: 16, font_lg: 20,
    ring_radius: 166, ring_stroke: 3,
    ..DISCFW_DARK
};

pub const STARTERS: &[Starter] = &[
    Starter { id: "discfw-dark", name: "discFW Dark", tokens: DISCFW_DARK },
    Starter {
        id: "opensky-light", name: "Open Sky Light",
        tokens: ThemeTokens {
            bg: rgb(0xF8FCFF), bg_grad_top: rgb(0x08649E),
            surface: rgb(0xFFFFFF), surface_alt: rgb(0xEAF6FC), border: rgb(0xB7D7E8),
            text_primary: rgb(0x082E51), text_muted: rgb(0x315B78), text_faint: rgb(0x5E7E95),
            accent: rgb(0x06628E), accent_soft: rgb(0xD3EAF5), on_accent: rgb(0xFFFFFF),
            danger: rgb(0xC4121E), warning: rgb(0xA93C00), ok: rgb(0x1B7A34),
            is_dark: false,
            ..OPEN_SKY_GEOMETRY
        },
    },
    Starter {
        id: "opensky-dark", name: "Open Sky Dark",
        tokens: ThemeTokens {
            bg: rgb(0x1C5278), bg_grad_top: rgb(0x071B42),
            surface: rgb(0x103C60), surface_alt: rgb(0x17476B), border: rgb(0x43718D),
            text_primary: rgb(0xF1FAFF), text_muted: rgb(0xA2C6D7), text_faint: rgb(0x7BA3B8),
            accent: rgb(0x51CEE3), accent_soft: rgb(0x2B6384), on_accent: rgb(0x071B42),
            danger: rgb(0xFF6D65), warning: rgb(0xFF716E), ok: rgb(0x34C759),
            ..OPEN_SKY_GEOMETRY
        },
    },
    Starter {
        id: "lagoon", name: "Lagoon",
        tokens: ThemeTokens {
            bg: rgb(0x071A20), bg_grad_top: rgb(0x071A20),
            surface: rgb(0x102A30), surface_alt: rgb(0x17343A), border: rgb(0x3D6B70),
            text_primary: rgb(0xFFFFFF), text_muted: rgb(0xD7E9E7), text_faint: rgb(0xBBD4D1),
            accent: rgb(0x74E1C3), accent_soft: rgb(0x214E49), on_accent: rgb(0x06251E),
            danger: rgb(0xFF8B91), warning: rgb(0xFFD178), ok: rgb(0x83E6B3),
            ..DISCFW_DARK
        },
    },
    Starter {
        id: "paper-plum", name: "Paper Plum",
        tokens: ThemeTokens {
            bg: rgb(0xFAF4EE), bg_grad_top: rgb(0xE8D9E7),
            surface: rgb(0xFFF9F4), surface_alt: rgb(0xF1E6EB), border: rgb(0xC6A9BC),
            text_primary: rgb(0x312439), text_muted: rgb(0x574459), text_faint: rgb(0x624C60),
            accent: rgb(0x704265), accent_soft: rgb(0xE7D3E1), on_accent: rgb(0xFFF9F4),
            danger: rgb(0xA82C43), warning: rgb(0x845110), ok: rgb(0x2E674C),
            is_dark: false, allow_accent_override: false,
            ..DISCFW_DARK
        },
    },
];

pub fn relative_luminance(Rgb([r, g, b]): Rgb) -> f64 {
    fn linear(channel: u8) -> f64 {
        let value = f64::from(channel) / 255.0;
        // Matches firmware. The old 0.03928 breakpoint gives identical results for RGB8.
        if value <= 0.04045 { value / 12.92 } else { ((value + 0.055) / 1.055).powf(2.4) }
    }
    0.2126 * linear(r) + 0.7152 * linear(g) + 0.0722 * linear(b)
}

pub fn contrast_ratio(fg: Rgb, bg: Rgb) -> f64 {
    let a = relative_luminance(fg);
    let b = relative_luminance(bg);
    (a.max(b) + 0.05) / (a.min(b) + 0.05)
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ContrastGrade {
    Pass,
    Warn,
    Fail,
}

pub struct ContrastCheck {
    pub foreground: &'static str,
    pub background: &'static str,
    pub ratio: f64,
}

impl ContrastCheck {
    pub fn grade(&self) -> ContrastGrade {
        if self.ratio >= MIN_CONTRAST {
            ContrastGrade::Pass
        } else if self.ratio >= 3.0 {
            ContrastGrade::Warn
        } else {
            ContrastGrade::Fail
        }
    }
}

impl ThemeTokens {
    pub fn contrast_checks(&self) -> impl Iterator<Item = ContrastCheck> {
        let backgrounds = [
            ("bg", self.bg), ("bg_grad_top", self.bg_grad_top),
            ("surface", self.surface), ("surface_alt", self.surface_alt),
        ];
        [
            ("text_primary", self.text_primary), ("text_muted", self.text_muted),
            ("text_faint", self.text_faint),
        ]
        .into_iter()
        .flat_map(move |(foreground, fg)| backgrounds.map(|(background, bg)| ContrastCheck {
            foreground, background, ratio: contrast_ratio(fg, bg),
        }))
        .chain(std::iter::once(ContrastCheck {
            foreground: "on_accent", background: "accent",
            ratio: contrast_ratio(self.on_accent, self.accent),
        }))
    }

    pub fn auto_fix_contrast(&mut self) {
        let mut backgrounds = [self.bg, self.bg_grad_top, self.surface, self.surface_alt];
        let mut text = [&mut self.text_primary, &mut self.text_muted, &mut self.text_faint];
        if text.iter().any(|fg| closest_passing_tint(**fg, &backgrounds).is_none()) {
            // Preserve the base background. Bring incompatible backgrounds onto
            // the same side of a passing text color.
            let ink = closest_passing_tint(*text[0], &[self.bg])
                .expect("black or white passes against a single background");
            for bg in &mut backgrounds[1..] {
                *bg = closest_passing_tint(*bg, &[ink]).unwrap_or(self.bg);
            }
            *text[0] = ink;
            [self.bg_grad_top, self.surface, self.surface_alt] =
                [backgrounds[1], backgrounds[2], backgrounds[3]];
        }
        for fg in text {
            // After a background adjustment, primary text is a known passing fallback.
            if let Some(repaired) = closest_passing_tint(*fg, &backgrounds) {
                *fg = repaired;
            }
        }
        // With the fallback above, at least primary text passes. A tint of a
        // different foreground may still miss that interior luminance interval.
        for fg in [&mut self.text_muted, &mut self.text_faint] {
            if backgrounds.iter().any(|&bg| contrast_ratio(*fg, bg) < MIN_CONTRAST) {
                *fg = self.text_primary;
            }
        }
        self.on_accent = closest_passing_tint(self.on_accent, &[self.accent])
            .expect("black or white passes against a single background");
    }

    fn validate_contrast(&self) -> Result<()> {
        if let Some(check) = self.contrast_checks().find(|c| c.grade() != ContrastGrade::Pass) {
            return Err(Error::Image(format!(
                "{} on {} has {:.2}:1 contrast. The Disc requires 4.5:1 for every pair.",
                check.foreground, check.background, check.ratio
            )));
        }
        Ok(())
    }
}

fn closest_passing_tint(fg: Rgb, backgrounds: &[Rgb]) -> Option<Rgb> {
    let passes = |color| backgrounds.iter().all(|&bg| contrast_ratio(color, bg) >= MIN_CONTRAST);
    let tint = |end: u16, step: u16| {
        Rgb(fg.0.map(|ch| ((u16::from(ch) * (255 - step) + end * step + 127) / 255) as u8))
    };
    if passes(fg) {
        return Some(fg);
    }
    (1..=255).find_map(|step| [tint(0, step), tint(255, step)].into_iter().find(|&c| passes(c)))
}

pub fn validate_id(id: &str) -> Result<()> {
    if !(1..=32).contains(&id.len()) || !id.bytes().all(|c| {
        c.is_ascii_lowercase() || c.is_ascii_digit() || matches!(c, b'_' | b'-')
    }) {
        return Err(Error::Image("Theme ID must be 1–32 lowercase ASCII letters, digits, underscores, or hyphens.".into()));
    }
    Ok(())
}

const CARD_GUARD: &str = r#"
    M=/media/sd; P="$M/.discfw"; D="$P/themes";
    fail() { printf '%s\n' "$1"; exit 1; }
    for p in /media "$M" "$P" "$D"; do
        [ ! -L "$p" ] || fail "SD theme path contains a symbolic link";
    done
    MODE=$(awk '$2 == "/media/sd" {
        if ($1 ~ /^\/dev\/mmcblk0(p1)?$/ && $4 ~ /(^|,)rw(,|$)/) mode="rw";
        else if ($1 ~ /^\/dev\/mmcblk0(p1)?$/ && $4 ~ /(^|,)ro(,|$)/) mode="ro";
        else mode="";
    }
    $2 == "/media/sd/.discfw" || index($2, "/media/sd/.discfw/") == 1 { nested=1 }
    END { if (!nested) print mode }' /proc/mounts) || fail "Could not read SD mount state";
    [ -n "$MODE" ] || fail "Expected the Disc SD card mounted directly at /media/sd";
"#;

#[derive(Clone)]
pub struct UploadedTheme {
    id: String,
    digest: String,
}

impl UploadedTheme {
    pub fn id(&self) -> &str { &self.id }

    pub fn matches(&self, id: &str, tokens: &ThemeTokens) -> bool {
        self.id == id && serialize(tokens).is_ok_and(|s| sha256_hex(s.as_bytes()) == self.digest)
    }
}

fn theme_command(shell: &mut dyn RemoteShell, operation: &str, script: &str) -> Result<String> {
    match shell.run(&format!("{CARD_GUARD}\n{script}"), TIMEOUT) {
        Ok((out, 0)) => Ok(out),
        Ok((out, code)) => Err(Error::Net(format!("{operation} failed ({code}): {}", out.trim()))),
        Err(e) => Err(Error::Net(format!("{operation} could not be confirmed: {e}"))),
    }
}

fn upload_with_shell(
    shell: &mut dyn RemoteShell,
    id: &str,
    tokens: &ThemeTokens,
    rep: &Reporter,
) -> Result<UploadedTheme> {
    validate_id(id)?;
    let payload = serialize(tokens)?;
    let digest = sha256_hex(payload.as_bytes());
    let filename = posix_shell_quote(&format!("{id}.theme"))?;
    rep.check()?;
    rep.stage("Checking the Disc SD card");
    let mode = theme_command(shell, "SD card check", r#"printf '%s\n' "$MODE""#)?;
    let restore_read_only = match mode.trim() {
        "ro" => true,
        "rw" => false,
        _ => return Err(Error::Net("Unexpected SD mount state.".into())),
    };

    rep.check()?;
    rep.commit();
    let upload: Result<UploadedTheme> = (|| {
        if restore_read_only {
            theme_command(shell, "SD read-write remount", r#"
                [ "$MODE" = ro ] && mount -o remount,rw "$M" || fail "Could not remount the SD card writable"
            "#)?;
        }
        rep.stage("Uploading theme to the SD card");
        let start = format!(r#"
            F="$D"/{filename};
            [ "$MODE" = rw ] || fail "SD card is read-only";
            [ ! -L "$F" ] && {{ [ ! -e "$F" ] || [ -f "$F" ]; }} || fail "Unsafe theme destination";
            mkdir -p "$D" || fail "Could not create the SD theme folder";
            mktemp -d "$D/.theme-studio-XXXXXX" || fail "Could not stage the theme";
        "#);
        let response = theme_command(shell, "Theme staging", &start)?;
        let stage = response.trim();
        let prefix = format!("{SD_THEME_DIR}/.theme-studio-");
        if !stage.strip_prefix(&prefix).is_some_and(|suffix| {
            suffix.len() == 6 && suffix.bytes().all(|b| b.is_ascii_alphanumeric())
        }) {
            return Err(Error::Net("Unexpected SD theme staging path.".into()));
        }
        let staged_file = format!("{stage}/payload");
        let stage_arg = posix_shell_quote(stage)?;
        let file_arg = posix_shell_quote(&staged_file)?;
        let len = payload.len() as u64;
        let result: Result<UploadedTheme> = (|| {
            shell.stream_upload(
                &mut payload.as_bytes(), &staged_file, len,
                &mut |sent| { rep.progress(sent, len); Ok(()) },
            )?;
            rep.stage("Verifying the uploaded theme");
            theme_command(shell, "Theme publish", &format!(r#"
                T={file_arg}; S={stage_arg}; F="$D"/{filename};
                [ "$MODE" = rw ] && [ ! -L "$S" ] && [ -d "$S" ] && [ ! -L "$T" ] && [ -f "$T" ] ||
                    fail "Unsafe staging path or SD card is read-only";
                [ ! -L "$F" ] && {{ [ ! -e "$F" ] || [ -f "$F" ]; }} || fail "Unsafe theme destination";
                H=$(sha256sum "$T") && [ "${{H%% *}}" = '{digest}' ] || fail "Theme checksum mismatch";
                mv -fT "$T" "$F" || fail "Could not publish the theme";
            "#))?;
            Ok(UploadedTheme { id: id.to_owned(), digest })
        })();
        if let Err(error) = theme_command(shell, "Theme staging cleanup", &format!(r#"
            S={stage_arg}; T={file_arg};
            if [ -d "$S" ] && [ ! -L "$S" ]; then
                rm -f "$T" && rmdir "$S" || fail "Could not clean up the staging directory";
            fi
        "#)) {
            rep.log(error.to_string());
        }
        result
    })();

    if restore_read_only
        && let Err(restore) = theme_command(shell, "SD read-only restoration", r#"
            [ "$MODE" = ro ] || mount -o remount,ro "$M" || fail "Could not restore the SD card read-only"
        "#)
    {
        let detail = match upload {
            Ok(_) => "Theme published and verified.".to_owned(),
            Err(err) => err.to_string(),
        };
        return Err(Error::Net(format!("{detail} {restore}")));
    }
    upload
}

fn connect(host: &str, rep: &Reporter) -> Result<SshSession> {
    let (host, port) = parse_host(host)?;
    rep.check()?;
    rep.stage("Connecting to the Disc over Wi-Fi");
    rep.log(format!("ssh root@{}", host_label(&host, port)));
    SshSession::connect_key_only(&host, port, TIMEOUT).map_err(|e| {
        Error::Net(format!("Theme Studio requires an enrolled Flasher SSH key. {}", e.into_error()))
    })
}

pub fn upload_over_ssh(
    host: &str, id: &str, tokens: &ThemeTokens, rep: &Reporter,
) -> Result<UploadedTheme> {
    validate_id(id)?;
    tokens.validate_contrast()?;
    upload_with_shell(&mut connect(host, rep)?, id, tokens, rep)
}

#[derive(Clone, Copy)]
pub enum Activation {
    Applied,
    AlreadySelected,
}

fn activate_with_shell(shell: &mut dyn RemoteShell, uploaded: &UploadedTheme) -> Result<Activation> {
    let filename = posix_shell_quote(&format!("{}.theme", uploaded.id))?;
    let setting = posix_shell_quote(&format!("sd:{}", uploaded.id))?;
    let digest = &uploaded.digest;
    let status = theme_command(shell, "Theme activation", &format!(r#"
        F="$D"/{filename};
        [ ! -L "$F" ] && [ -f "$F" ] || fail "Uploaded theme is missing or unsafe";
        H=$(sha256sum "$F") && [ "${{H%% *}}" = '{digest}' ] || fail "Uploaded theme contents have changed";
        CURRENT=$(/usr/bin/discfw cfg ui.theme) || CURRENT=;
        if [ "$CURRENT" = {setting} ]; then printf 'selected\n'; exit 0; fi
        /usr/bin/discfw set ui.theme {setting} >/dev/null || fail "Disc rejected the theme selection";
        CURRENT=$(/usr/bin/discfw cfg ui.theme) && [ "$CURRENT" = {setting} ] ||
            fail "Could not verify the saved theme selection";
        printf 'applied\n';
    "#))?;
    match status.trim() {
        "applied" => Ok(Activation::Applied),
        "selected" => Ok(Activation::AlreadySelected),
        _ => Err(Error::Net("The Disc returned an unexpected activation result.".into())),
    }
}

pub fn activate_over_ssh(host: &str, uploaded: &UploadedTheme, rep: &Reporter) -> Result<Activation> {
    let mut shell = connect(host, rep)?;
    rep.check()?;
    rep.stage("Activating the theme on the Disc");
    rep.commit();
    activate_with_shell(&mut shell, uploaded)
}

fn file_id(path: &Path) -> Result<&str> {
    let id = path.file_name().and_then(|s| s.to_str())
        .and_then(|name| name.strip_suffix(".theme"))
        .ok_or_else(|| Error::Image("Expected a file named <theme-id>.theme.".into()))?;
    validate_id(id)?;
    Ok(id)
}

pub fn parse(bytes: &[u8]) -> Result<ThemeTokens> {
    if bytes.len() > MAX_THEME_BYTES {
        return Err(Error::Image("Theme file exceeds 4096 bytes.".into()));
    }
    if bytes.contains(&0) {
        return Err(Error::Image("Theme file contains NUL.".into()));
    }
    let contents = std::str::from_utf8(bytes).map_err(|_| Error::Image("Expected a UTF-8 theme file.".into()))?;
    fn trim(s: &str) -> &str {
        s.trim_matches([' ', '\t', '\n', '\r', '\x0b', '\x0c'])
    }
    let mut tokens = DISCFW_DARK;
    for (index, line) in contents.split('\n').enumerate() {
        let line = trim(line);
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let (key, value) = line.split_once('=')
            .ok_or_else(|| Error::Image(format!("Line {}: expected key=value.", index + 1)))?;
        tokens.set_field(trim(key), trim(value))
            .map_err(|e| Error::Image(format!("Line {} ({key}): {e}", index + 1)))?;
    }
    tokens.validate_contrast()?;
    Ok(tokens)
}

pub fn serialize(tokens: &ThemeTokens) -> Result<String> {
    tokens.validate_contrast()?;
    let mut contents = String::new();
    tokens.write_fields(&mut contents);
    if contents.len() > MAX_THEME_BYTES {
        return Err(Error::Image("Theme file exceeds 4096 bytes.".into()));
    }
    Ok(contents)
}

fn reject_link(meta: &Metadata) -> Result<()> {
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        const REPARSE_POINT: u32 = 0x400;
        if meta.file_attributes() & REPARSE_POINT != 0 {
            return Err(Error::Image("Theme file path contains a reparse point.".into()));
        }
    }
    if meta.file_type().is_symlink() {
        return Err(Error::Image("Theme file path contains a symbolic link.".into()));
    }
    Ok(())
}

fn reject_links(path: &Path) -> Result<()> {
    for part in path.ancestors().filter(|p| !p.as_os_str().is_empty()) {
        let meta = match fs::symlink_metadata(part) {
            Ok(meta) => meta,
            Err(e) if e.kind() == std::io::ErrorKind::NotFound && part == path => continue,
            Err(e) => return Err(e.into()),
        };
        reject_link(&meta)?;
    }
    Ok(())
}

pub fn import_file(path: &Path) -> Result<(String, ThemeTokens)> {
    let id = file_id(path)?;
    reject_links(path)?;
    let meta = fs::symlink_metadata(path)?;
    reject_link(&meta)?;
    if !meta.is_file() {
        return Err(Error::Image("Select a regular theme file.".into()));
    }
    if meta.len() > MAX_THEME_BYTES as u64 {
        return Err(Error::Image("Theme file exceeds 4096 bytes.".into()));
    }
    let mut options = OpenOptions::new();
    options.read(true);
    #[cfg(windows)]
    {
        use std::os::windows::fs::OpenOptionsExt;
        const FILE_FLAG_OPEN_REPARSE_POINT: u32 = 0x00200000;
        options.custom_flags(FILE_FLAG_OPEN_REPARSE_POINT);
    }
    let file = options.open(path)?;
    let opened = file.metadata()?;
    reject_link(&opened)?;
    if !opened.is_file() {
        return Err(Error::Image("Select a regular theme file.".into()));
    }
    reject_links(path)?;
    let mut bytes = Vec::new();
    file.take((MAX_THEME_BYTES + 1) as u64).read_to_end(&mut bytes)?;
    Ok((id.to_owned(), parse(&bytes)?))
}

pub fn export_file(path: &Path, tokens: &ThemeTokens) -> Result<()> {
    file_id(path)?;
    let contents = serialize(tokens)?;
    reject_links(path)?;
    let mut file = OpenOptions::new().write(true).create_new(true).open(path)
        .map_err(|e| Error::Image(format!("Could not create {}: {e}", path.display())))?;
    if let Err(e) = file.write_all(contents.as_bytes()).and_then(|()| file.sync_all()) {
        drop(file);
        let _ = fs::remove_file(path);
        return Err(e.into());
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn firmware_example_uses_discfw_geometry_and_round_trips() {
        let input = include_bytes!("../../../../../docs/examples/lagoon.theme");
        let theme = parse(input).unwrap();
        assert_eq!(theme, STARTERS[3].tokens);
        let bytes = serialize(&theme).unwrap();
        assert_eq!(bytes.lines().count(), COLOR_KEYS.len() + GEOMETRY_KEYS.len() + 2);
        assert!(bytes.contains("ring_end_deg=413\n"));
        assert_eq!(parse(bytes.as_bytes()).unwrap(), theme);
    }

    #[test]
    fn overrides_follow_firmware_syntax_and_defaults() {
        let input = b" # comment\r\n text_faint = #FDFDFD\r\naccent=#3456ab\naccent=#f0e0d0\n  ring_start_deg = +126 \nallow_accent_override=false";
        let theme = parse(input).unwrap();
        assert_eq!(theme.accent, rgb(0xF0E0D0));
        assert_eq!(theme.ring_start_deg, 126);
        assert_eq!(theme.ring_end_deg, 413);
        assert!(!theme.allow_accent_override);
        assert_eq!(theme.bg, DISCFW_DARK.bg);
    }

    #[test]
    fn limits_and_malformed_values_are_rejected() {
        let base = b"text_faint=#FFFFFF\n#";
        let mut bytes = base.to_vec();
        bytes.resize(MAX_THEME_BYTES, b' ');
        assert!(parse(&bytes).is_ok());
        bytes.push(b' ');
        assert!(parse(&bytes).is_err());
        for invalid in [
            "text_faint=#FFF", "text_faint=#-12345", "bg=#12345Z", "bg=000000",
            "bg=#000000 # extra", "is_dark=1", "ring_stroke=2147483648",
            "title=custom", "bogus", "# contains \0",
        ] {
            let contents = format!("text_faint=#FFFFFF\n{invalid}");
            assert!(parse(contents.as_bytes()).is_err(), "{invalid:?}");
        }
        // Unmodified discFW defaults fail several faint-text pairs.
        assert!(parse(b"# defaults alone").is_err());
    }

    #[test]
    fn filenames_only_allow_safe_lowercase_ids_and_theme_extension() {
        for valid in ["lagoon", "a", "blue-hour_2", "0123456789abcdefghijklmnopqrstuv"] {
            assert!(validate_id(valid).is_ok());
        }
        for invalid in ["", ".", "..", "Lagoon", "path/other", "a\\b", "a;reboot", "a\nb", "a b",
            "a$PWD", "abcdefghijklmnopqrstuvwxyz1234567"] {
            assert!(validate_id(invalid).is_err(), "{invalid:?}");
        }
        assert_eq!(file_id(Path::new("lagoon.theme")).unwrap(), "lagoon");
        for invalid in ["lagoon.sorane-theme", "lagoon.THEME", "lagoon.theme.exe"] {
            assert!(file_id(Path::new(invalid)).is_err());
        }
    }

    #[test]
    fn local_files_round_trip_without_replacing_existing_files() {
        let nonce = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH)
            .unwrap().as_nanos();
        let dir = std::env::temp_dir().canonicalize().unwrap()
            .join(format!("sorane-theme-{}-{nonce}", std::process::id()));
        fs::create_dir(&dir).unwrap();
        let path = dir.join("lagoon.theme");
        let tokens = STARTERS[3].tokens;
        export_file(&path, &tokens).unwrap();
        assert!(export_file(&path, &STARTERS[4].tokens).is_err());
        assert_eq!(import_file(&path).unwrap(), ("lagoon".to_owned(), tokens));
        #[cfg(unix)]
        {
            let link = dir.join("linked.theme");
            std::os::unix::fs::symlink(&path, &link).unwrap();
            assert!(import_file(&link).is_err());
            assert!(export_file(&link, &tokens).is_err());
            fs::remove_file(link).unwrap();
        }
        fs::remove_file(path).unwrap();
        fs::remove_dir(dir).unwrap();
    }

    #[test]
    fn contrast_thresholds_cover_all_firmware_pairs() {
        assert!((contrast_ratio(rgb(0), rgb(0xFFFFFF)) - 21.0).abs() < 1e-12);
        assert_eq!(contrast_ratio(rgb(0x123456), rgb(0x123456)), 1.0);
        let background = rgb(0xFFFFFF);
        let grade = |color| ContrastCheck {
            foreground: "text_primary", background: "bg", ratio: contrast_ratio(rgb(color), background),
        }.grade();
        assert_eq!(grade(0x767676), ContrastGrade::Pass);
        assert_eq!(grade(0x777777), ContrastGrade::Warn);
        assert_eq!(grade(0xAAAAAA), ContrastGrade::Fail);
        assert_eq!(DISCFW_DARK.contrast_checks().count(), 13);
        assert!(serialize(&ThemeTokens { on_accent: rgb(0x74E1C3), ..STARTERS[3].tokens }).is_err());
        assert!(serialize(&ThemeTokens { bg_grad_top: rgb(0xBBD4D1), ..STARTERS[3].tokens }).is_err());
    }

    #[test]
    fn auto_fix_repairs_starters_and_preserves_valid_palettes() {
        for starter in STARTERS {
            let mut tokens = starter.tokens;
            let already_passes = serialize(&tokens).is_ok();
            tokens.auto_fix_contrast();
            assert!(serialize(&tokens).is_ok(), "{}", starter.id);
            assert_eq!(tokens.bg, starter.tokens.bg);
            assert_eq!(tokens.accent, starter.tokens.accent);
            assert_eq!(tokens.geometry(), starter.tokens.geometry());
            if already_passes {
                assert_eq!(tokens, starter.tokens);
            }
        }
        let mut mixed = ThemeTokens { bg_grad_top: rgb(0xFFFFFF), ..DISCFW_DARK };
        mixed.auto_fix_contrast();
        assert!(serialize(&mixed).is_ok());
    }

    #[derive(Default)]
    struct MockShell {
        commands: Vec<String>,
        payload: Vec<u8>,
        bad_digest: bool,
    }

    impl RemoteShell for MockShell {
        fn run(&mut self, command: &str, _: Duration) -> Result<(String, i32)> {
            self.commands.push(command.to_owned());
            assert!(command.contains("/proc/mounts"));
            let out = if command.contains("mktemp") {
                assert!(command.contains(r#"F="$D"/'lagoon.theme'"#));
                format!("{SD_THEME_DIR}/.theme-studio-a3b2cd")
            } else if command.contains("mv -fT") {
                let hash = sha256_hex(&self.payload);
                assert!(command.contains(&hash));
                assert!(command.find("sha256sum") < command.find("mv -fT"));
                if self.bad_digest {
                    return Ok(("Theme checksum mismatch".into(), 1));
                }
                String::new()
            } else if command.contains("discfw set") {
                let hash = sha256_hex(&self.payload);
                assert!(command.contains(&hash));
                assert!(command.contains("discfw set ui.theme 'sd:lagoon'"));
                assert!(command.find("sha256sum") < command.find("discfw set"));
                "applied".into()
            } else if command.contains(r#"printf '%s\n' "$MODE""#) {
                "ro".into()
            } else {
                String::new()
            };
            Ok((out, 0))
        }

        fn stream_upload(
            &mut self, reader: &mut dyn Read, path: &str, size: u64,
            progress: &mut dyn FnMut(u64) -> Result<()>,
        ) -> Result<()> {
            assert_eq!(path, format!("{SD_THEME_DIR}/.theme-studio-a3b2cd/payload"));
            let read = reader.read_to_end(&mut self.payload)?;
            assert_eq!(read as u64, size);
            progress(size)
        }

        fn download_bytes(&mut self, _: &str, _: Duration) -> Result<Vec<u8>> {
            panic!("unexpected download")
        }
    }

    #[test]
    fn upload_verifies_bytes_and_activation_is_separate() {
        let mut shell = MockShell::default();
        let tokens = STARTERS[3].tokens;
        let rep = Reporter::new(|_| {});
        let uploaded = upload_with_shell(&mut shell, "lagoon", &tokens, &rep).unwrap();
        assert_eq!(parse(&shell.payload).unwrap(), tokens);
        assert!(uploaded.matches("lagoon", &tokens));
        assert!(!uploaded.matches("elsewhere", &tokens));
        assert!(shell.commands.last().unwrap().contains("remount,ro"));
        assert!(!shell.commands.iter().any(|cmd| cmd.contains("discfw set")));
        assert!(matches!(activate_with_shell(&mut shell, &uploaded), Ok(Activation::Applied)));
    }

    #[test]
    fn invalid_id_avoids_ssh_and_checksum_failure_restores_mount() {
        let mut shell = MockShell { bad_digest: true, ..MockShell::default() };
        let tokens = STARTERS[3].tokens;
        let rep = Reporter::new(|_| {});
        assert!(upload_with_shell(&mut shell, "../lagoon", &tokens, &rep).is_err());
        assert!(shell.commands.is_empty());
        assert!(upload_with_shell(&mut shell, "lagoon", &tokens, &rep).is_err());
        assert!(shell.commands.iter().any(|cmd| cmd.contains("rmdir")));
        assert!(shell.commands.last().unwrap().contains("remount,ro"));
    }
}
