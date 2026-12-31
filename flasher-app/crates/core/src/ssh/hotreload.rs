//! Developer hot-reload for a compiled `discui` ELF binary over SSH.
//!
//! Uploads `discui` to `/tmp/discui.new`, verifies size, bind-mounts it over `/usr/bin/discui`,
//! and restarts ONLY `discui` (letting `/etc/inittab` respawn it). Audio/system daemons
//! (`mpd`, `discsys`, `mq_player`) and NAND partitions (`mtd2`, `/usr/data`) are never touched.

use std::fs::{self, File};
use std::io::Read;
use std::path::{Path, PathBuf};
use std::time::Duration;

use sha2::{Digest, Sha256};

use super::client::{PasswordSource, SshSession};
use super::sync::format_bytes;
use super::{RemoteShell, host_label, parse_host, posix_shell_quote};
use crate::image::hex;
use crate::platform::power;
use crate::{Error, Reporter, Result};

pub const REMOTE_DISCUI_PATH: &str = "/usr/bin/discui";
pub const REMOTE_STAGE_PATH: &str = "/tmp/discui.new";
const REMOTE_STAGE_TMP_PATH: &str = "/tmp/discui.new.tmp";
const ELF_MAGIC: [u8; 4] = [0x7f, b'E', b'L', b'F'];
const CMD_TIMEOUT: Duration = Duration::from_secs(20);

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DiscuiBinaryInfo {
    pub path: PathBuf,
    pub file_name: String,
    pub size: u64,
    pub sha256: String,
}

impl DiscuiBinaryInfo {
    pub fn describe(&self) -> String {
        format!("{} · {}", self.file_name, format_bytes(self.size))
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct HotReloadSummary {
    pub file_name: String,
    pub bytes_uploaded: u64,
    pub sha256: String,
    pub host: String,
    pub remote_target: String,
    pub staging_path: String,
    pub new_pid: Option<String>,
}

impl HotReloadSummary {
    pub fn describe(&self) -> String {
        let pid_note = match &self.new_pid {
            Some(pid) => format!(" (respawned PID {pid})"),
            None => " (init respawn requested)".to_string(),
        };
        format!(
            "Hot-reloaded {} ({}) onto {} via {} on {}{}.\n\nOnly discui was restarted (mpd, discsys, and mq_player stayed running). Rebooting the Disc restores the flashed squashfs UI, or click Revert to flashed UI.",
            self.file_name,
            format_bytes(self.bytes_uploaded),
            self.remote_target,
            self.staging_path,
            self.host,
            pid_note
        )
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RevertSummary {
    pub host: String,
    pub was_bind_mounted: bool,
    pub new_pid: Option<String>,
}

impl RevertSummary {
    pub fn describe(&self) -> String {
        let pid_note = match &self.new_pid {
            Some(pid) => format!(" (PID {pid})"),
            None => String::new(),
        };
        if self.was_bind_mounted {
            format!(
                "Unmounted {} from {} and restarted discui on {}{}. The flashed squashfs UI is active again.",
                REMOTE_STAGE_PATH, REMOTE_DISCUI_PATH, self.host, pid_note
            )
        } else {
            format!(
                "No hot-reload bind mount was active on {}; restarted discui on {}{} using the flashed squashfs UI.",
                REMOTE_DISCUI_PATH, self.host, pid_note
            )
        }
    }
}

/// Validates that `path` exists, is a regular file, and is a 32-bit little-endian MIPS ELF binary.
pub fn validate_discui_binary(path: &Path) -> Result<DiscuiBinaryInfo> {
    let meta = fs::metadata(path).map_err(|e| {
        Error::Image(format!("cannot read {}: {e}", path.display()))
    })?;
    if !meta.is_file() {
        return Err(Error::Image(format!(
            "{} is not a regular file; choose the compiled discui ELF binary",
            path.display()
        )));
    }
    let size = meta.len();
    if size == 0 {
        return Err(Error::Image(format!(
            "{} is empty (0 bytes); choose a compiled discui ELF binary",
            path.display()
        )));
    }
    if size < 4 {
        return Err(Error::Image(format!(
            "{} is too small ({size} bytes) to be a valid ELF binary",
            path.display()
        )));
    }

    let mut file = File::open(path)?;
    let mut magic = [0u8; 4];
    file.read_exact(&mut magic)?;

    if &magic[..2] == b"MZ" {
        return Err(Error::Image(format!(
            "{} appears to be a Windows executable (.exe), not a Linux ELF discui binary",
            path.display()
        )));
    }
    if magic != ELF_MAGIC {
        return Err(Error::Image(format!(
            "{} is not a valid Linux ELF binary (missing \\x7fELF header)",
            path.display()
        )));
    }
    if size < 20 {
        return Err(Error::Image(format!(
            "{} is too small ({size} bytes) to be a valid ELF32 MIPS binary",
            path.display()
        )));
    }

    let mut header_rest = [0u8; 16];
    file.read_exact(&mut header_rest)?;
    let ei_class = header_rest[0]; // e_ident[4]: 1 = ELFCLASS32
    let ei_data = header_rest[1]; // e_ident[5]: 1 = ELFDATA2LSB (little-endian)
    let e_type = u16::from_le_bytes([header_rest[12], header_rest[13]]); // ET_EXEC=2, ET_DYN=3
    let e_machine = u16::from_le_bytes([header_rest[14], header_rest[15]]); // EM_MIPS=8

    if ei_class != 1 || ei_data != 1 || e_machine != 8 || !matches!(e_type, 2 | 3) {
        return Err(Error::Image(format!(
            "{} is not a 32-bit little-endian MIPS ELF executable (class={ei_class}, data={ei_data}, type={e_type}, machine={e_machine})",
            path.display()
        )));
    }

    let mut hasher = Sha256::new();
    hasher.update(magic);
    hasher.update(header_rest);
    let mut buf = [0u8; 32 * 1024];
    loop {
        let n = file.read(&mut buf)?;
        if n == 0 {
            break;
        }
        hasher.update(&buf[..n]);
    }

    let file_name = path
        .file_name()
        .and_then(|n| n.to_str())
        .filter(|s| !s.is_empty())
        .unwrap_or("discui")
        .to_string();

    Ok(DiscuiBinaryInfo {
        path: path.to_path_buf(),
        file_name,
        size,
        sha256: hex(&hasher.finalize()),
    })
}

fn unmount_all_bind_mounts(shell: &mut dyn RemoteShell, q_target: &str) -> Result<()> {
    // Lazy unmount (-l) detaches an active bind mount even while /usr/bin/discui is executing.
    let cmd = format!(
        "while grep -q ' {REMOTE_DISCUI_PATH} ' /proc/mounts 2>/dev/null; do umount -l {q_target} || break; done"
    );
    shell.ok(&cmd, CMD_TIMEOUT)?;
    let check = format!(
        "if grep -q ' {REMOTE_DISCUI_PATH} ' /proc/mounts 2>/dev/null; then echo __STILL_MOUNTED__; fi"
    );
    let out = shell.ok(&check, CMD_TIMEOUT)?;
    if out.contains("__STILL_MOUNTED__") {
        return Err(Error::Net(format!(
            "failed to unmount existing bind mount on {REMOTE_DISCUI_PATH}"
        )));
    }
    Ok(())
}

/// Restarts ONLY `discui` so `/etc/inittab` (`::respawn:/usr/bin/discui`) respawns it immediately.
/// Never touches `mpd`, `discsys`, or `mq_player`.
fn restart_discui_only(shell: &mut dyn RemoteShell, rep: &Reporter) -> Result<Option<String>> {
    let cmd = concat!(
        "old_pid=$(pidof discui 2>/dev/null || true); ",
        "killall discui 2>/dev/null || true; ",
        "i=0; while [ $i -lt 30 ]; do ",
        "cur=$(pidof discui 2>/dev/null || true); ",
        "[ -z \"$cur\" ] && break; ",
        "[ -n \"$old_pid\" ] && [ \"$cur\" != \"$old_pid\" ] && break; ",
        "i=$((i + 1)); sleep 0.1; ",
        "done; ",
        "if [ -n \"$old_pid\" ] && [ \"$(pidof discui 2>/dev/null || true)\" = \"$old_pid\" ]; then ",
        "killall -9 discui 2>/dev/null || true; ",
        "fi; ",
        "i=0; new_pid=; ",
        "while [ $i -lt 30 ]; do ",
        "cur=$(pidof discui 2>/dev/null || true); ",
        "if [ -n \"$cur\" ] && [ \"$cur\" != \"$old_pid\" ]; then new_pid=\"$cur\"; break; fi; ",
        "i=$((i + 1)); sleep 0.1; ",
        "done; ",
        "printf '__DISCUI_PID__:%s\\n' \"$new_pid\""
    );
    let out = shell.ok(cmd, CMD_TIMEOUT)?;
    let new_pid = out
        .lines()
        .find_map(|l| l.trim().strip_prefix("__DISCUI_PID__:"))
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .map(str::to_string);
    match &new_pid {
        Some(pid) => rep.log(format!("discui respawned by init (PID {pid})")),
        None => rep.log("sent restart signal to discui (init respawn pending)"),
    }
    Ok(new_pid)
}

/// Hot-reloads a validated `discui` binary using an already connected `RemoteShell`.
pub fn hotreload_with_shell(
    shell: &mut dyn RemoteShell,
    bin: &DiscuiBinaryInfo,
    host_label: &str,
    rep: &Reporter,
) -> Result<HotReloadSummary> {
    let validated = validate_discui_binary(&bin.path)?;
    let q_target = posix_shell_quote(REMOTE_DISCUI_PATH)?;
    let q_stage = posix_shell_quote(REMOTE_STAGE_PATH)?;
    let q_tmp = posix_shell_quote(REMOTE_STAGE_TMP_PATH)?;

    rep.check()?;
    rep.stage("Checking /usr/bin/discui on the Disc");
    let check_cmd = format!("[ -e {q_target} ] || {{ echo __NO_DISCUI__; exit 2; }}");
    let (out, rc) = shell.run(&check_cmd, CMD_TIMEOUT)?;
    if rc != 0 || out.contains("__NO_DISCUI__") {
        return Err(Error::Device {
            msg: format!("{REMOTE_DISCUI_PATH} does not exist on target; is this a Disc running discfw?"),
            written: false,
        });
    }

    rep.stage("Uploading discui binary over Wi-Fi");
    rep.log(format!(
        "uploading {} ({}) to {REMOTE_STAGE_PATH}",
        validated.file_name,
        format_bytes(validated.size)
    ));
    let mut file = File::open(&validated.path)?;
    let total = validated.size.max(1);
    let mut progress_cb = |sent: u64| -> Result<()> {
        rep.check()?;
        rep.progress(sent.min(total), total);
        Ok(())
    };
    if let Err(e) = shell.stream_upload(&mut file, REMOTE_STAGE_TMP_PATH, validated.size, &mut progress_cb) {
        let _ = shell.run(&format!("rm -f {q_tmp}"), CMD_TIMEOUT);
        return Err(e);
    }

    rep.stage("Verifying uploaded binary");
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
        .ok_or_else(|| {
            let _ = shell.run(&format!("rm -f {q_tmp}"), CMD_TIMEOUT);
            Error::Net(format!("unexpected size check output for {REMOTE_STAGE_TMP_PATH}: {size_out:?}"))
        })?;
    if remote_size != validated.size {
        let _ = shell.run(&format!("rm -f {q_tmp}"), CMD_TIMEOUT);
        return Err(Error::Net(format!(
            "size mismatch on Disc for {REMOTE_STAGE_PATH}: expected {} bytes, got {remote_size} bytes",
            validated.size
        )));
    }

    let sha_out = match shell.ok(&format!("sha256sum {q_tmp}"), CMD_TIMEOUT) {
        Ok(s) => s,
        Err(e) => {
            let _ = shell.run(&format!("rm -f {q_tmp}"), CMD_TIMEOUT);
            return Err(e);
        }
    };
    let expected_prefix = format!("{} ", validated.sha256);
    if !sha_out.lines().any(|l| l.trim().starts_with(&expected_prefix)) {
        let _ = shell.run(&format!("rm -f {q_tmp}"), CMD_TIMEOUT);
        return Err(Error::Net(format!(
            "sha256 mismatch on Disc for {REMOTE_STAGE_PATH}: expected {}",
            validated.sha256
        )));
    }

    shell.ok(&format!("chmod 0755 {q_tmp} && mv -f {q_tmp} {q_stage}"), CMD_TIMEOUT)?;
    rep.log(format!("staged {REMOTE_STAGE_PATH} ({remote_size} bytes, mode 0755)"));

    rep.stage("Bind-mounting and restarting discui");
    unmount_all_bind_mounts(shell, &q_target)?;
    shell.ok(
        &format!("mount --bind {q_stage} {q_target} && grep -q ' {REMOTE_DISCUI_PATH} ' /proc/mounts"),
        CMD_TIMEOUT,
    )?;
    rep.log(format!("bind-mounted {REMOTE_STAGE_PATH} -> {REMOTE_DISCUI_PATH}"));

    let new_pid = restart_discui_only(shell, rep)?;
    rep.progress(total, total);

    Ok(HotReloadSummary {
        file_name: validated.file_name,
        bytes_uploaded: validated.size,
        sha256: validated.sha256,
        host: host_label.to_string(),
        remote_target: REMOTE_DISCUI_PATH.to_string(),
        staging_path: REMOTE_STAGE_PATH.to_string(),
        new_pid,
    })
}

/// Reverts `/usr/bin/discui` back to the flashed squashfs binary and restarts ONLY `discui`.
pub fn revert_with_shell(
    shell: &mut dyn RemoteShell,
    host_label: &str,
    rep: &Reporter,
) -> Result<RevertSummary> {
    let q_target = posix_shell_quote(REMOTE_DISCUI_PATH)?;
    let q_stage = posix_shell_quote(REMOTE_STAGE_PATH)?;
    let q_tmp = posix_shell_quote(REMOTE_STAGE_TMP_PATH)?;

    rep.check()?;
    rep.stage("Checking /usr/bin/discui mount status");
    let check_cmd = format!(
        "[ -e {q_target} ] || {{ echo __NO_DISCUI__; exit 2; }}; if grep -q ' {REMOTE_DISCUI_PATH} ' /proc/mounts 2>/dev/null; then echo __MOUNTED__; else echo __UNMOUNTED__; fi"
    );
    let (out, rc) = shell.run(&check_cmd, CMD_TIMEOUT)?;
    if rc != 0 || out.contains("__NO_DISCUI__") {
        return Err(Error::Device {
            msg: format!("{REMOTE_DISCUI_PATH} does not exist on target; is this a Disc running discfw?"),
            written: false,
        });
    }
    let was_bind_mounted = out.contains("__MOUNTED__");

    if was_bind_mounted {
        rep.stage("Unmounting hot-reloaded discui");
        unmount_all_bind_mounts(shell, &q_target)?;
        rep.log(format!("unmounted {REMOTE_DISCUI_PATH}"));
    } else {
        rep.log(format!("no bind mount active on {REMOTE_DISCUI_PATH}"));
    }

    let _ = shell.run(&format!("rm -f {q_stage} {q_tmp}"), CMD_TIMEOUT);

    rep.stage("Restarting discui");
    let new_pid = restart_discui_only(shell, rep)?;
    rep.progress(1, 1);

    Ok(RevertSummary {
        host: host_label.to_string(),
        was_bind_mounted,
        new_pid,
    })
}

/// Connects over SSH and hot-reloads a local `discui` ELF binary onto the Disc.
pub fn hotreload_over_ssh(
    bin_path: &Path,
    host_input: &str,
    password: PasswordSource<'_>,
    rep: &Reporter,
) -> Result<HotReloadSummary> {
    rep.stage("Validating discui ELF binary");
    let bin = validate_discui_binary(bin_path)?;
    rep.log(format!(
        "validated {} ({}, sha256 {})",
        bin.file_name,
        format_bytes(bin.size),
        &bin.sha256[..12]
    ));

    let (host, port) = parse_host(host_input)?;
    let label = host_label(&host, port);
    let _awake = power::keep_awake();

    rep.stage("Connecting to the Disc over Wi-Fi");
    rep.log(format!("ssh root@{label}"));
    let mut ssh = SshSession::connect(&host, port, password, rep)?;
    hotreload_with_shell(&mut ssh, &bin, &label, rep)
}

/// Connects over SSH, unmounts any bind-mounted `/usr/bin/discui`, and restarts `discui`.
pub fn revert_over_ssh(
    host_input: &str,
    password: PasswordSource<'_>,
    rep: &Reporter,
) -> Result<RevertSummary> {
    let (host, port) = parse_host(host_input)?;
    let label = host_label(&host, port);
    let _awake = power::keep_awake();

    rep.stage("Connecting to the Disc over Wi-Fi");
    rep.log(format!("ssh root@{label}"));
    let mut ssh = SshSession::connect(&host, port, password, rep)?;
    revert_with_shell(&mut ssh, &label, rep)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::BTreeMap;
    use std::io::Read;

    struct MockHotReloadShell {
        has_discui: bool,
        bind_mounted: bool,
        corrupt_size: bool,
        files: BTreeMap<String, Vec<u8>>,
        modes: BTreeMap<String, String>,
        commands: Vec<String>,
        pid_counter: u32,
        current_pid: Option<u32>,
    }

    impl MockHotReloadShell {
        fn new() -> Self {
            Self {
                has_discui: true,
                bind_mounted: false,
                corrupt_size: false,
                files: BTreeMap::new(),
                modes: BTreeMap::new(),
                commands: Vec::new(),
                pid_counter: 100,
                current_pid: Some(100),
            }
        }

        fn assert_never_killed_forbidden_daemons(&self) {
            for cmd in &self.commands {
                for forbidden in ["mpd", "discsys", "mq_player", "mtd", "discflash"] {
                    assert!(
                        !cmd.contains(forbidden),
                        "forbidden token {forbidden:?} found in command: {cmd}"
                    );
                }
            }
        }
    }

    impl RemoteShell for MockHotReloadShell {
        fn run(&mut self, cmd: &str, _timeout: Duration) -> Result<(String, i32)> {
            self.commands.push(cmd.to_string());

            if cmd.contains("__NO_DISCUI__") {
                if !self.has_discui {
                    return Ok(("__NO_DISCUI__".into(), 2));
                }
                if cmd.contains("__MOUNTED__") {
                    let tag = if self.bind_mounted { "__MOUNTED__" } else { "__UNMOUNTED__" };
                    return Ok((tag.into(), 0));
                }
                return Ok((String::new(), 0));
            }
            if let Some(rest) = cmd.strip_prefix("wc -c < ") {
                let path = rest.trim().trim_matches('\'');
                let len = self.files.get(path).map(|b| b.len() as u64).unwrap_or(0);
                let reported = if self.corrupt_size { len.saturating_sub(1) } else { len };
                return Ok((format!("{reported}"), 0));
            }
            if let Some(rest) = cmd.strip_prefix("sha256sum ") {
                let path = rest.trim().trim_matches('\'');
                let bytes = self.files.get(path).map(Vec::as_slice).unwrap_or(&[]);
                let sha = crate::sha256_hex(bytes);
                return Ok((format!("{sha}  {path}"), 0));
            }
            if cmd.starts_with("chmod 0755 ") && cmd.contains("&& mv -f ") {
                self.modes.insert(REMOTE_STAGE_PATH.into(), "0755".into());
                if let Some(bytes) = self.files.remove(REMOTE_STAGE_TMP_PATH) {
                    self.files.insert(REMOTE_STAGE_PATH.into(), bytes);
                }
                return Ok((String::new(), 0));
            }
            if cmd.starts_with("rm -f ") {
                for tok in cmd.split_whitespace().skip(2) {
                    self.files.remove(tok.trim_matches('\''));
                }
                return Ok((String::new(), 0));
            }
            if cmd.contains("umount -l ") {
                self.bind_mounted = false;
                return Ok((String::new(), 0));
            }
            if cmd.contains("__STILL_MOUNTED__") {
                return Ok((
                    if self.bind_mounted { "__STILL_MOUNTED__".into() } else { String::new() },
                    0,
                ));
            }
            if cmd.starts_with("mount --bind ") {
                if !self.files.contains_key(REMOTE_STAGE_PATH) {
                    return Ok(("No such file or directory".into(), 1));
                }
                self.bind_mounted = true;
                return Ok((String::new(), 0));
            }
            if cmd.contains("killall discui") {
                self.pid_counter += 1;
                self.current_pid = Some(self.pid_counter);
                return Ok((format!("__DISCUI_PID__:{}", self.pid_counter), 0));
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
            let mut buf = Vec::new();
            reader.read_to_end(&mut buf)?;
            on_progress(buf.len() as u64)?;
            self.files.insert(remote_path.to_string(), buf);
            Ok(())
        }

        fn download_bytes(&mut self, remote_path: &str, _timeout: Duration) -> Result<Vec<u8>> {
            self.files
                .get(remote_path)
                .cloned()
                .ok_or_else(|| Error::Net(format!("missing {remote_path}")))
        }
    }

    fn temp_dir(tag: &str) -> PathBuf {
        let dir = std::env::temp_dir().join(format!("discfw-hotreload-{tag}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    fn fake_mips_elf(suffix: &[u8]) -> Vec<u8> {
        // ELF32, little-endian, ET_EXEC (2), EM_MIPS (8)
        let mut v = vec![
            0x7f, b'E', b'L', b'F', 1, 1, 1, 0,
            0, 0, 0, 0, 0, 0, 0, 0,
            2, 0, 8, 0,
        ];
        v.extend_from_slice(suffix);
        v
    }

    #[test]
    fn validates_elf_magic_and_rejects_wrong_files() {
        let dir = temp_dir("elf");

        // Missing file
        assert!(validate_discui_binary(&dir.join("missing")).is_err());

        // Directory
        assert!(validate_discui_binary(&dir).is_err());

        // Empty file
        let empty = dir.join("empty");
        fs::write(&empty, b"").unwrap();
        assert!(validate_discui_binary(&empty).unwrap_err().to_string().contains("empty"));

        // Too small
        let tiny = dir.join("tiny");
        fs::write(&tiny, b"\x7fEL").unwrap();
        assert!(validate_discui_binary(&tiny).unwrap_err().to_string().contains("too small"));

        // Windows .exe (MZ header)
        let exe = dir.join("discui.exe");
        fs::write(&exe, b"MZ\x90\x00dummy-pe").unwrap();
        let exe_err = validate_discui_binary(&exe).unwrap_err().to_string();
        assert!(exe_err.contains("Windows executable"), "got {exe_err}");

        // Non-ELF file (e.g., squashfs / text)
        let sqfs = dir.join("rootfs.squashfs");
        fs::write(&sqfs, b"hsqs\x00\x00\x00\x00").unwrap();
        let sqfs_err = validate_discui_binary(&sqfs).unwrap_err().to_string();
        assert!(sqfs_err.contains("ELF"), "got {sqfs_err}");

        // Wrong architecture ELF (x86_64 ELF64)
        let x64 = dir.join("discui-x64");
        let mut x64_hdr = vec![
            0x7f, b'E', b'L', b'F', 2, 1, 1, 0,
            0, 0, 0, 0, 0, 0, 0, 0,
            3, 0, 62, 0,
        ];
        x64_hdr.extend_from_slice(b"wrong-arch");
        fs::write(&x64, &x64_hdr).unwrap();
        let x64_err = validate_discui_binary(&x64).unwrap_err().to_string();
        assert!(x64_err.contains("MIPS"), "got {x64_err}");

        // Valid ELF32 LE MIPS binary
        let elf = dir.join("discui");
        let payload = fake_mips_elf(b"fake-mips-discui-binary");
        fs::write(&elf, &payload).unwrap();
        let info = validate_discui_binary(&elf).unwrap();
        assert_eq!(info.file_name, "discui");
        assert_eq!(info.size, payload.len() as u64);
        assert_eq!(info.sha256, crate::sha256_hex(&payload));

        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn quotes_remote_paths_safely() {
        assert_eq!(posix_shell_quote("/tmp/discui.new").unwrap(), "'/tmp/discui.new'");
        assert_eq!(posix_shell_quote("/usr/bin/discui").unwrap(), "'/usr/bin/discui'");
        assert_eq!(
            posix_shell_quote("/tmp/it's a test").unwrap(),
            "'/tmp/it'\\''s a test'"
        );
        assert!(posix_shell_quote("/tmp/bad\0path").is_err());
    }

    #[test]
    fn mock_hotreload_uploads_verifies_bind_mounts_restarts_only_discui_and_reverts() {
        let dir = temp_dir("mock");
        let elf = dir.join("discui");
        let payload = fake_mips_elf(b"compiled-discui-v2");
        fs::write(&elf, &payload).unwrap();
        let info = validate_discui_binary(&elf).unwrap();

        let mut shell = MockHotReloadShell::new();
        let rep = Reporter::new(|_| {});

        // Hot-reload
        let summary = hotreload_with_shell(&mut shell, &info, "snowsky-disk-a4c2.local", &rep).unwrap();
        assert_eq!(summary.file_name, "discui");
        assert_eq!(summary.bytes_uploaded, payload.len() as u64);
        assert_eq!(summary.staging_path, REMOTE_STAGE_PATH);
        assert_eq!(summary.remote_target, REMOTE_DISCUI_PATH);
        assert_eq!(summary.new_pid.as_deref(), Some("101"));
        assert!(shell.bind_mounted);
        assert_eq!(shell.modes.get(REMOTE_STAGE_PATH).map(String::as_str), Some("0755"));
        assert_eq!(shell.files.get(REMOTE_STAGE_PATH).map(Vec::as_slice), Some(payload.as_slice()));
        assert!(!shell.files.contains_key(REMOTE_STAGE_TMP_PATH));
        shell.assert_never_killed_forbidden_daemons();

        // Revert while bind-mounted
        let rev = revert_with_shell(&mut shell, "snowsky-disk-a4c2.local", &rep).unwrap();
        assert!(rev.was_bind_mounted);
        assert_eq!(rev.new_pid.as_deref(), Some("102"));
        assert!(!shell.bind_mounted);
        assert!(!shell.files.contains_key(REMOTE_STAGE_PATH));
        shell.assert_never_killed_forbidden_daemons();

        // Revert again when already on flashed UI
        let rev2 = revert_with_shell(&mut shell, "snowsky-disk-a4c2.local", &rep).unwrap();
        assert!(!rev2.was_bind_mounted);
        assert_eq!(rev2.new_pid.as_deref(), Some("103"));
        shell.assert_never_killed_forbidden_daemons();

        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn mock_hotreload_aborts_on_size_mismatch_or_missing_discui_without_mounting() {
        let dir = temp_dir("abort");
        let elf = dir.join("discui");
        fs::write(&elf, fake_mips_elf(b"test")).unwrap();
        let info = validate_discui_binary(&elf).unwrap();
        let rep = Reporter::new(|_| {});

        // 1. Size mismatch aborts before bind-mounting or killing discui
        let mut shell1 = MockHotReloadShell::new();
        shell1.corrupt_size = true;
        let err = hotreload_with_shell(&mut shell1, &info, "192.168.1.42", &rep).unwrap_err();
        assert!(err.to_string().contains("size mismatch"));
        assert!(!shell1.bind_mounted);
        assert_eq!(shell1.current_pid, Some(100));
        assert!(!shell1.files.contains_key(REMOTE_STAGE_TMP_PATH));
        shell1.assert_never_killed_forbidden_daemons();

        // 2. Non-Disc SSH host (missing /usr/bin/discui) refuses cleanly
        let mut shell2 = MockHotReloadShell::new();
        shell2.has_discui = false;
        let err = hotreload_with_shell(&mut shell2, &info, "192.168.1.99", &rep).unwrap_err();
        assert!(err.to_string().contains("/usr/bin/discui"));
        assert!(!shell2.bind_mounted);
        shell2.assert_never_killed_forbidden_daemons();

        let _ = fs::remove_dir_all(&dir);
    }
}
