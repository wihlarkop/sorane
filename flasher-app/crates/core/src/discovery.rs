//! Pure-Rust UDP mDNS discovery for Snowsky Disc players on the local Wi-Fi network.

use std::collections::{BTreeMap, HashMap};
use std::net::{IpAddr, Ipv4Addr, SocketAddr, UdpSocket};
use std::time::{Duration, Instant};

use crate::ssh::host_label;

const MDNS_ADDR: Ipv4Addr = Ipv4Addr::new(224, 0, 0, 251);
const MDNS_PORT: u16 = 5353;
const DEFAULT_SCAN_TIMEOUT: Duration = Duration::from_millis(1200);
const MAX_DNS_NAME_JUMPS: usize = 16;

const QTYPE_A: u16 = 1;
const QTYPE_PTR: u16 = 12;
const QTYPE_TXT: u16 = 16;
const QTYPE_SRV: u16 = 33;
const QCLASS_IN: u16 = 1;
const QCLASS_IN_QU: u16 = 0x8001;

const QUERY_SERVICES: &[(&str, u16)] = &[
    ("_discfw._tcp.local", QTYPE_PTR),
    ("_ssh._tcp.local", QTYPE_PTR),
    ("_http._tcp.local", QTYPE_PTR),
    ("snowsky-disk.local", QTYPE_A),
];

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DiscoveredDevice {
    pub name: String,
    pub host: String,
    pub ip: Option<String>,
    pub port: u16,
    pub version: Option<String>,
    pub service: String,
}

impl DiscoveredDevice {
    pub fn connect_target(&self) -> String {
        host_label(&self.host, self.port)
    }

    pub fn display_label(&self) -> String {
        match &self.ip {
            Some(ip) if ip != &self.host => format!("{} ({ip})", self.connect_target()),
            _ => self.connect_target(),
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum DnsRdata {
    Ptr(String),
    Srv { port: u16, target: String },
    Txt(Vec<(String, String)>),
    A(Ipv4Addr),
    Other,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DnsRecord {
    pub name: String,
    pub rtype: u16,
    pub rdata: DnsRdata,
}

#[derive(Debug, Default)]
pub struct DiscoveryAccumulator {
    // service_name -> list of instance names
    ptrs: Vec<(String, String)>,
    // instance_name -> (port, target)
    srvs: HashMap<String, (u16, String)>,
    // instance_name -> txt pairs
    txts: HashMap<String, Vec<(String, String)>>,
    // host_lower -> ipv4
    addrs: HashMap<String, Ipv4Addr>,
    // target_lower -> fallback packet source ipv4
    fallback_ips: HashMap<String, Ipv4Addr>,
}

fn encode_dns_name(buf: &mut Vec<u8>, name: &str) {
    for label in name.trim_end_matches('.').split('.').filter(|s| !s.is_empty()) {
        let bytes = label.as_bytes();
        let len = bytes.len().min(63);
        buf.push(len as u8);
        buf.extend_from_slice(&bytes[..len]);
    }
    buf.push(0);
}

pub fn build_mdns_query(questions: &[(&str, u16)], unicast_response: bool) -> Vec<u8> {
    let mut buf = Vec::with_capacity(128);
    // Transaction ID = 0, Flags = 0 (standard query)
    buf.extend_from_slice(&[0, 0, 0, 0]);
    let qcount = questions.len() as u16;
    buf.extend_from_slice(&qcount.to_be_bytes());
    buf.extend_from_slice(&[0, 0, 0, 0, 0, 0]); // AN, NS, AR = 0
    let qclass = if unicast_response { QCLASS_IN_QU } else { QCLASS_IN };
    for &(name, qtype) in questions {
        encode_dns_name(&mut buf, name);
        buf.extend_from_slice(&qtype.to_be_bytes());
        buf.extend_from_slice(&qclass.to_be_bytes());
    }
    buf
}

fn read_dns_name(pkt: &[u8], start: usize) -> Option<(String, usize)> {
    let mut pos = start;
    let mut end_pos = None;
    let mut labels = Vec::new();
    let mut jumps = 0usize;

    loop {
        let b = *pkt.get(pos)?;
        if b == 0 {
            let next = end_pos.unwrap_or(pos + 1);
            return Some((labels.join("."), next));
        }
        if (b & 0xC0) == 0xC0 {
            let b2 = *pkt.get(pos + 1)?;
            let ptr = (((b & 0x3F) as usize) << 8) | (b2 as usize);
            if ptr >= pkt.len() || jumps >= MAX_DNS_NAME_JUMPS {
                return None;
            }
            if end_pos.is_none() {
                end_pos = Some(pos + 2);
            }
            pos = ptr;
            jumps += 1;
            continue;
        }
        if (b & 0xC0) != 0 {
            return None;
        }
        let len = b as usize;
        pos += 1;
        let slice = pkt.get(pos..pos + len)?;
        labels.push(String::from_utf8_lossy(slice).into_owned());
        pos += len;
    }
}

fn read_u16(pkt: &[u8], pos: usize) -> Option<u16> {
    let b: [u8; 2] = pkt.get(pos..pos + 2)?.try_into().ok()?;
    Some(u16::from_be_bytes(b))
}

fn parse_txt(rdata: &[u8]) -> Vec<(String, String)> {
    let mut out = Vec::new();
    let mut i = 0;
    while i < rdata.len() {
        let len = rdata[i] as usize;
        i += 1;
        let Some(slice) = rdata.get(i..i + len) else { break };
        i += len;
        let s = String::from_utf8_lossy(slice);
        if let Some((k, v)) = s.split_once('=') {
            out.push((k.trim().to_ascii_lowercase(), v.trim().to_string()));
        } else if !s.is_empty() {
            out.push((s.trim().to_ascii_lowercase(), String::new()));
        }
    }
    out
}

pub fn parse_dns_packet(pkt: &[u8]) -> Option<Vec<DnsRecord>> {
    if pkt.len() < 12 {
        return None;
    }
    let qdcount = read_u16(pkt, 4)? as usize;
    let ancount = read_u16(pkt, 6)? as usize;
    let nscount = read_u16(pkt, 8)? as usize;
    let arcount = read_u16(pkt, 10)? as usize;
    let mut pos = 12usize;

    for _ in 0..qdcount {
        let (_, next) = read_dns_name(pkt, pos)?;
        pos = next.checked_add(4)?;
        if pos > pkt.len() {
            return None;
        }
    }

    let total_rr = ancount.saturating_add(nscount).saturating_add(arcount).min(256);
    let mut records = Vec::new();
    for _ in 0..total_rr {
        if pos >= pkt.len() {
            break;
        }
        let (name, after_name) = read_dns_name(pkt, pos)?;
        let rtype = read_u16(pkt, after_name)?;
        let _rclass = read_u16(pkt, after_name + 2)?;
        let _ttl_hi = read_u16(pkt, after_name + 4)?;
        let _ttl_lo = read_u16(pkt, after_name + 6)?;
        let rdlen = read_u16(pkt, after_name + 8)? as usize;
        let rdata_start = after_name + 10;
        let rdata_end = rdata_start.checked_add(rdlen)?;
        let rdata_slice = pkt.get(rdata_start..rdata_end)?;

        let rdata = match rtype {
            QTYPE_PTR => read_dns_name(pkt, rdata_start)
                .map(|(target, _)| DnsRdata::Ptr(target))
                .unwrap_or(DnsRdata::Other),
            QTYPE_SRV if rdlen >= 6 => {
                let port = read_u16(pkt, rdata_start + 4)?;
                read_dns_name(pkt, rdata_start + 6)
                    .map(|(target, _)| DnsRdata::Srv { port, target })
                    .unwrap_or(DnsRdata::Other)
            }
            QTYPE_TXT => DnsRdata::Txt(parse_txt(rdata_slice)),
            QTYPE_A if rdlen == 4 => DnsRdata::A(Ipv4Addr::new(
                rdata_slice[0],
                rdata_slice[1],
                rdata_slice[2],
                rdata_slice[3],
            )),
            _ => DnsRdata::Other,
        };

        records.push(DnsRecord { name, rtype, rdata });
        pos = rdata_end;
    }

    Some(records)
}

fn is_disc_match(service: &str, instance: &str, target: &str, txt: &[(String, String)]) -> bool {
    let svc_l = service.to_ascii_lowercase();
    if svc_l.starts_with("_discfw._tcp") {
        return true;
    }
    let inst_l = instance.to_ascii_lowercase();
    let tgt_l = target.to_ascii_lowercase();
    if inst_l.contains("snowsky-disk")
        || inst_l.contains("snowsky")
        || inst_l.contains("discfw")
        || tgt_l.contains("snowsky-disk")
        || tgt_l.contains("snowsky")
        || tgt_l.contains("discfw")
    {
        return true;
    }
    txt.iter().any(|(k, v)| {
        let vl = v.to_ascii_lowercase();
        (k == "model" || k == "product" || k == "device")
            && (vl.contains("snowsky") || vl.contains("disc"))
    })
}

fn normalize_host(s: &str) -> String {
    s.trim().trim_end_matches('.').to_string()
}

fn friendly_name(instance: &str, service: &str, host: &str) -> String {
    let svc_suffix = format!(".{}", normalize_host(service));
    let inst_norm = normalize_host(instance);
    let stripped = inst_norm
        .strip_suffix(&svc_suffix)
        .unwrap_or(&inst_norm)
        .trim();
    if !stripped.is_empty() {
        return stripped.to_string();
    }
    host.strip_suffix(".local").unwrap_or(host).to_string()
}

impl DiscoveryAccumulator {
    pub fn ingest_packet(&mut self, pkt: &[u8], source_ip: Option<IpAddr>) {
        let Some(records) = parse_dns_packet(pkt) else {
            return;
        };
        let src_v4 = match source_ip {
            Some(IpAddr::V4(ip)) if !ip.is_unspecified() && !ip.is_loopback() => Some(ip),
            _ => None,
        };
        for rr in records {
            let name_l = normalize_host(&rr.name).to_ascii_lowercase();
            match rr.rdata {
                DnsRdata::Ptr(inst) => {
                    let inst_norm = normalize_host(&inst);
                    self.ptrs.push((name_l, inst_norm));
                }
                DnsRdata::Srv { port, target } => {
                    let tgt = normalize_host(&target);
                    if let Some(ip) = src_v4 {
                        self.fallback_ips.entry(tgt.to_ascii_lowercase()).or_insert(ip);
                    }
                    self.srvs.insert(name_l, (port, tgt));
                }
                DnsRdata::Txt(kv) => {
                    self.txts.entry(name_l).or_default().extend(kv);
                }
                DnsRdata::A(ip) => {
                    self.addrs.insert(name_l, ip);
                }
                DnsRdata::Other => {}
            }
        }
    }

    pub fn devices(&self) -> Vec<DiscoveredDevice> {
        // Keyed by lowercase canonical host (or IP) so _discfw._tcp and _ssh._tcp merge cleanly.
        let mut by_host: BTreeMap<String, DiscoveredDevice> = BTreeMap::new();

        for (svc, inst) in &self.ptrs {
            let inst_l = inst.to_ascii_lowercase();
            let (port, target) = self
                .srvs
                .get(&inst_l)
                .cloned()
                .unwrap_or((22, String::new()));
            let txt = self.txts.get(&inst_l).map(Vec::as_slice).unwrap_or(&[]);
            if !is_disc_match(svc, inst, &target, txt) {
                continue;
            }
            let target_l = target.to_ascii_lowercase();
            let ip = self
                .addrs
                .get(&target_l)
                .or_else(|| self.fallback_ips.get(&target_l))
                .map(|ip| ip.to_string());
            let host = if !target.is_empty() {
                target.clone()
            } else if let Some(ip_str) = &ip {
                ip_str.clone()
            } else {
                continue;
            };
            let version = txt
                .iter()
                .find(|(k, _)| k == "version")
                .map(|(_, v)| v.clone())
                .filter(|v| !v.is_empty());
            let svc_short = svc.strip_suffix(".local").unwrap_or(svc).to_string();
            let dev = DiscoveredDevice {
                name: friendly_name(inst, svc, &host),
                host: host.clone(),
                ip,
                port: if port == 0 { 22 } else { port },
                version,
                service: svc_short,
            };

            let key = host.to_ascii_lowercase();
            match by_host.get_mut(&key) {
                Some(existing) => {
                    if existing.ip.is_none() {
                        existing.ip = dev.ip;
                    }
                    if existing.version.is_none() {
                        existing.version = dev.version;
                    }
                    if dev.service == "_discfw._tcp" {
                        existing.service = dev.service;
                        existing.port = dev.port;
                    }
                }
                None => {
                    by_host.insert(key, dev);
                }
            }
        }

        // Also include direct snowsky-disk*.local A records if no PTR/SRV was received.
        for (host_l, ip) in &self.addrs {
            if (host_l.starts_with("snowsky-disk") || host_l.contains("discfw"))
                && !by_host.contains_key(host_l)
            {
                let name = host_l.strip_suffix(".local").unwrap_or(host_l).to_string();
                by_host.insert(
                    host_l.clone(),
                    DiscoveredDevice {
                        name,
                        host: host_l.clone(),
                        ip: Some(ip.to_string()),
                        port: 22,
                        version: None,
                        service: "mdns".into(),
                    },
                );
            }
        }

        by_host.into_values().collect()
    }
}

fn primary_local_ipv4() -> Option<Ipv4Addr> {
    let s = UdpSocket::bind("0.0.0.0:0").ok()?;
    s.connect("8.8.8.8:80").ok()?;
    match s.local_addr().ok()?.ip() {
        IpAddr::V4(ip) if !ip.is_unspecified() && !ip.is_loopback() => Some(ip),
        _ => None,
    }
}

fn send_probes(sockets: &[UdpSocket]) {
    let dest = SocketAddr::new(IpAddr::V4(MDNS_ADDR), MDNS_PORT);
    let q_qu = build_mdns_query(QUERY_SERVICES, true);
    let q_qm = build_mdns_query(QUERY_SERVICES, false);
    for sock in sockets {
        let _ = sock.send_to(&q_qu, dest);
        let _ = sock.send_to(&q_qm, dest);
    }
}

/// Probes the local Wi-Fi network over UDP mDNS for Disc players.
pub fn scan_disc_devices(timeout: Option<Duration>) -> std::io::Result<Vec<DiscoveredDevice>> {
    let window = timeout.unwrap_or(DEFAULT_SCAN_TIMEOUT);
    let mut sockets = Vec::new();
    let default_sock = UdpSocket::bind("0.0.0.0:0")?;
    let _ = default_sock.set_multicast_ttl_v4(255);
    let _ = default_sock.set_read_timeout(Some(Duration::from_millis(120)));
    sockets.push(default_sock);

    if let Some(if_ip) = primary_local_ipv4()
        && let Ok(if_sock) = UdpSocket::bind((if_ip, 0))
    {
        let _ = if_sock.set_multicast_ttl_v4(255);
        let _ = if_sock.set_read_timeout(Some(Duration::from_millis(120)));
        sockets.push(if_sock);
    }

    send_probes(&sockets);

    let start = Instant::now();
    let retry_at = Duration::from_millis(350);
    let mut retried = false;
    let mut acc = DiscoveryAccumulator::default();
    let mut buf = [0u8; 4096];

    while start.elapsed() < window {
        if !retried && start.elapsed() >= retry_at {
            send_probes(&sockets);
            retried = true;
        }
        for sock in &sockets {
            match sock.recv_from(&mut buf) {
                Ok((n, src)) => acc.ingest_packet(&buf[..n], Some(src.ip())),
                Err(e)
                    if matches!(
                        e.kind(),
                        std::io::ErrorKind::WouldBlock | std::io::ErrorKind::TimedOut
                    ) => {}
                Err(_) => {}
            }
        }
    }

    Ok(acc.devices())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn push_rr_header(buf: &mut Vec<u8>, name: &str, rtype: u16, rdata: &[u8]) {
        encode_dns_name(buf, name);
        buf.extend_from_slice(&rtype.to_be_bytes());
        buf.extend_from_slice(&QCLASS_IN.to_be_bytes());
        buf.extend_from_slice(&120u32.to_be_bytes());
        buf.extend_from_slice(&(rdata.len() as u16).to_be_bytes());
        buf.extend_from_slice(rdata);
    }

    fn build_sample_response(service: &str, instance: &str, host: &str, ip: Ipv4Addr, port: u16, txt_entries: &[&str]) -> Vec<u8> {
        let mut pkt = vec![
            0, 0, 0x84, 0x00, // ID=0, Response+AA
            0, 0,             // QD=0
            0, 1,             // AN=1 (PTR)
            0, 0,             // NS=0
            0, 3,             // AR=3 (SRV, TXT, A)
        ];

        let mut ptr_rdata = Vec::new();
        encode_dns_name(&mut ptr_rdata, instance);
        push_rr_header(&mut pkt, service, QTYPE_PTR, &ptr_rdata);

        let mut srv_rdata = vec![0, 0, 0, 0];
        srv_rdata.extend_from_slice(&port.to_be_bytes());
        encode_dns_name(&mut srv_rdata, host);
        push_rr_header(&mut pkt, instance, QTYPE_SRV, &srv_rdata);

        let mut txt_rdata = Vec::new();
        for t in txt_entries {
            txt_rdata.push(t.len() as u8);
            txt_rdata.extend_from_slice(t.as_bytes());
        }
        push_rr_header(&mut pkt, instance, QTYPE_TXT, &txt_rdata);

        push_rr_header(&mut pkt, host, QTYPE_A, &ip.octets());
        pkt
    }

    #[test]
    fn builds_valid_mdns_query() {
        let pkt = build_mdns_query(QUERY_SERVICES, true);
        assert_eq!(read_u16(&pkt, 4), Some(4));
        assert_eq!(read_u16(&pkt, 6), Some(0));
        // First question starts with "_discfw"
        assert_eq!(pkt[12], 7);
        assert_eq!(&pkt[13..20], b"_discfw");
    }

    #[test]
    fn parses_discfw_and_filters_unrelated_ssh_hosts() {
        let disc_pkt = build_sample_response(
            "_discfw._tcp.local",
            "snowsky-disk-a4c2._discfw._tcp.local",
            "snowsky-disk-a4c2.local",
            Ipv4Addr::new(192, 168, 1, 42),
            22,
            &["model=FiiO Snowsky Disc", "version=1.0.2"],
        );
        let ssh_disc_pkt = build_sample_response(
            "_ssh._tcp.local",
            "snowsky-disk-a4c2._ssh._tcp.local",
            "snowsky-disk-a4c2.local",
            Ipv4Addr::new(192, 168, 1, 42),
            22,
            &[],
        );
        let random_ssh_pkt = build_sample_response(
            "_ssh._tcp.local",
            "workstation._ssh._tcp.local",
            "workstation.local",
            Ipv4Addr::new(192, 168, 1, 10),
            22,
            &[],
        );

        let mut acc = DiscoveryAccumulator::default();
        acc.ingest_packet(&disc_pkt, None);
        acc.ingest_packet(&ssh_disc_pkt, None);
        acc.ingest_packet(&random_ssh_pkt, None);

        let devs = acc.devices();
        assert_eq!(devs.len(), 1);
        assert_eq!(devs[0].name, "snowsky-disk-a4c2");
        assert_eq!(devs[0].host, "snowsky-disk-a4c2.local");
        assert_eq!(devs[0].ip.as_deref(), Some("192.168.1.42"));
        assert_eq!(devs[0].port, 22);
        assert_eq!(devs[0].version.as_deref(), Some("1.0.2"));
        assert_eq!(devs[0].service, "_discfw._tcp");
        assert_eq!(devs[0].display_label(), "snowsky-disk-a4c2.local (192.168.1.42)");
    }

    #[test]
    fn handles_compressed_names_and_rejects_pointer_loops() {
        // Packet with compression pointer loop at offset 12 -> points to 12.
        let mut loop_pkt = vec![0, 0, 0x84, 0, 0, 0, 0, 1, 0, 0, 0, 0];
        loop_pkt.extend_from_slice(&[0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 10, 0, 4, 1, 2, 3, 4]);
        assert!(parse_dns_packet(&loop_pkt).is_none());

        // Valid compressed PTR: question "_ssh._tcp.local" at offset 12, answer name points to offset 12 (0xC00C).
        let mut pkt = build_mdns_query(&[("_ssh._tcp.local", QTYPE_PTR)], false);
        // Set Response + ANCOUNT=1
        pkt[2] = 0x84;
        pkt[7] = 1;
        // Answer name = pointer to offset 12
        pkt.extend_from_slice(&[0xC0, 0x0C]);
        pkt.extend_from_slice(&QTYPE_PTR.to_be_bytes());
        pkt.extend_from_slice(&QCLASS_IN.to_be_bytes());
        pkt.extend_from_slice(&120u32.to_be_bytes());
        let mut rdata = Vec::new();
        encode_dns_name(&mut rdata, "snowsky-disk-beef");
        // Compress suffix ". _ssh._tcp.local" using pointer to offset 12!
        rdata.pop(); // remove trailing 0
        rdata.extend_from_slice(&[0xC0, 0x0C]);
        pkt.extend_from_slice(&(rdata.len() as u16).to_be_bytes());
        pkt.extend_from_slice(&rdata);

        let recs = parse_dns_packet(&pkt).unwrap();
        assert_eq!(recs.len(), 1);
        assert_eq!(recs[0].name, "_ssh._tcp.local");
        assert_eq!(
            recs[0].rdata,
            DnsRdata::Ptr("snowsky-disk-beef._ssh._tcp.local".into())
        );
    }

    #[test]
    fn uses_source_ip_fallback_when_a_record_absent() {
        let mut pkt = vec![0, 0, 0x84, 0, 0, 0, 0, 1, 0, 0, 0, 1];
        let mut ptr = Vec::new();
        encode_dns_name(&mut ptr, "snowsky-disk-1234._ssh._tcp.local");
        push_rr_header(&mut pkt, "_ssh._tcp.local", QTYPE_PTR, &ptr);

        let mut srv = vec![0, 0, 0, 0];
        srv.extend_from_slice(&2222u16.to_be_bytes());
        encode_dns_name(&mut srv, "snowsky-disk-1234.local");
        push_rr_header(&mut pkt, "snowsky-disk-1234._ssh._tcp.local", QTYPE_SRV, &srv);

        let mut acc = DiscoveryAccumulator::default();
        acc.ingest_packet(&pkt, Some(IpAddr::V4(Ipv4Addr::new(10, 0, 0, 77))));
        let devs = acc.devices();
        assert_eq!(devs.len(), 1);
        assert_eq!(devs[0].host, "snowsky-disk-1234.local");
        assert_eq!(devs[0].ip.as_deref(), Some("10.0.0.77"));
        assert_eq!(devs[0].connect_target(), "snowsky-disk-1234.local:2222");
    }
}
