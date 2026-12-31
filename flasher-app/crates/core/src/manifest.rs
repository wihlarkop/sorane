// SPDX-License-Identifier: GPL-3.0-or-later
//! Parsing and verification of signed Sorane OTA manifests.
use ed25519_dalek::{Signature, VerifyingKey};
use sha2::{Digest, Sha256};
use std::collections::HashMap;

/// Release keys compiled into the application.
/// Key ID: 63e583268ac1fd2b (Sorane v1.0.0 Ed25519 release key)
pub const TRUSTED_KEYS: &[[u8; 32]] = &[[
    0xfd, 0xc7, 0x94, 0x6a, 0x4f, 0xf0, 0x56, 0x4f, 0xaf, 0x7d, 0x78, 0xe7, 0x22, 0x7f, 0x97,
    0x73, 0xee, 0x78, 0xaf, 0x01, 0x01, 0x4d, 0x82, 0x00, 0xab, 0x18, 0xc2, 0xa9, 0xe1, 0x03,
    0x32, 0x02,
]];
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Manifest {
    pub name: String,
    pub sha256: String,
    pub size: u32,
    pub built: String,
    pub commit: String,
    pub version: String,
    pub seq: Option<u64>,
    pub keyid: Option<String>,
    pub sig: Option<String>,
}
fn hex(s: &str, n: usize) -> bool {
    s.len() == n
        && s.bytes()
            .all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b))
}
fn decimal(s: &str, max: usize) -> bool {
    !s.is_empty()
        && s.len() <= max
        && !(s.len() > 1 && s.starts_with('0'))
        && s.bytes().all(|b| b.is_ascii_digit())
}
fn date(s: &str) -> bool {
    let b = s.as_bytes();
    if b.len() != 20
        || b[4] != b'-'
        || b[7] != b'-'
        || b[10] != b'T'
        || b[13] != b':'
        || b[16] != b':'
        || b[19] != b'Z'
    {
        return false;
    }
    let n = |a, z| -> Option<u32> {
        let x = &s[a..z];
        if x.bytes().all(|b| b.is_ascii_digit()) {
            x.parse().ok()
        } else {
            None
        }
    };
    let (Some(y), Some(m), Some(d), Some(h), Some(min), Some(sec)) =
        (n(0, 4), n(5, 7), n(8, 10), n(11, 13), n(14, 16), n(17, 19))
    else {
        return false;
    };
    if y == 0 || !(1..=12).contains(&m) {
        return false;
    }
    let days = [
        31,
        if y % 4 == 0 && (y % 100 != 0 || y % 400 == 0) {
            29
        } else {
            28
        },
        31,
        30,
        31,
        30,
        31,
        31,
        30,
        31,
        30,
        31,
    ];
    d > 0 && d <= days[(m - 1) as usize] && h <= 23 && min <= 59 && sec <= 59
}
fn version(s: &str) -> bool {
    if s.is_empty() {
        return true;
    }
    if s.len() >= 64 {
        return false;
    }
    let s = s.strip_prefix('v').unwrap_or(s);
    let at = s.find(['-', '+']).unwrap_or(s.len());
    let (base, rest) = s.split_at(at);
    let parts: Vec<_> = base.split('.').collect();
    if parts.len() != 3
        || parts
            .iter()
            .any(|p| p.is_empty() || !p.bytes().all(|b| b.is_ascii_digit()))
    {
        return false;
    }
    let valid = |s: &str| {
        !s.is_empty()
            && s.split('.')
                .all(|p| !p.is_empty() && p.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'-'))
    };
    if let Some(s) = rest.strip_prefix('-') {
        let (pre, build) = s.split_once('+').map_or((s, None), |(a, b)| (a, Some(b)));
        valid(pre) && build.is_none_or(valid)
    } else if let Some(s) = rest.strip_prefix('+') {
        valid(s)
    } else {
        rest.is_empty()
    }
}
/// Parse manifest bytes and return the device verifier's rejection names.
pub fn parse(text: &[u8]) -> Result<Manifest, &'static str> {
    if text.len() > 1024 {
        return Err("too_large");
    }
    let text = text
        .strip_suffix(b"\n")
        .map(|s| s.strip_suffix(b"\r").unwrap_or(s))
        .unwrap_or(text);
    if text.is_empty()
        || text
            .iter()
            .any(|&b| b != b' ' && b != b'\t' && !(0x21..=0x7e).contains(&b))
    {
        return Err("syntax");
    }
    let text = std::str::from_utf8(text).map_err(|_| "syntax")?;
    let mut f = HashMap::new();
    for token in text.split([' ', '\t']).filter(|s| !s.is_empty()) {
        let (k, v) = token.split_once('=').ok_or("syntax")?;
        if k.is_empty() {
            return Err("syntax");
        }
        if ![
            "name", "sha256", "size", "built", "commit", "version", "seq", "keyid", "sig",
        ]
        .contains(&k)
        {
            return Err("unknown_key");
        }
        if f.contains_key(k) {
            return Err("duplicate_key");
        }
        let ok = match k {
            "name" => {
                v.len() < 128
                    && v.len() > 16
                    && v.starts_with("discfw-")
                    && v.ends_with(".squashfs")
                    && !v.contains("..")
                    && v.bytes()
                        .all(|b| b.is_ascii_alphanumeric() || b == b'.' || b == b'-')
            }
            "sha256" => hex(v, 64),
            "size" => {
                decimal(v, 9)
                    && !v.starts_with('0')
                    && v.parse::<u32>().is_ok_and(|x| x > 0 && x <= 100663296)
            }
            "built" => date(v),
            "commit" => {
                let x = v.strip_suffix("-dirty").unwrap_or(v);
                (7..=40).contains(&x.len()) && hex(x, x.len())
            }
            "version" => version(v),
            "seq" => decimal(v, 20) && v.parse::<u64>().is_ok(),
            "keyid" => hex(v, 16),
            "sig" => hex(v, 128),
            _ => unreachable!(),
        };
        if !ok {
            return Err(match k {
                "name" => "bad_name",
                "sha256" => "bad_sha256",
                "size" => "bad_size",
                "built" => "bad_built",
                "commit" => "bad_commit",
                "version" => "bad_version",
                "seq" => "bad_seq",
                "keyid" => "bad_keyid",
                _ => "bad_sig",
            });
        }
        f.insert(k, v);
    }
    if f.is_empty() {
        return Err("syntax");
    }
    if ["name", "sha256", "size", "built", "commit"]
        .iter()
        .any(|k| !f.contains_key(k))
    {
        return Err("missing_field");
    }
    if f.contains_key("keyid") != f.contains_key("sig") {
        return Err("unsigned");
    }
    Ok(Manifest {
        name: f["name"].into(),
        sha256: f["sha256"].into(),
        size: f["size"].parse().unwrap(),
        built: f["built"].into(),
        commit: f["commit"].into(),
        version: f.get("version").copied().unwrap_or("").into(),
        seq: f.get("seq").map(|x| x.parse().unwrap()),
        keyid: f.get("keyid").map(|x| (*x).into()),
        sig: f.get("sig").map(|x| (*x).into()),
    })
}
/// Verify signature first, then release cleanliness and anti-rollback policy.
pub fn verify(
    text: &[u8],
    installed_seq: u64,
    keys: &[[u8; 32]],
) -> Result<Manifest, &'static str> {
    let m = parse(text)?;
    let (Some(id), Some(sig)) = (&m.keyid, &m.sig) else {
        return Err("unsigned");
    };
    let key = keys
        .iter()
        .find(|key| crate::image::hex(&Sha256::digest(key)[..8]) == *id)
        .ok_or("unknown_keyid")?;
    let key = VerifyingKey::from_bytes(key).map_err(|_| "unknown_keyid")?;
    let mut raw = [0u8; 64];
    for (i, b) in raw.iter_mut().enumerate() {
        *b = u8::from_str_radix(&sig[i * 2..i * 2 + 2], 16).unwrap();
    }
    let seq = m.seq.map(|s| s.to_string()).unwrap_or_default();
    let payload = format!(
        "sorane-ota-v1\nname={}\nsha256={}\nsize={}\nbuilt={}\ncommit={}\nversion={}\nseq={}\nkeyid={}\n",
        m.name, m.sha256, m.size, m.built, m.commit, m.version, seq, id
    );
    key.verify_strict(payload.as_bytes(), &Signature::from_bytes(&raw))
        .map_err(|_| "bad_sig")?;
    if m.commit.ends_with("-dirty") {
        return Err("dirty");
    }
    if m.seq.ok_or("bad_seq")? < installed_seq {
        return Err("downgrade");
    }
    Ok(m)
}
