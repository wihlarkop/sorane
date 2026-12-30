//! Update a player that runs discfw over Wi-Fi (SSH): trial-boot the new image from /usr/data, then run
//! detached `discflash` and poll across any transient Wi-Fi drops.

use std::time::{Duration, Instant};

use super::client::{ConnectError, PasswordSource, SshSession};
use super::{host_label, parse_host};
use crate::image::Image;
use crate::platform::power;
use crate::update::{
    BOOT_DIR, SHORT, Target, arm_trial_boot, boot_id, check_release, check_writable_and_prepare,
    clean_after_discflash, discflash_summary, prepare_boot_dir, ready, validate_image,
};
use crate::{Error, Reporter, Result};

const RECONNECT_TIMEOUT: Duration = Duration::from_secs(180);
const DISCFLASH_TIMEOUT: Duration = Duration::from_secs(600);
const CONNECT_ATTEMPT_TIMEOUT: Duration = Duration::from_secs(5);

const DISCFLASH_LAUNCH: &str = "rm -f /tmp/discflash.log /tmp/discflash.rc /tmp/discflash.prog && setsid sh -c 'discflash -p /tmp/discflash.prog /usr/data/discfw/boot/rootfs.sqfs > /tmp/discflash.log 2>&1; rc=$?; printf \"%d\\n\" \"$rc\" > /tmp/discflash.rc.new && mv /tmp/discflash.rc.new /tmp/discflash.rc' < /dev/null > /dev/null 2>&1 & echo started";

impl Target for SshSession {
    fn run(&mut self, cmd: &str, timeout: Duration) -> Result<(String, i32)> {
        SshSession::run(self, cmd, timeout)
    }

    fn ok(&mut self, cmd: &str, timeout: Duration) -> Result<String> {
        SshSession::ok(self, cmd, timeout)
    }

    fn err(&self, msg: String) -> Error {
        Error::Net(msg)
    }
}

/// Waits for the player to come back over SSH after restarting into the trial image.
fn reconnect(host: &str, port: u16, old_boot: &str, sha: &str, rep: &Reporter) -> Result<SshSession> {
    let end = Instant::now() + RECONNECT_TIMEOUT;
    let mut booted: Option<Instant> = None;
    let label = host_label(host, port);
    std::thread::sleep(Duration::from_secs(5));
    while Instant::now() < end {
        rep.check()?;
        match SshSession::connect_key_only(host, port, CONNECT_ATTEMPT_TIMEOUT) {
            Ok(mut ssh) => {
                if let Ok(id) = boot_id(&mut ssh)
                    && id != old_boot
                {
                    match ready(&mut ssh, sha) {
                        Ok(true) => return Ok(ssh),
                        Ok(false) => {
                            if booted.get_or_insert_with(Instant::now).elapsed() > Duration::from_secs(30) {
                                return Err(Error::Device {
                                    msg: "the player restarted from its NAND image, not the new one; the new image may not boot".into(),
                                    written: false,
                                });
                            }
                        }
                        Err(_) => {}
                    }
                }
            }
            Err(ConnectError::Fatal(e)) => return Err(e),
            Err(ConnectError::Transient(_)) => {}
        }
        std::thread::sleep(Duration::from_secs(2));
    }
    Err(Error::Device {
        msg: format!(
            "the player did not come back at {label} within {} s (the player's IP address may have changed after restarting, or Wi-Fi/SSH did not come up; check Settings > Wi-Fi on the player or use its .local hostname)",
            RECONNECT_TIMEOUT.as_secs()
        ),
        written: false,
    })
}

fn parse_progress_line(line: &str, blocks: u64) -> Option<u64> {
    let mut parts = line.split_whitespace();
    let pass = parts.next()?;
    let done: u64 = parts.next()?.parse().ok()?;
    match pass {
        "write" => Some(done.min(blocks)),
        "check" => Some(blocks + done.min(blocks)),
        _ => None,
    }
}

fn reconnect_during_discflash(host: &str, port: u16, trial_boot: &str, deadline: Instant) -> Result<Option<SshSession>> {
    while Instant::now() < deadline {
        match SshSession::connect_key_only(host, port, CONNECT_ATTEMPT_TIMEOUT) {
            Ok(mut ssh) => {
                if let Ok(id) = boot_id(&mut ssh) {
                    if id != trial_boot {
                        return Err(Error::Device {
                            msg: "the player restarted while discflash was running; the rootfs may be incomplete: run the update again".into(),
                            written: true,
                        });
                    }
                    return Ok(Some(ssh));
                }
            }
            Err(ConnectError::Fatal(err)) => {
                return Err(Error::Device {
                    msg: err.to_string(),
                    written: true,
                });
            }
            Err(ConnectError::Transient(_)) => {}
        }
        std::thread::sleep(Duration::from_secs(2));
    }
    Ok(None)
}

fn run_discflash_detached(
    ssh: &mut Option<SshSession>,
    host: &str,
    port: u16,
    trial_boot: &str,
    blocks: u64,
    rep: &Reporter,
) -> Result<String> {
    let deadline = Instant::now() + DISCFLASH_TIMEOUT;
    let total = blocks.saturating_mul(2).max(1);
    let mut launched = false;
    let mut drop_logged = false;
    let mut seen_lines = 0usize;
    let mut full_log = String::new();

    if let Some(s) = ssh.as_mut() {
        match s.run(DISCFLASH_LAUNCH, SHORT) {
            Ok((out, 0)) if out.contains("started") => launched = true,
            Ok((out, rc)) => {
                return Err(Error::Device {
                    msg: format!("could not start discflash ({rc}): {out}"),
                    written: true,
                });
            }
            Err(_) => *ssh = None,
        }
    }

    while Instant::now() < deadline {
        if ssh.is_none() {
            if !drop_logged {
                rep.log("Wi-Fi connection dropped; reconnecting…");
                drop_logged = true;
            }
            let Some(mut reconnected) = reconnect_during_discflash(host, port, trial_boot, deadline)? else {
                break;
            };
            rep.log("reconnected over Wi-Fi");
            if !launched {
                let active = reconnected
                    .run(
                        "[ -e /tmp/discflash.log -o -e /tmp/discflash.rc -o -e /tmp/discflash.prog ] || { command -v flock >/dev/null && ! flock -n -s /run/discflash.lock true; }",
                        SHORT,
                    )
                    .map(|(_, rc)| rc == 0)
                    .unwrap_or(false);
                if active {
                    launched = true;
                } else if let Ok((out, 0)) = reconnected.run(DISCFLASH_LAUNCH, SHORT)
                    && out.contains("started")
                {
                    launched = true;
                } else {
                    continue;
                }
            }
            drop_logged = false;
            *ssh = Some(reconnected);
        }

        let start_line = seen_lines + 1;
        let poll_cmd = format!(
            "if [ -f /tmp/discflash.rc ]; then printf 'DONE %s\\n' \"$(cat /tmp/discflash.rc)\"; else echo RUN; fi; printf '%s\\n' \"$(cat /tmp/discflash.prog 2>/dev/null)\"; echo __LOG__; tail -n +{start_line} /tmp/discflash.log 2>/dev/null || true"
        );
        let poll_res = ssh.as_mut().unwrap().run(&poll_cmd, SHORT);
        let (out, rc) = match poll_res {
            Ok(res) => res,
            Err(_) => {
                *ssh = None;
                continue;
            }
        };
        if rc != 0 {
            *ssh = None;
            continue;
        }

        let mut lines = out.split('\n');
        let status_line = lines.next().unwrap_or("");
        let prog_line = lines.next().unwrap_or("");
        let marker = lines.next().unwrap_or("");
        if marker != "__LOG__" {
            continue;
        }
        if let Some(step) = parse_progress_line(prog_line, blocks) {
            rep.progress(step, total);
        }
        for line in lines {
            if !line.is_empty() {
                rep.log(line);
                if !full_log.is_empty() {
                    full_log.push('\n');
                }
                full_log.push_str(line);
                seen_lines += 1;
            }
        }

        if let Some(rc_str) = status_line.strip_prefix("DONE ") {
            let flash_rc: i32 = rc_str.trim().parse().unwrap_or(1);
            if flash_rc != 0 {
                return Err(Error::Device {
                    msg: format!("discflash failed: {}", full_log.lines().last().unwrap_or("")),
                    written: true,
                });
            }
            rep.progress(total, total);
            return Ok(full_log);
        }

        std::thread::sleep(Duration::from_secs(1));
    }

    Err(Error::Device {
        msg: "lost Wi-Fi connection or timed out while discflash was running; discflash may still be writing: wait, then run the update again before restarting the player".into(),
        written: true,
    })
}

pub fn update(img: &Image, host_input: &str, password: PasswordSource<'_>, rep: &Reporter) -> Result<String> {
    let data = validate_image(img)?;
    let (host, port) = parse_host(host_input)?;
    let label = host_label(&host, port);
    let _awake = power::keep_awake();

    rep.stage("Connecting to the player over Wi-Fi");
    rep.log(format!("ssh root@{label}"));
    let mut ssh = SshSession::connect(&host, port, password, rep)?;

    let desc = check_release(&mut ssh, img.seq, &label)?;
    rep.log(format!("player runs {desc}"));
    check_writable_and_prepare(&mut ssh)?;
    if ready(&mut ssh, &img.sha256)? {
        rep.log("the player already runs this image as a trial boot");
    } else {
        rep.check()?;
        prepare_boot_dir(&mut ssh, data.len())?;
        let old = boot_id(&mut ssh)?;
        rep.stage("Copying the image to the player");
        ssh.push(&data, &format!("{BOOT_DIR}/rootfs.sqfs"), rep)?;
        rep.check()?;
        arm_trial_boot(&mut ssh)?;
        rep.stage("Restarting into the new image");
        let (out, _) = ssh.run(
            "cp /usr/sbin/discreset /tmp/discreset && chmod +x /tmp/discreset && setsid sh -c 'sleep 1; /etc/init.d/rcK > /dev/null 2>&1; sync; /tmp/discreset' < /dev/null > /dev/null 2>&1 & echo fired",
            SHORT,
        )?;
        if !out.contains("fired") {
            return Err(Error::Net(format!("could not restart the player: {out}")));
        }
        ssh.close();
        ssh = reconnect(&host, port, &old, &img.sha256, rep)?;
        rep.log(format!("trial boot: {}", ssh.ok("head -1 /etc/discfw-release", SHORT)?.trim()));
    }

    let trial_boot = boot_id(&mut ssh)?;
    rep.stage("Writing the NAND (discflash)");
    rep.commit();
    let mut conn = Some(ssh);
    let out = run_discflash_detached(&mut conn, &host, port, &trial_boot, img.blocks() as u64, rep)?;
    if let Some(mut s) = conn {
        let _ = clean_after_discflash(&mut s);
        let _ = s.run("rm -f /tmp/discflash.log /tmp/discflash.rc /tmp/discflash.rc.new /tmp/discflash.prog", SHORT);
    }
    Ok(discflash_summary(&out))
}
