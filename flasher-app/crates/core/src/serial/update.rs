//! Update a player that runs discfw: trial-boot the new image from /usr/data, then let its `discflash` write the
//! NAND blocks that differ.

use std::time::{Duration, Instant};

use super::console::{Console, find_ports};
use crate::image::Image;
use crate::update::{
    self, BOOT_DIR, SHORT, Target, arm_trial_boot, boot_id, check_release, check_writable_and_prepare,
    clean_after_discflash, discflash_summary, prepare_boot_dir, ready, validate_image,
};
use crate::{Error, Reporter, Result};

impl Target for Console {
    fn run(&mut self, cmd: &str, timeout: Duration) -> Result<(String, i32)> {
        Console::run(self, cmd, timeout)
    }

    fn ok(&mut self, cmd: &str, timeout: Duration) -> Result<String> {
        Console::ok(self, cmd, timeout)
    }

    fn err(&self, msg: String) -> Error {
        Error::Serial(msg)
    }
}

pub fn port(explicit: Option<&str>) -> Result<String> {
    if let Some(p) = explicit {
        return Ok(p.to_string());
    }
    let ports = find_ports();
    match ports.len() {
        0 => Err(Error::Serial(
            "no compatible player on USB: connect it while it runs Sorane in Player mode (USB DAC mode has no console)".into(),
        )),
        1 => Ok(ports[0].name.clone()),
        _ => Err(Error::Serial(format!(
            "several compatible players connected ({}); pick one",
            ports.iter().map(|p| p.name.as_str()).collect::<Vec<_>>().join(", ")
        ))),
    }
}

/// Waits for the console to come back after a reboot into the trial image.
fn reconnect(name_hint: &str, old_boot: &str, sha: &str, rep: &Reporter) -> Result<Console> {
    let end = Instant::now() + Duration::from_secs(180);
    let mut booted: Option<Instant> = None;
    std::thread::sleep(Duration::from_secs(5));
    while Instant::now() < end {
        let ports = find_ports();
        let name = ports.iter().find(|p| p.name == name_hint).or(ports.first()).map(|p| p.name.clone());
        if let Some(name) = name
            && let Ok(mut c) = Console::open(&name)
            && let Ok(id) = boot_id(&mut c)
            && id != old_boot
        {
            if ready(&mut c, sha)? {
                return Ok(c);
            }
            if booted.get_or_insert_with(Instant::now).elapsed() > Duration::from_secs(30) {
                return Err(Error::Device {
                    msg: "the player restarted from its NAND image, not the new one; the new image may not boot".into(),
                    written: false,
                });
            }
        }
        rep.check()?;
        std::thread::sleep(Duration::from_secs(2));
    }
    Err(Error::Device { msg: "the player did not come back within 180 s".into(), written: false })
}

pub fn update(img: &Image, explicit_port: Option<&str>, rep: &Reporter) -> Result<String> {
    let data = validate_image(img)?;
    let name = port(explicit_port)?;
    rep.stage("Connecting to the player");
    rep.log(format!("console {name}"));
    let mut c = Console::open(&name)?;
    let desc = check_release(&mut c, img.seq, &name)?;
    rep.log(format!("player runs {desc}"));
    check_writable_and_prepare(&mut c)?;
    if ready(&mut c, &img.sha256)? {
        rep.log("the player already runs this image as a trial boot");
    } else {
        rep.check()?;
        prepare_boot_dir(&mut c, data.len())?;
        let old = boot_id(&mut c)?;
        rep.stage("Copying the image to the player");
        c.push(&data, &format!("{BOOT_DIR}/rootfs.sqfs"), rep)?;
        rep.check()?;
        arm_trial_boot(&mut c)?;
        rep.stage("Restarting into the new image");
        let (out, _) = update::Target::run(
            &mut c,
            "cp /usr/sbin/discreset /tmp/discreset && chmod +x /tmp/discreset && setsid sh -c '/etc/init.d/rcK > /dev/null 2>&1; sync; /tmp/discreset' < /dev/null > /dev/null 2>&1 & echo fired",
            SHORT,
        )?;
        if !out.contains("fired") {
            return Err(Error::Serial(format!("could not restart the player: {out}")));
        }
        drop(c);
        c = reconnect(&name, &old, &img.sha256, rep)?;
        rep.log(format!("trial boot: {}", update::Target::ok(&mut c, "head -1 /etc/discfw-release", SHORT)?.trim()));
    }
    rep.stage("Writing the NAND (discflash)");
    rep.commit();
    let (out, rc) = update::Target::run(&mut c, &format!("discflash {BOOT_DIR}/rootfs.sqfs 2>&1"), Duration::from_secs(600)).map_err(|e| Error::Device {
        msg: format!("{e}; discflash may still be writing: wait, then run the update again before restarting the player"),
        written: true,
    })?;
    for l in out.lines() {
        rep.log(l);
    }
    if rc != 0 {
        return Err(Error::Device { msg: format!("discflash failed: {}", out.lines().last().unwrap_or("")), written: true });
    }
    clean_after_discflash(&mut c)?;
    Ok(discflash_summary(&out))
}
