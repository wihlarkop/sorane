pub mod client;
pub mod update;

use std::net::Ipv6Addr;
use std::path::PathBuf;

use crate::{Error, Result, cache};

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
