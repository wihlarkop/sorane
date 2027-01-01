pub mod client;
pub mod hotreload;
pub mod preset_pack;
pub mod settings_backup;
pub mod sky_preset;
pub mod sync;
pub mod theme_studio;
pub mod update;

use std::io::Read;
use std::net::Ipv6Addr;
use std::path::PathBuf;
use std::time::Duration;

use crate::{Error, Result, cache};

/// POSIX single-quote escaping for arbitrary UTF-8 strings (rejects NUL bytes).
pub fn posix_shell_quote(s: &str) -> Result<String> {
    if s.bytes().any(|b| b == 0) {
        return Err(Error::Image("path contains NUL byte".into()));
    }
    let mut out = String::with_capacity(s.len() + 2);
    out.push('\'');
    for ch in s.chars() {
        if ch == '\'' {
            out.push_str("'\\''");
        } else {
            out.push(ch);
        }
    }
    out.push('\'');
    Ok(out)
}

/// Transport abstraction over an authenticated SSH shell for sync and backup operations.
pub trait RemoteShell {
    fn run(&mut self, cmd: &str, timeout: Duration) -> Result<(String, i32)>;

    fn ok(&mut self, cmd: &str, timeout: Duration) -> Result<String> {
        let (out, rc) = self.run(cmd, timeout)?;
        if rc != 0 {
            let detail = out.lines().last().unwrap_or("").to_string();
            return Err(Error::Net(format!("`{cmd}` failed ({rc}): {detail}")));
        }
        Ok(out)
    }

    fn stream_upload(
        &mut self,
        reader: &mut dyn Read,
        remote_path: &str,
        size: u64,
        on_progress: &mut dyn FnMut(u64) -> Result<()>,
    ) -> Result<()>;

    fn download_bytes(&mut self, remote_path: &str, timeout: Duration) -> Result<Vec<u8>>;
}

pub fn ssh_dir() -> Result<PathBuf> {
    Ok(cache::data_dir()?.join("ssh"))
}

pub fn host_label(host: &str, port: u16) -> String {
    if port == 22 {
        host.to_string()
    } else if host.contains(':') {
        format!("[{host}]:{port}")
    } else {
        format!("{host}:{port}")
    }
}

/// Parses `host`, `host:port`, `[ipv6]`, or `[ipv6]:port` (default port 22).
pub fn parse_host(input: &str) -> Result<(String, u16)> {
    let s = input.trim();
    if s.is_empty() {
        return Err(Error::Net("enter the player's IP address or hostname".into()));
    }
    if s.bytes().any(|b| b.is_ascii_control() || b.is_ascii_whitespace()) {
        return Err(Error::Net("player address must not contain spaces".into()));
    }
    if let Some(rest) = s.strip_prefix('[') {
        let (host, tail) = rest
            .split_once(']')
            .ok_or_else(|| Error::Net(format!("invalid address {s:?}")))?;
        if host.is_empty() {
            return Err(Error::Net(format!("invalid address {s:?}")));
        }
        if tail.is_empty() {
            return Ok((host.to_string(), 22));
        }
        let port_str = tail
            .strip_prefix(':')
            .ok_or_else(|| Error::Net(format!("invalid address {s:?}")))?;
        let port: u16 = port_str
            .parse()
            .ok()
            .filter(|&p| p > 0)
            .ok_or_else(|| Error::Net(format!("invalid port {port_str:?}")))?;
        return Ok((host.to_string(), port));
    }
    if s.parse::<Ipv6Addr>().is_ok() {
        return Ok((s.to_string(), 22));
    }
    if let Some((host, port_str)) = s.rsplit_once(':') {
        if host.is_empty() || host.contains(':') {
            return Err(Error::Net(format!("invalid address {s:?}")));
        }
        let port: u16 = port_str
            .parse()
            .ok()
            .filter(|&p| p > 0)
            .ok_or_else(|| Error::Net(format!("invalid port {port_str:?}")))?;
        return Ok((host.to_string(), port));
    }
    Ok((s.to_string(), 22))
}
