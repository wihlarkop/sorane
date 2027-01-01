//! Shared safety checks and device helpers for updating a player that runs discfw.

use std::time::Duration;

use crate::image::{Flavor, Image};
use crate::{Error, Result};

pub const BOOT_DIR: &str = "/usr/data/discfw/boot";
pub const SHORT: Duration = Duration::from_secs(20);

pub trait Target {
    fn run(&mut self, cmd: &str, timeout: Duration) -> Result<(String, i32)>;
    fn ok(&mut self, cmd: &str, timeout: Duration) -> Result<String>;
    fn err(&self, msg: String) -> Error;
}

pub fn validate_image(img: &Image) -> Result<Vec<u8>> {
    if !matches!(img.flavor, Flavor::Discfw { .. }) {
        return Err(Error::Image("update installs compatible firmware images only; use a full write for the stock firmware".into()));
    }
    if !img.has_discflash {
        return Err(Error::Image("this image has no /usr/sbin/discflash; use a full write".into()));
    }
    img.load_used()
}

pub fn check_release(t: &mut impl Target, candidate: Option<u64>, target_name: &str) -> Result<String> {
    let running = t.ok("cat /etc/discfw-release", SHORT)?;
    let first = running.lines().next().unwrap_or("");
    if !first.starts_with("discfw ") {
        return Err(t.err(format!("{target_name} is not a compatible firmware player ({})", running.trim())));
    }
    let installed = crate::image::release_seq(&running)?
        .ok_or_else(|| t.err("player release has no sequence; cannot verify rollback protection".into()))?;
    let candidate = candidate
        .ok_or_else(|| Error::Image("image has no release sequence; cannot verify rollback protection".into()))?;
    if candidate < installed {
        return Err(Error::Image(format!(
            "downgrade refused: image sequence {candidate} is lower than player sequence {installed}"
        )));
    }
    Ok(format!("{first} (sequence {installed})"))
}

pub fn ready(t: &mut impl Target, sha: &str) -> Result<bool> {
    let (out, rc) = t.run(
        &format!("discflash -n {BOOT_DIR}/rootfs.sqfs > /dev/null 2>&1 && sha256sum {BOOT_DIR}/rootfs.sqfs"),
        SHORT,
    )?;
    Ok(rc == 0 && out.lines().any(|l| l.starts_with(&format!("{sha} "))))
}

pub fn boot_id(t: &mut impl Target) -> Result<String> {
    Ok(t.ok("cat /proc/sys/kernel/random/boot_id", SHORT)?.trim().to_string())
}

pub fn check_writable_and_prepare(t: &mut impl Target) -> Result<()> {
    if t.run(&format!("grep -q ' /usr/data ubifs' /proc/mounts && mkdir -p {BOOT_DIR} && echo ok"), SHORT)?.0 != "ok" {
        return Err(t.err("the player has no writable /usr/data".into()));
    }
    Ok(())
}

pub fn prepare_boot_dir(t: &mut impl Target, data_len: usize) -> Result<()> {
    let state = t.ok(
        &format!("if command -v flock > /dev/null && ! {{ flock -n {BOOT_DIR}/.lock true && flock -n -s /run/discflash.lock true; }}; then echo busy; else echo free; fi"),
        SHORT,
    )?;
    if state.trim() != "free" {
        return Err(t.err("the player is downloading or writing an update; try again when it ends".into()));
    }
    t.ok(
        &format!("rm -f {BOOT_DIR}/try {BOOT_DIR}/rootfs.sqfs {BOOT_DIR}/rootfs.sqfs.new {BOOT_DIR}/ota {BOOT_DIR}/ota.part {BOOT_DIR}/ota.new"),
        SHORT,
    )?;
    let out = t.ok("df -k /usr/data | tail -1", SHORT)?;
    let free: u64 = out
        .split_whitespace()
        .nth(3)
        .and_then(|v| v.parse().ok())
        .ok_or_else(|| t.err(format!("cannot read free space on /usr/data: {out}")))?;
    let need = data_len as u64 / 1024 + 2048;
    if free < need {
        return Err(t.err(format!("/usr/data has {} MiB free, the image needs {} MiB", free / 1024, need / 1024)));
    }
    Ok(())
}

pub fn arm_trial_boot(t: &mut impl Target) -> Result<()> {
    t.ok(&format!("touch {BOOT_DIR}/try && sync"), SHORT)?;
    Ok(())
}

pub fn clean_after_discflash(t: &mut impl Target) -> Result<()> {
    t.ok(
        &format!("rm -f {BOOT_DIR}/try {BOOT_DIR}/rootfs.sqfs {BOOT_DIR}/rootfs.sqfs.new {BOOT_DIR}/ota"),
        SHORT,
    )?;
    Ok(())
}

pub fn discflash_summary(out: &str) -> String {
    out.lines().find(|l| l.starts_with("rootfs:")).unwrap_or("").to_string()
}
