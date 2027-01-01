use std::io::{BufRead, IsTerminal, Write};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};
use std::time::Instant;

use clap::{Args, Parser, Subcommand};
use discfw_flasher_core::backup;
use discfw_flasher_core::image::{self, Flavor, Image};
use discfw_flasher_core::maskrom::session::{self, Job};
use discfw_flasher_core::platform::udev;
use discfw_flasher_core::profile::Profile;
use discfw_flasher_core::release::{self, Channel};
use discfw_flasher_core::serial::update as usb_update;
use discfw_flasher_core::ssh::client::PasswordSource;
use discfw_flasher_core::ssh::update as wifi_update;
use discfw_flasher_core::{AFTER_FULL_WRITE, Error, Event, Reporter, stock};

#[derive(Parser)]
#[command(
    name = "sorane-studio",
    display_name = "Sorane Studio",
    version = crate::VERSION,
    about = "Sorane Studio — built on discfw. Manage firmware and companion tools for the FiiO SNOWSKY DISC. Run without arguments to open the graphical app."
)]
pub struct Cli {
    #[command(subcommand)]
    pub cmd: Option<Cmd>,
}

#[derive(Args)]
pub struct Source {
    /// Sorane image (*.squashfs); omit with --latest or --nightly
    image: Option<PathBuf>,
    /// download the newest stable Sorane image from GitHub
    #[arg(long, conflicts_with_all = ["image", "nightly"])]
    latest: bool,
    /// download the newest nightly Sorane image from GitHub
    #[arg(long, conflicts_with = "image")]
    nightly: bool,
    /// allow flashing an unverified image file after typed confirmation
    #[arg(long)]
    allow_unverified: bool,
}

#[derive(Subcommand)]
pub enum Cmd {
    /// Full write over USB in mask-ROM mode (power off, hold Volume Down, plug USB)
    Install {
        #[command(flatten)]
        src: Source,
        /// rewrite blocks even when they already hold the same data
        #[arg(long)]
        no_skip: bool,
        /// do not ask for confirmation
        #[arg(long, short)]
        yes: bool,
    },
    /// Full write of FiiO's stock rootfs that goes with the Disc's kernel (downloads FiiO's update unless --zip is given)
    RestoreStock {
        /// FiiO's update for the Disc's kernel, e.g. SNOWSKY_DISC_update_20261216_v273.zip
        #[arg(long)]
        zip: Option<PathBuf>,
        #[arg(long, short)]
        yes: bool,
    },
    /// Mask-ROM, read only: back up the whole rootfs partition (mtd2) and manifest to a directory
    Backup {
        /// directory where mtd2.bin and manifest.json will be written
        dir: PathBuf,
    },
    /// Full write of mtd2 from a backup created by 'sorane-studio backup'
    RestoreBackup {
        /// directory containing mtd2.bin and manifest.json
        dir: PathBuf,
    },
    /// Update a player that runs Sorane, over USB or Wi-Fi (no mask-ROM needed)
    Update {
        #[command(flatten)]
        src: Source,
        /// USB serial port (default: the one compatible player found)
        #[arg(long, conflicts_with = "host")]
        port: Option<String>,
        /// IP address or hostname of the Disc for Wi-Fi update over SSH
        #[arg(long, value_name = "IP_OR_NAME", conflicts_with = "port")]
        host: Option<String>,
        /// do not ask for confirmation
        #[arg(long, short)]
        yes: bool,
    },
    /// Mask-ROM, read only: NAND, bad blocks, stock base, timings
    Probe {
        /// also save the raw status words here
        #[arg(long)]
        dump: Option<PathBuf>,
    },
    /// Mask-ROM, read only: print the status a writer left in the Disc's RAM (after a failed run)
    #[command(hide = true)]
    Attach {
        #[arg(long)]
        dump: Option<PathBuf>,
    },
    /// Check an image file (no device needed)
    Check {
        #[command(flatten)]
        src: Source,
    },
    /// Sign a Sorane OTA manifest (ota.txt) using an Ed25519 PKCS#8 PEM private key
    SignOta {
        /// Path to Ed25519 PKCS#8 PEM private key (keep outside git!)
        #[arg(long)]
        key: PathBuf,
        /// Path to *.squashfs firmware image
        #[arg(long)]
        image: PathBuf,
        /// Release version (e.g. 1.0.0)
        #[arg(long)]
        version: String,
        /// Git commit hash (7-40 hex chars, clean)
        #[arg(long)]
        commit: String,
        /// Monotonic anti-rollback sequence number
        #[arg(long)]
        seq: u64,
        /// UTC ISO8601 timestamp YYYY-MM-DDTHH:MM:SSZ (defaults to now)
        #[arg(long, default_value = "")]
        built: String,
        /// Output manifest path
        #[arg(long, default_value = "ota.txt")]
        out: PathBuf,
    },
    /// Open the window with an image already chosen
    #[cfg(feature = "gui")]
    Gui { image: Option<PathBuf> },
    /// Linux: show or install the udev rule for USB access without root
    Udev {
        #[arg(long)]
        install: bool,
    },
    #[cfg(windows)]
    #[command(hide = true)]
    BindWinusb,
}

fn reporter() -> Reporter {
    let last = Arc::new(Mutex::new((Instant::now(), 0u64)));
    Reporter::new(move |e| {
        let mut err = std::io::stderr().lock();
        match e {
            Event::Stage(s) => {
                let _ = writeln!(err, "\r\x1b[K==> {s}");
            }
            Event::Log(s) => {
                let _ = writeln!(err, "\r\x1b[K    {s}");
            }
            Event::Progress { done, total } => {
                let mut l = last.lock().unwrap();
                let pct = (done * 100).checked_div(total).unwrap_or(0);
                if pct != l.1 || l.0.elapsed().as_millis() > 500 || done == total {
                    *l = (Instant::now(), pct);
                    let _ = write!(err, "\r\x1b[K    {pct:3}%  {done}/{total}");
                    if done == total {
                        let _ = writeln!(err);
                    }
                    let _ = err.flush();
                }
            }
        }
    })
}

fn confirm(what: &str, yes: bool) -> Result<(), Error> {
    eprintln!("{what}");
    if yes {
        return Ok(());
    }
    eprint!("Type 'flash' to continue: ");
    let _ = std::io::stderr().flush();
    let mut line = String::new();
    std::io::stdin().lock().read_line(&mut line)?;
    if line.trim() == "flash" { Ok(()) } else { Err(Error::Cancelled) }
}

fn resolve(src: Source, rep: &Reporter) -> Result<(Image, Option<release::Release>), Error> {
    let channel = if src.latest {
        Some(Channel::Stable)
    } else {
        src.nightly.then_some(Channel::Nightly)
    };
    let (path, release) = match (src.image, channel) {
        (Some(p), _) => (p, None),
        (None, Some(ch)) => {
            rep.stage(format!("Looking up the newest {} Sorane image", ch.name()));
            let r = release::latest(ch)?;
            rep.log(format!("{}: {}", r.name, r.asset));
            (release::download(&r, rep)?, Some(r))
        }
        (None, None) => return Err(Error::Image("give an image file, --latest or --nightly".into())),
    };
    let img = image::open(&path)?;
    if let Some(r) = &release { release::check_image(r, &img)?; }
    Ok((img, release))
}

fn confirm_source(src: &Source) -> Result<(), Error> {
    if src.image.is_some() {
        if !src.allow_unverified {
            return Err(Error::Image("This image file is unverified; use --allow-unverified and confirm to flash it".into()));
        }
        confirm("Unverified image: its origin and integrity have not been authenticated.", false)?;
    }
    Ok(())
}

fn full_write(job: Job, yes: bool, rep: &Reporter) -> Result<(), Error> {
    match &job {
        Job::Write { image: img, .. } => eprintln!("image: {} ({})\nsha256: {}", img.path.display(), img.describe(), img.sha256),
        _ => eprintln!("image: FiiO's stock rootfs for the kernel the Disc has ({}), downloaded from FiiO if not cached", stock::names()),
    }
    confirm(
        &format!(
            "Writes only the rootfs partition, after the Disc proves its kernel and recovery are FiiO's ({}). Takes about a minute; do not unplug.",
            stock::names()
        ),
        yes,
    )?;
    let out = session::run(job, rep)?;
    eprintln!("{}\n{AFTER_FULL_WRITE}", out.summary);
    Ok(())
}

pub fn run(cmd: Cmd) -> Result<(), Error> {
    let rep = reporter();
    match cmd {
        Cmd::Check { src } => {
            let (img, _) = resolve(src, &rep)?;
            println!("{}: {}\nsha256 {}", img.path.display(), img.describe(), img.sha256);
            if let Flavor::Discfw { .. } = img.flavor {
                println!("update over USB serial: {}", if img.has_discflash { "yes" } else { "no (no /usr/sbin/discflash)" });
            }
            Ok(())
        }
        Cmd::Install { src, no_skip, yes } => {
            confirm_source(&src)?;
            let (img, release) = resolve(src, &rep)?;
            if let Some(r) = release {
                let highest = release::highest(r.channel)?;
                if r.seq < highest {
                    confirm(&format!("Downgrade: {} sequence {} is lower than previously verified sequence {}.", r.channel.name(), r.seq, highest), false)?;
                }
            }
            if let Flavor::Stock(v) = img.flavor {
                eprintln!("this is FiiO's stock {} rootfs", v.name);
            }
            let desc = img.describe();
            let sha = img.sha256.clone();
            let res = full_write(Job::Write { image: &img, skip_same: !no_skip }, yes, &rep);
            record_cli_firmware("Install", "Mask-ROM", &desc, &sha, None, &res);
            res
        }
        Cmd::RestoreStock { zip: Some(zip), yes } => {
            let img = image::open(&stock::image_from_zip(&zip, &rep)?)?;
            let desc = img.describe();
            let sha = img.sha256.clone();
            let res = full_write(Job::Write { image: &img, skip_same: true }, yes, &rep);
            record_cli_firmware("Restore stock", "Mask-ROM", &desc, &sha, None, &res);
            res
        }
        Cmd::RestoreStock { zip: None, yes } => {
            let res = full_write(Job::RestoreStock, yes, &rep);
            record_cli_firmware("Restore stock", "Mask-ROM", "FiiO stock firmware", "", None, &res);
            res
        }
        Cmd::Backup { dir } => {
            let res = backup::backup(&dir, &rep);
            let mut p = Profile::load_default();
            match &res {
                Ok(m) => p.record_backup(&dir, &m.describe(), &m.sha256, "Backup saved", true),
                Err(e) => p.record_backup(&dir, "", "", &e.to_string(), false),
            }
            let _ = p.save_default();
            let m = res?;
            println!(
                "backup saved to {}\n{}\nsha256: {}\nNothing was written. {AFTER_FULL_WRITE}",
                dir.display(),
                m.describe(),
                m.sha256
            );
            Ok(())
        }
        Cmd::RestoreBackup { dir } => {
            let m = backup::inspect(&dir)?;
            eprintln!("backup: {}\nsha256: {}", m.describe(), m.sha256);
            confirm(
                &format!(
                    "Writes only mtd2 from this backup, after checking chip {} ({}), kernel {} ({}), and FiiO recovery ({}). Takes a few minutes; do not unplug.",
                    m.chip_id,
                    m.chip_name,
                    m.kernel_version,
                    m.kernel_sha256,
                    stock::names()
                ),
                false,
            )?;
            let res = backup::restore(&dir, &rep);
            let mut p = Profile::load_default();
            match &res {
                Ok(summary) => p.record_firmware_op("Restore backup", "Mask-ROM", &m.describe(), &m.sha256, summary, true, None, None),
                Err(e) => p.record_firmware_op("Restore backup", "Mask-ROM", &m.describe(), &m.sha256, &e.to_string(), false, None, None),
            }
            let _ = p.save_default();
            let summary = res?;
            eprintln!("{summary}\n{AFTER_FULL_WRITE}");
            Ok(())
        }
        Cmd::Update { src, port, host, yes } => {
            confirm_source(&src)?;
            let (img, _) = resolve(src, &rep)?;
            eprintln!("image: {} ({})", img.path.display(), img.describe());
            confirm("Copies the image to the player, restarts it into the image once, then writes the NAND blocks that differ.", yes)?;
            let desc = img.describe();
            let sha = img.sha256.clone();
            let summary = if let Some(host) = host {
                let res = wifi_update::update(
                    &img,
                    &host,
                    PasswordSource::Prompt(Box::new(|label| prompt_password(label))),
                    &rep,
                );
                let mut p = Profile::load_default();
                match &res {
                    Ok(s) => p.record_firmware_op("Update", "Wi-Fi", &desc, &sha, s, true, Some(&host), None),
                    Err(e) => p.record_firmware_op("Update", "Wi-Fi", &desc, &sha, &e.to_string(), false, Some(&host), None),
                }
                let _ = p.save_default();
                res?
            } else {
                let res = usb_update::update(&img, port.as_deref(), &rep);
                let mut p = Profile::load_default();
                match &res {
                    Ok(s) => p.record_firmware_op("Update", "USB", &desc, &sha, s, true, None, None),
                    Err(e) => p.record_firmware_op("Update", "USB", &desc, &sha, &e.to_string(), false, None, None),
                }
                let _ = p.save_default();
                res?
            };
            eprintln!("{summary}\nThe player now runs the new image; it boots it from the NAND from now on.");
            Ok(())
        }
        Cmd::Probe { dump } => {
            let out = session::run(Job::Probe, &rep)?;
            println!("{}", out.summary);
            if let Some(p) = dump {
                let text: String = out.status.iter().enumerate().map(|(i, w)| format!("{i} {w:#010x}\n")).collect();
                std::fs::write(&p, text)?;
                eprintln!("status words saved to {}", p.display());
            }
            eprintln!("Nothing was written. {AFTER_FULL_WRITE}");
            Ok(())
        }
        Cmd::Attach { dump } => {
            let s = session::attach(&rep)?;
            println!("{}", session::status_lines(&s));
            if let Some(p) = dump {
                let text: String = s.iter().enumerate().map(|(i, w)| format!("{i} {w:#010x}\n")).collect();
                std::fs::write(&p, text)?;
            }
            Ok(())
        }
        Cmd::SignOta {
            key,
            image,
            version,
            commit,
            seq,
            built,
            out,
        } => {
            let key_pem = std::fs::read_to_string(&key)?;
            let data = std::fs::read(&image)?;
            let name = image
                .file_name()
                .and_then(|n| n.to_str())
                .ok_or_else(|| Error::Image(format!("invalid image filename: {}", image.display())))?;
            let (manifest, keyid) =
                discfw_flasher_core::manifest::sign(&key_pem, name, &data, &version, &commit, seq, &built)
                    .map_err(Error::Image)?;
            std::fs::write(&out, manifest.as_bytes())?;
            println!("Signed {} (name={name}, version={version}, seq={seq}, keyid={keyid})", out.display());
            Ok(())
        }
        Cmd::Udev { install } => udev_cmd(install),
        #[cfg(feature = "gui")]
        Cmd::Gui { image } => {
            crate::gui::run(image);
            Ok(())
        }
        #[cfg(windows)]
        Cmd::BindWinusb => discfw_flasher_core::platform::winusb::bind().map(|msg| println!("{msg}")),
    }
}

fn udev_cmd(install: bool) -> Result<(), Error> {
    if !cfg!(target_os = "linux") {
        println!("udev rules are only needed on Linux");
        return Ok(());
    }
    if !install {
        println!("{}", udev::RULE);
        println!("state: {:?}\ninstall with:\n{}", udev::state(), udev::install_command());
        return Ok(());
    }
    if udev::is_root() {
        udev::install_as_root()?;
    } else if udev::has_pkexec() {
        udev::install_with_pkexec()?;
    } else {
        return Err(Error::Io(std::io::Error::other(format!("run as root, or:\n{}", udev::install_command()))));
    }
    println!("installed {}", Path::new(udev::RULE_PATH).display());
    Ok(())
}

fn prompt_password(label: &str) -> Result<String, Error> {
    eprint!("SSH password for root@{label} (Settings > Wi-Fi > SSH password, first time only): ");
    let _ = std::io::stderr().flush();
    let is_tty = std::io::stdin().is_terminal();
    let mut line = String::new();
    if is_tty {
        read_line_no_echo(&mut line)?;
        eprintln!();
    } else {
        std::io::stdin().lock().read_line(&mut line)?;
    }
    Ok(line.trim_end_matches(['\r', '\n']).to_string())
}

#[cfg(windows)]
fn read_line_no_echo(line: &mut String) -> Result<(), Error> {
    use windows_sys::Win32::System::Console::{
        ENABLE_ECHO_INPUT, GetConsoleMode, GetStdHandle, STD_INPUT_HANDLE, SetConsoleMode,
    };
    struct Restore(*mut core::ffi::c_void, u32);
    impl Drop for Restore {
        fn drop(&mut self) {
            unsafe { SetConsoleMode(self.0, self.1) };
        }
    }
    let handle = unsafe { GetStdHandle(STD_INPUT_HANDLE) };
    let mut mode = 0u32;
    let _guard = if unsafe { GetConsoleMode(handle, &mut mode) } != 0 {
        unsafe { SetConsoleMode(handle, mode & !ENABLE_ECHO_INPUT) };
        Some(Restore(handle, mode))
    } else {
        None
    };
    std::io::stdin().lock().read_line(line)?;
    Ok(())
}

#[cfg(unix)]
fn read_line_no_echo(line: &mut String) -> Result<(), Error> {
    use std::process::{Command, Stdio};
    struct Restore;
    impl Drop for Restore {
        fn drop(&mut self) {
            let _ = Command::new("stty")
                .arg("echo")
                .stdin(Stdio::inherit())
                .stdout(Stdio::null())
                .stderr(Stdio::null())
                .status();
        }
    }
    let _guard = Command::new("stty")
        .arg("-echo")
        .stdin(Stdio::inherit())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .status()
        .ok()
        .filter(|s| s.success())
        .map(|_| Restore);
    std::io::stdin().lock().read_line(line)?;
    Ok(())
}

#[cfg(not(any(windows, unix)))]
fn read_line_no_echo(line: &mut String) -> Result<(), Error> {
    std::io::stdin().lock().read_line(line)?;
    Ok(())
}

fn record_cli_firmware(
    action: &str,
    transport: &str,
    descriptor: &str,
    sha256: &str,
    host: Option<&str>,
    res: &Result<(), Error>,
) {
    if matches!(res, Err(Error::Cancelled)) {
        return;
    }
    let mut p = Profile::load_default();
    match res {
        Ok(()) => p.record_firmware_op(action, transport, descriptor, sha256, "Completed", true, host, None),
        Err(e) => p.record_firmware_op(action, transport, descriptor, sha256, &e.to_string(), false, host, None),
    }
    let _ = p.save_default();
}
