//! Pure-Rust SSH client for discfw Wi-Fi updates (russh + TOFU known_hosts + app-managed Ed25519 key).

use std::fs::{self, OpenOptions};
use std::io::{Read, Write};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use bytes::Bytes;
use russh::client::{self, AuthResult, Config, Handle};
use russh::keys::known_hosts::{known_host_keys_path, learn_known_hosts_path};
use russh::keys::ssh_key::{self, Algorithm, HashAlg, LineEnding, PrivateKey, PublicKey};
use russh::keys::{PrivateKeyWithHashAlg, PublicKeyOrCertificate, load_secret_key};
use russh::{ChannelMsg, Disconnect};
use tokio::runtime::Runtime;

use super::{RemoteShell, host_label, posix_shell_quote, ssh_dir};
use crate::{Error, Reporter, Result};

const CHUNK: usize = 32 * 1024;
const INITIAL_CONNECT_TIMEOUT: Duration = Duration::from_secs(15);
const RECONNECT_TIMEOUT: Duration = Duration::from_secs(5);
const IO_TIMEOUT: Duration = Duration::from_secs(30);

pub enum PasswordSource<'a> {
    /// Password supplied ahead of time (GUI). `None` or empty means no password was entered.
    Provided(Option<&'a str>),
    /// Ask interactively only if key authentication fails (CLI).
    Prompt(Box<dyn FnMut(&str) -> Result<String> + 'a>),
}

pub enum ConnectError {
    Fatal(Error),
    Transient(Error),
}

impl ConnectError {
    pub fn into_error(self) -> Error {
        match self {
            ConnectError::Fatal(e) | ConnectError::Transient(e) => e,
        }
    }

    pub fn is_fatal(&self) -> bool {
        matches!(self, ConnectError::Fatal(_))
    }
}

#[derive(Clone)]
enum HostKeyState {
    Pending,
    Matched,
    Learned(String),
    Mismatch(String),
    Error(String),
}

struct ClientHandler {
    host: String,
    port: u16,
    known_hosts: PathBuf,
    state: Arc<Mutex<HostKeyState>>,
}

impl client::Handler for ClientHandler {
    type Error = russh::Error;

    async fn check_server_key(
        &mut self,
        server_public_key: &PublicKeyOrCertificate,
    ) -> std::result::Result<bool, Self::Error> {
        let pubkey = server_public_key.public_key();
        let label = host_label(&self.host, self.port);
        let outcome = match known_host_keys_path(&self.host, self.port, &self.known_hosts) {
            Ok(entries) if !entries.is_empty() => {
                if entries.iter().any(|(_, recorded)| recorded.key_data() == pubkey.key_data()) {
                    HostKeyState::Matched
                } else {
                    let fp = pubkey.fingerprint(HashAlg::Sha256);
                    HostKeyState::Mismatch(format!(
                        "SSH host key for {label} changed (received {fp}). Refusing to connect. If you reinstalled the Disc or reset its SSH host keys, remove the {label} entry from {}",
                        self.known_hosts.display()
                    ))
                }
            }
            Ok(_) => match learn_known_hosts_path(&self.host, self.port, &pubkey, &self.known_hosts) {
                Ok(()) => {
                    set_private_file_mode(&self.known_hosts);
                    HostKeyState::Learned(pubkey.fingerprint(HashAlg::Sha256).to_string())
                }
                Err(e) => HostKeyState::Error(format!("cannot save SSH host key to {}: {e}", self.known_hosts.display())),
            },
            Err(e) => HostKeyState::Error(format!("cannot read {}: {e}", self.known_hosts.display())),
        };
        let accept = matches!(outcome, HostKeyState::Matched | HostKeyState::Learned(_));
        *self.state.lock().unwrap() = outcome;
        Ok(accept)
    }
}

fn set_private_dir_mode(path: &Path) {
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        let _ = fs::set_permissions(path, fs::Permissions::from_mode(0o700));
    }
    #[cfg(not(unix))]
    let _ = path;
}

fn set_private_file_mode(path: &Path) {
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        let _ = fs::set_permissions(path, fs::Permissions::from_mode(0o600));
    }
    #[cfg(not(unix))]
    let _ = path;
}

fn ensure_client_key(dir: &Path) -> Result<PrivateKey> {
    fs::create_dir_all(dir)?;
    set_private_dir_mode(dir);
    let key_path = dir.join("id_ed25519");
    if key_path.exists() {
        return load_secret_key(&key_path, None).map_err(|e| {
            Error::Net(format!("cannot load SSH private key {}: {e}", key_path.display()))
        });
    }
    let key = PrivateKey::random(&mut russh::keys::key::safe_rng(), Algorithm::Ed25519)
        .map_err(|e| Error::Net(format!("cannot generate SSH key: {e}")))?;
    let pem = key
        .to_openssh(LineEnding::LF)
        .map_err(|e| Error::Net(format!("cannot encode SSH private key: {e}")))?;
    let tmp = dir.join(format!("id_ed25519.tmp.{}", std::process::id()));
    {
        let mut opts = OpenOptions::new();
        opts.write(true).create_new(true);
        #[cfg(unix)]
        {
            use std::os::unix::fs::OpenOptionsExt;
            opts.mode(0o600);
        }
        let mut f = opts.open(&tmp)?;
        f.write_all(pem.as_bytes())?;
        f.sync_all()?;
    }
    if let Err(e) = fs::rename(&tmp, &key_path) {
        let _ = fs::remove_file(&tmp);
        return Err(e.into());
    }
    set_private_file_mode(&key_path);
    Ok(key)
}

fn public_key_line(key: &PrivateKey) -> Result<String> {
    let pk = PublicKey::new(key.public_key().key_data().clone(), "discfw-flasher");
    pk.to_openssh()
        .map_err(|e| Error::Net(format!("cannot encode SSH public key: {e}")))
}

fn build_config(host: &str, port: u16, known_hosts: &Path) -> Arc<Config> {
    let mut cfg = Config::default();
    cfg.inactivity_timeout = Some(Duration::from_secs(30));
    cfg.keepalive_interval = Some(Duration::from_secs(5));
    cfg.keepalive_max = 2;
    cfg.nodelay = true;
    if let Ok(entries) = known_host_keys_path(host, port, known_hosts)
        && !entries.is_empty()
    {
        let mut algos: Vec<ssh_key::Algorithm> = entries.iter().map(|(_, k)| k.algorithm()).collect();
        for a in cfg.preferred.key.iter() {
            if !algos.contains(a) {
                algos.push(a.clone());
            }
        }
        cfg.preferred.key = std::borrow::Cow::Owned(algos);
    }
    Arc::new(cfg)
}

fn new_runtime() -> Result<Runtime> {
    tokio::runtime::Builder::new_current_thread()
        .enable_all()
        .build()
        .map_err(|e| Error::Net(format!("cannot start async runtime: {e}")))
}

pub struct SshSession {
    rt: Runtime,
    handle: Handle<ClientHandler>,
    host: String,
    port: u16,
    closed: bool,
}

impl Drop for SshSession {
    fn drop(&mut self) {
        self.close();
    }
}

impl SshSession {
    pub fn close(&mut self) {
        if !self.closed {
            self.closed = true;
            let _ = self.rt.block_on(async {
                let _ = tokio::time::timeout(
                    Duration::from_secs(2),
                    self.handle.disconnect(Disconnect::ByApplication, "", "English"),
                )
                .await;
            });
        }
    }

    fn connect_raw(
        host: &str,
        port: u16,
        timeout: Duration,
        ssh_dir: &Path,
    ) -> std::result::Result<(Runtime, Handle<ClientHandler>, HostKeyState), ConnectError> {
        let rt = new_runtime().map_err(ConnectError::Fatal)?;
        let known_hosts = ssh_dir.join("known_hosts");
        let cfg = build_config(host, port, &known_hosts);
        let state = Arc::new(Mutex::new(HostKeyState::Pending));
        let handler = ClientHandler {
            host: host.to_string(),
            port,
            known_hosts,
            state: state.clone(),
        };
        let label = host_label(host, port);
        let res = rt.block_on(async {
            tokio::time::timeout(timeout, client::connect(cfg, (host, port), handler)).await
        });
        let hk_state = state.lock().unwrap().clone();
        match hk_state {
            HostKeyState::Mismatch(msg) | HostKeyState::Error(msg) => {
                return Err(ConnectError::Fatal(Error::Net(msg)));
            }
            _ => {}
        }
        let handle = match res {
            Ok(Ok(h)) => h,
            Ok(Err(e)) => {
                return Err(ConnectError::Transient(Error::Net(format!(
                    "cannot connect to {label} over SSH ({e}). Make sure the Disc and this computer are on the same Wi-Fi network, SSH is enabled (Settings > Wi-Fi > SSH), and the address is right."
                ))));
            }
            Err(_) => {
                return Err(ConnectError::Transient(Error::Net(format!(
                    "timed out connecting to {label} over SSH. Make sure the Disc and this computer are on the same Wi-Fi network, SSH is enabled (Settings > Wi-Fi > SSH), and the address is right."
                ))));
            }
        };
        Ok((rt, handle, hk_state))
    }

    pub fn connect_key_only(host: &str, port: u16, timeout: Duration) -> std::result::Result<Self, ConnectError> {
        let dir = ssh_dir().map_err(ConnectError::Fatal)?;
        let key = ensure_client_key(&dir).map_err(ConnectError::Fatal)?;
        let (rt, mut handle, _) = Self::connect_raw(host, port, timeout, &dir)?;
        let key_with_alg = PrivateKeyWithHashAlg::new(Arc::new(key), None);
        let auth = rt.block_on(async {
            tokio::time::timeout(IO_TIMEOUT, handle.authenticate_publickey("root", key_with_alg)).await
        });
        match auth {
            Ok(Ok(res)) if res.success() => Ok(SshSession {
                rt,
                handle,
                host: host.to_string(),
                port,
                closed: false,
            }),
            Ok(Ok(_)) => Err(ConnectError::Fatal(Error::Net(format!(
                "SSH key authentication failed for root@{}; ensure /usr/data/discfw/ssh/root/authorized_keys is writable on the Disc",
                host_label(host, port)
            )))),
            Ok(Err(e)) => Err(ConnectError::Transient(Error::Net(format!("SSH authentication interrupted: {e}")))),
            Err(_) => Err(ConnectError::Transient(Error::Net("SSH authentication timed out".into()))),
        }
    }

    pub fn connect(host: &str, port: u16, mut password: PasswordSource<'_>, rep: &Reporter) -> Result<Self> {
        let dir = ssh_dir()?;
        let key = ensure_client_key(&dir)?;
        let label = host_label(host, port);
        let (rt, mut handle, hk_state) =
            Self::connect_raw(host, port, INITIAL_CONNECT_TIMEOUT, &dir).map_err(ConnectError::into_error)?;
        if let HostKeyState::Learned(fp) = &hk_state {
            rep.log(format!("remembered SSH host key for {label} ({fp}); ensure this is a trusted network"));
        }

        let key_with_alg = PrivateKeyWithHashAlg::new(Arc::new(key.clone()), None);
        let auth = rt
            .block_on(async {
                tokio::time::timeout(IO_TIMEOUT, handle.authenticate_publickey("root", key_with_alg)).await
            })
            .map_err(|_| Error::Net("SSH authentication timed out".into()))?
            .map_err(|e| Error::Net(format!("SSH authentication failed: {e}")))?;

        match auth {
            AuthResult::Success => {
                rep.log("authenticated with SSH key");
                return Ok(SshSession {
                    rt,
                    handle,
                    host: host.to_string(),
                    port,
                    closed: false,
                });
            }
            AuthResult::Failure { remaining_methods, .. } => {
                if !remaining_methods.is_empty()
                    && !remaining_methods.iter().any(|m| <&str>::from(m) == "password")
                {
                    return Err(Error::Net(
                        "SSH password login is disabled on the Disc. On the Disc, set Settings > Wi-Fi > SSH password, then try again.".into(),
                    ));
                }
            }
        }

        let mut pw = match &mut password {
            PasswordSource::Provided(Some(s)) if !s.is_empty() => (*s).to_string(),
            PasswordSource::Provided(_) => {
                return Err(Error::Net(
                    "This computer's SSH key is not installed on the Disc yet. Set Settings > Wi-Fi > SSH password on the Disc, enter that password, and try again.".into(),
                ));
            }
            PasswordSource::Prompt(ask) => {
                let entered = ask(&label)?;
                if entered.is_empty() {
                    return Err(Error::Net(
                        "An SSH password is required the first time. Set Settings > Wi-Fi > SSH password on the Disc and try again.".into(),
                    ));
                }
                entered
            }
        };

        let pw_auth = rt.block_on(async {
            tokio::time::timeout(IO_TIMEOUT, handle.authenticate_password("root", pw.as_str())).await
        });
        // Never keep the password in memory longer than the handshake needs.
        unsafe {
            for b in pw.as_bytes_mut() {
                std::ptr::write_volatile(b, 0);
            }
        }
        pw.clear();
        drop(pw);

        let pw_res = pw_auth
            .map_err(|_| Error::Net("SSH password authentication timed out".into()))?
            .map_err(|e| Error::Net(format!("SSH password authentication failed: {e}")))?;
        if !pw_res.success() {
            return Err(Error::Net(
                "Wrong SSH password. Check Settings > Wi-Fi > SSH password on the Disc and try again.".into(),
            ));
        }

        let pub_line = public_key_line(&key)?;
        let mut sess = SshSession {
            rt,
            handle,
            host: host.to_string(),
            port,
            closed: false,
        };
        sess.install_authorized_key(&pub_line)?;
        sess.close();
        rep.log("installed SSH key on the Disc");

        Self::connect_key_only(host, port, RECONNECT_TIMEOUT).map_err(ConnectError::into_error)
    }

    fn install_authorized_key(&mut self, pub_line: &str) -> Result<()> {
        let cmd = "umask 077 && mkdir -p /usr/data/discfw/ssh/root && chmod 700 /usr/data/discfw/ssh/root && A=/usr/data/discfw/ssh/root/authorized_keys && IFS= read -r k && { grep -qxF \"$k\" \"$A\" 2>/dev/null || { [ -s \"$A\" ] && [ -n \"$(tail -c1 \"$A\")\" ] && printf '\\n' >> \"$A\"; printf '%s\\n' \"$k\" >> \"$A\"; }; } && chmod 600 \"$A\"";
        let payload = format!("{pub_line}\n");
        let (out, rc) = self.exec_with_stdin(cmd, payload.as_bytes(), Duration::from_secs(20))?;
        if rc != 0 {
            return Err(Error::Net(format!(
                "could not add SSH key to /usr/data/discfw/ssh/root/authorized_keys ({rc}): {}",
                out.lines().last().unwrap_or("")
            )));
        }
        Ok(())
    }

    fn exec_with_stdin(&mut self, cmd: &str, stdin_data: &[u8], timeout: Duration) -> Result<(String, i32)> {
        let deadline = tokio::time::Instant::now() + timeout;
        self.rt.block_on(async {
            let mut channel = tokio::time::timeout_at(deadline, self.handle.channel_open_session())
                .await
                .map_err(|_| Error::Net("SSH command timed out opening channel".into()))?
                .map_err(|e| Error::Net(format!("SSH channel error: {e}")))?;
            tokio::time::timeout_at(deadline, channel.exec(true, cmd))
                .await
                .map_err(|_| Error::Net("SSH command timed out starting".into()))?
                .map_err(|e| Error::Net(format!("SSH exec error: {e}")))?;
            if !stdin_data.is_empty() {
                tokio::time::timeout_at(deadline, channel.data_bytes(Bytes::copy_from_slice(stdin_data)))
                    .await
                    .map_err(|_| Error::Net("SSH command timed out writing input".into()))?
                    .map_err(|e| Error::Net(format!("SSH write error: {e}")))?;
            }
            tokio::time::timeout_at(deadline, channel.eof())
                .await
                .map_err(|_| Error::Net("SSH command timed out sending EOF".into()))?
                .map_err(|e| Error::Net(format!("SSH EOF error: {e}")))?;

            let mut out = Vec::new();
            let mut code = None;
            loop {
                let msg = tokio::time::timeout_at(deadline, channel.wait())
                    .await
                    .map_err(|_| {
                        Error::Net(format!(
                            "no answer from {} within {} s",
                            host_label(&self.host, self.port),
                            timeout.as_secs()
                        ))
                    })?;
                let Some(msg) = msg else { break };
                match msg {
                    ChannelMsg::Data { data } | ChannelMsg::ExtendedData { data, .. } => {
                        out.extend_from_slice(&data);
                    }
                    ChannelMsg::ExitStatus { exit_status } => {
                        code = Some(exit_status);
                    }
                    _ => {}
                }
            }
            let Some(rc) = code else {
                return Err(Error::Net("SSH connection closed before command finished".into()));
            };
            let text = String::from_utf8_lossy(&out).replace('\r', "");
            Ok((text.trim_matches('\n').to_string(), rc as i32))
        })
    }

    pub fn run(&mut self, cmd: &str, timeout: Duration) -> Result<(String, i32)> {
        self.exec_with_stdin(cmd, &[], timeout)
    }

    pub fn ok(&mut self, cmd: &str, timeout: Duration) -> Result<String> {
        let (out, rc) = self.run(cmd, timeout)?;
        if rc != 0 {
            let detail = out.lines().last().unwrap_or("").to_string();
            return Err(Error::Net(format!("`{cmd}` failed ({rc}): {detail}")));
        }
        Ok(out)
    }

    /// Streams `data` over SSH exec into `remote.new`, checks its sha256, and renames it atomically.
    pub fn push(&mut self, data: &[u8], remote: &str, rep: &Reporter) -> Result<()> {
        let new = format!("{remote}.new");
        let q_new = posix_shell_quote(&new)?;
        let q_remote = posix_shell_quote(remote)?;
        let cmd = format!("cat > {q_new}");
        let start = Instant::now();
        let rc = self.rt.block_on(async {
            let mut channel = tokio::time::timeout(IO_TIMEOUT, self.handle.channel_open_session())
                .await
                .map_err(|_| Error::Net("SSH timed out opening upload channel".into()))?
                .map_err(|e| Error::Net(format!("SSH upload channel error: {e}")))?;
            tokio::time::timeout(IO_TIMEOUT, channel.exec(true, cmd.as_str()))
                .await
                .map_err(|_| Error::Net("SSH timed out starting upload".into()))?
                .map_err(|e| Error::Net(format!("SSH upload exec error: {e}")))?;

            for (i, chunk) in data.chunks(CHUNK).enumerate() {
                rep.check()?;
                tokio::time::timeout(IO_TIMEOUT, channel.data_bytes(Bytes::copy_from_slice(chunk)))
                    .await
                    .map_err(|_| Error::Net("Wi-Fi connection stalled while copying the image; nothing was written".into()))?
                    .map_err(|e| Error::Net(format!("Wi-Fi connection lost while copying the image ({e}); nothing was written")))?;
                let done = ((i + 1) * CHUNK).min(data.len()) as u64;
                if i % 8 == 7 || done == data.len() as u64 {
                    rep.progress(done, data.len() as u64);
                }
            }
            tokio::time::timeout(IO_TIMEOUT, channel.eof())
                .await
                .map_err(|_| Error::Net("Wi-Fi connection timed out finishing upload; nothing was written".into()))?
                .map_err(|e| Error::Net(format!("Wi-Fi connection lost finishing upload ({e}); nothing was written")))?;

            let mut err_buf = Vec::new();
            let mut code = None;
            let wait_deadline = tokio::time::Instant::now() + Duration::from_secs(60);
            loop {
                let msg = tokio::time::timeout_at(wait_deadline, channel.wait())
                    .await
                    .map_err(|_| Error::Net("timed out waiting for upload to flush; nothing was written".into()))?;
                let Some(msg) = msg else { break };
                match msg {
                    ChannelMsg::Data { data } | ChannelMsg::ExtendedData { data, .. } => {
                        err_buf.extend_from_slice(&data);
                    }
                    ChannelMsg::ExitStatus { exit_status } => code = Some(exit_status),
                    _ => {}
                }
            }
            let Some(rc) = code else {
                return Err(Error::Net("Wi-Fi connection closed before upload finished; nothing was written".into()));
            };
            if rc != 0 {
                let detail = String::from_utf8_lossy(&err_buf);
                return Err(Error::Net(format!("copying {remote} failed ({rc}): {}", detail.trim())));
            }
            Ok(rc)
        })?;
        let _ = rc;
        let secs = start.elapsed().as_secs_f64().max(0.001);
        rep.log(format!(
            "copied {} bytes over Wi-Fi in {secs:.1} s ({:.2} MB/s)",
            data.len(),
            data.len() as f64 / secs / 1e6
        ));
        let want = crate::sha256_hex(data);
        let out = self.ok(&format!("sha256sum {q_new}"), Duration::from_secs(120))?;
        if !out.lines().any(|l| l.starts_with(&format!("{want} "))) {
            return Err(Error::Net(format!("{new} on the player does not match (sha256 expected {want})")));
        }
        let out = self.ok(&format!("mv {q_new} {q_remote} && sha256sum {q_remote}"), Duration::from_secs(120))?;
        if !out.lines().any(|l| l.starts_with(&format!("{want} "))) {
            return Err(Error::Net(format!("{remote} on the player does not match (sha256 expected {want})")));
        }
        Ok(())
    }

    /// Streams raw stdout bytes from `cmd` without altering CR/LF newlines.
    pub fn read_raw(&mut self, cmd: &str, timeout: Duration) -> Result<Vec<u8>> {
        let deadline = tokio::time::Instant::now() + timeout;
        self.rt.block_on(async {
            let mut channel = tokio::time::timeout_at(deadline, self.handle.channel_open_session())
                .await
                .map_err(|_| Error::Net("SSH command timed out opening channel".into()))?
                .map_err(|e| Error::Net(format!("SSH channel error: {e}")))?;
            tokio::time::timeout_at(deadline, channel.exec(true, cmd))
                .await
                .map_err(|_| Error::Net("SSH command timed out starting".into()))?
                .map_err(|e| Error::Net(format!("SSH exec error: {e}")))?;
            tokio::time::timeout_at(deadline, channel.eof())
                .await
                .map_err(|_| Error::Net("SSH command timed out sending EOF".into()))?
                .map_err(|e| Error::Net(format!("SSH EOF error: {e}")))?;

            let mut out = Vec::new();
            let mut err = Vec::new();
            let mut code = None;
            loop {
                let msg = tokio::time::timeout_at(deadline, channel.wait())
                    .await
                    .map_err(|_| {
                        Error::Net(format!(
                            "no answer from {} within {} s",
                            host_label(&self.host, self.port),
                            timeout.as_secs()
                        ))
                    })?;
                let Some(msg) = msg else { break };
                match msg {
                    ChannelMsg::Data { data } => out.extend_from_slice(&data),
                    ChannelMsg::ExtendedData { data, .. } => err.extend_from_slice(&data),
                    ChannelMsg::ExitStatus { exit_status } => code = Some(exit_status),
                    _ => {}
                }
            }
            let Some(rc) = code else {
                return Err(Error::Net("SSH connection closed before command finished".into()));
            };
            if rc != 0 {
                let detail = String::from_utf8_lossy(&err);
                return Err(Error::Net(format!("`{cmd}` failed ({rc}): {}", detail.trim())));
            }
            Ok(out)
        })
    }
}

impl RemoteShell for SshSession {
    fn run(&mut self, cmd: &str, timeout: Duration) -> Result<(String, i32)> {
        SshSession::run(self, cmd, timeout)
    }

    fn stream_upload(
        &mut self,
        reader: &mut dyn Read,
        remote_path: &str,
        size: u64,
        on_progress: &mut dyn FnMut(u64) -> Result<()>,
    ) -> Result<()> {
        let quoted = posix_shell_quote(remote_path)?;
        let cmd = format!("cat > {quoted}");
        self.rt.block_on(async {
            let mut channel = tokio::time::timeout(IO_TIMEOUT, self.handle.channel_open_session())
                .await
                .map_err(|_| Error::Net("SSH timed out opening upload channel".into()))?
                .map_err(|e| Error::Net(format!("SSH upload channel error: {e}")))?;
            tokio::time::timeout(IO_TIMEOUT, channel.exec(true, cmd.as_str()))
                .await
                .map_err(|_| Error::Net("SSH timed out starting upload".into()))?
                .map_err(|e| Error::Net(format!("SSH upload exec error: {e}")))?;

            let mut buf = vec![0u8; CHUNK];
            let mut sent = 0u64;
            let mut chunk_idx = 0usize;
            loop {
                on_progress(sent)?;
                let n = reader.read(&mut buf)?;
                if n == 0 {
                    break;
                }
                tokio::time::timeout(IO_TIMEOUT, channel.data_bytes(Bytes::copy_from_slice(&buf[..n])))
                    .await
                    .map_err(|_| Error::Net(format!("Wi-Fi connection stalled while uploading {remote_path}")))?
                    .map_err(|e| Error::Net(format!("Wi-Fi connection lost while uploading {remote_path} ({e})")))?;
                sent += n as u64;
                chunk_idx += 1;
                if chunk_idx.is_multiple_of(4) || sent >= size {
                    on_progress(sent)?;
                }
            }
            on_progress(sent)?;

            tokio::time::timeout(IO_TIMEOUT, channel.eof())
                .await
                .map_err(|_| Error::Net("Wi-Fi connection timed out finishing upload".into()))?
                .map_err(|e| Error::Net(format!("Wi-Fi connection lost finishing upload ({e})")))?;

            let mut err_buf = Vec::new();
            let mut code = None;
            let wait_deadline = tokio::time::Instant::now() + Duration::from_secs(60);
            loop {
                let msg = tokio::time::timeout_at(wait_deadline, channel.wait())
                    .await
                    .map_err(|_| Error::Net("timed out waiting for upload to flush".into()))?;
                let Some(msg) = msg else { break };
                match msg {
                    ChannelMsg::Data { data } | ChannelMsg::ExtendedData { data, .. } => {
                        err_buf.extend_from_slice(&data);
                    }
                    ChannelMsg::ExitStatus { exit_status } => code = Some(exit_status),
                    _ => {}
                }
            }
            let Some(rc) = code else {
                return Err(Error::Net("Wi-Fi connection closed before upload finished".into()));
            };
            if rc != 0 {
                let detail = String::from_utf8_lossy(&err_buf);
                return Err(Error::Net(format!("copying {remote_path} failed ({rc}): {}", detail.trim())));
            }
            Ok(())
        })
    }

    fn download_bytes(&mut self, remote_path: &str, timeout: Duration) -> Result<Vec<u8>> {
        let quoted = posix_shell_quote(remote_path)?;
        self.read_raw(&format!("cat {quoted}"), timeout)
    }
}
