// SPDX-License-Identifier: GPL-3.0-or-later
//! Parsing and verification of signed Sorane OTA manifests.
use ed25519_dalek::{Signature, VerifyingKey};
use sha2::{Digest, Sha256};
use std::collections::HashMap;

/// Release keys compiled into the application.
/// Key ID: 63e583268ac1fd2b (Sorane v1.0.0 Ed25519 release key)
/// Key ID: 3a00ac924303bafb (Sorane Ed25519 release key)
pub const TRUSTED_KEYS: &[[u8; 32]] = &[
    [
        0xfd, 0xc7, 0x94, 0x6a, 0x4f, 0xf0, 0x56, 0x4f, 0xaf, 0x7d, 0x78, 0xe7, 0x22, 0x7f, 0x97,
        0x73, 0xee, 0x78, 0xaf, 0x01, 0x01, 0x4d, 0x82, 0x00, 0xab, 0x18, 0xc2, 0xa9, 0xe1, 0x03,
        0x32, 0x02,
    ],
    [
        0x99, 0x34, 0xee, 0xc3, 0x98, 0xf3, 0x32, 0xf1, 0x69, 0x39, 0xb5, 0x56, 0x57, 0x7d, 0xab,
        0x1e, 0xe6, 0x4c, 0x30, 0x7e, 0x9a, 0x48, 0xa5, 0x80, 0xb3, 0xd3, 0xbf, 0xc4, 0x38, 0xc5,
        0xa2, 0x8c,
    ],
];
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
                    && (v.starts_with("discfw-") || v.starts_with("sorane-"))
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

/// Sign a Sorane OTA manifest using an Ed25519 PKCS#8 PEM private key.
///
/// Emits the single-line, space-separated `ota.txt` format verified by both
/// `manifest::verify()` and on-device `sorane-verify` (`src/sorane/ota_manifest.c`).
#[allow(clippy::too_many_arguments)]
pub fn sign(
    key_pem: &str,
    image_name: &str,
    image_bytes: &[u8],
    version: &str,
    commit: &str,
    seq: u64,
    built: &str,
) -> Result<(String, String), String> {
    use ed25519_dalek::{Signer, SigningKey, pkcs8::DecodePrivateKey};

    let commit = commit.trim().to_ascii_lowercase();
    if commit.ends_with("-dirty") {
        return Err("refusing to sign a dirty commit".into());
    }
    let sk = SigningKey::from_pkcs8_pem(key_pem.trim())
        .map_err(|e| format!("invalid Ed25519 PKCS#8 PEM private key: {e}"))?;
    let pk_bytes = sk.verifying_key().to_bytes();
    let keyid = crate::image::hex(&Sha256::digest(pk_bytes)[..8]);
    let sha256 = crate::image::hex(&Sha256::digest(image_bytes));
    let size = image_bytes.len();
    let built = built.trim();
    let built_owned;
    let built = if built.is_empty() {
        built_owned = utc_now_rfc3339();
        built_owned.as_str()
    } else {
        built
    };

    let payload = format!(
        "sorane-ota-v1\nname={image_name}\nsha256={sha256}\nsize={size}\nbuilt={built}\ncommit={commit}\nversion={version}\nseq={seq}\nkeyid={keyid}\n"
    );
    let sig = crate::image::hex(&sk.sign(payload.as_bytes()).to_bytes());
    let line = format!(
        "name={image_name} sha256={sha256} size={size} built={built} commit={commit} version={version} seq={seq} keyid={keyid} sig={sig}\n"
    );
    // Self-check against the exact parser + strict Ed25519 verifier before returning.
    verify(line.as_bytes(), seq, &[pk_bytes])
        .map_err(|e| format!("generated manifest failed self-verification ({e})"))?;
    Ok((line, keyid))
}

fn utc_now_rfc3339() -> String {
    let secs = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0);
    let days = (secs / 86_400) as i64;
    let tod = secs % 86_400;
    let h = tod / 3_600;
    let m = (tod % 3_600) / 60;
    let s = tod % 60;
    // Howard Hinnant's civil_from_days algorithm (UTC, proleptic Gregorian).
    let z = days + 719_468;
    let era = z.div_euclid(146_097);
    let doe = z.rem_euclid(146_097) as u64;
    let yoe = (doe - doe / 1460 + doe / 36524 - doe / 146_096) / 365;
    let y = yoe as i64 + era * 400;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let d = doy - (153 * mp + 2) / 5 + 1;
    let mo = if mp < 10 { mp + 3 } else { mp - 9 };
    let y = if mo <= 2 { y + 1 } else { y };
    format!("{y:04}-{mo:02}-{d:02}T{h:02}:{m:02}:{s:02}Z")
}

#[cfg(test)]
mod tests {
    use super::*;
    use ed25519_dalek::{SigningKey, pkcs8::EncodePrivateKey};

    #[test]
    fn sign_roundtrips_through_single_line_verify() {
        let sk = SigningKey::from_bytes(&[7u8; 32]);
        let pk = sk.verifying_key().to_bytes();
        let pem = sk
            .to_pkcs8_pem(ed25519_dalek::pkcs8::spki::der::pem::LineEnding::LF)
            .unwrap();
        let (line, keyid) = sign(
            pem.as_str(),
            "discfw-1.0.0-abc1234.squashfs",
            b"fake-squashfs-payload",
            "1.0.0",
            "abc1234",
            1,
            "2026-12-31T09:00:00Z",
        )
        .unwrap();
        assert_eq!(line.lines().count(), 1);
        let parsed = verify(line.as_bytes(), 1, &[pk]).unwrap();
        assert_eq!(parsed.keyid.as_deref(), Some(keyid.as_str()));
        assert_eq!(parsed.version, "1.0.0");
        assert_eq!(parsed.seq, Some(1));
        assert_eq!(verify(line.as_bytes(), 2, &[pk]), Err("downgrade"));
    }

    #[test]
    fn accepts_sorane_prefix_image_name() {
        let sk = SigningKey::from_bytes(&[9u8; 32]);
        let pk = sk.verifying_key().to_bytes();
        let pem = sk
            .to_pkcs8_pem(ed25519_dalek::pkcs8::spki::der::pem::LineEnding::LF)
            .unwrap();
        let (line, _) = sign(
            pem.as_str(),
            "sorane-v1.2.0.squashfs",
            b"fake-sorane-payload",
            "1.2.0",
            "def5678",
            2,
            "2026-12-31T09:00:00Z",
        )
        .unwrap();
        let parsed = verify(line.as_bytes(), 2, &[pk]).unwrap();
        assert_eq!(parsed.name, "sorane-v1.2.0.squashfs");
    }
}
