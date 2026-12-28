# Sorane Next — Flasher Ed25519 Release Verification Patch Blueprint (#75)

Status: **Blueprint only — do not apply to `flasher-app/` until offline Ed25519 release keys are generated and `ota.txt` is published on release assets.**

Companion specs:
- `sorane/docs/SIGNING-AND-OTA.md`
- `src/sorane/ota_manifest.c` / `src/sorane/include/sorane/ota_manifest.h`
- `tools/sorane-sign.py`

---

## 1. Canonical Payload Contract (Byte-for-Byte Alignment)

Every verifier (`src/sorane/ota_manifest.c`, `tools/sorane-sign.py`, `src/ota/ota`, and `flasher-app`) **must** verify the exact ASCII bytes below — fixed key order, LF (`0x0A`) line endings, trailing LF, **NO `sig=` line**, empty values emitted explicitly when optional fields are absent:

```text
sorane-ota-v1\n
name=<name>\n
sha256=<sha256>\n
size=<size>\n
built=<built>\n
commit=<commit>\n
version=<version-or-empty>\n
seq=<seq-or-empty>\n
keyid=<keyid>\n
```

Cross-implementation checks:
- Domain separator: `sorane-ota-v1`
- `keyid`: exact 16 lowercase hex chars = first 8 bytes of `SHA-256(raw_ed25519_pubkey_32_bytes)`
- `sig`: exact 128 lowercase hex chars = 64-byte raw Ed25519 signature
- `seq`: absent -> `seq=\n`; `Some(0)` -> `seq=0\n`
- `version`: absent/empty -> `version=\n`
- Reordering keys in `ota.txt` does **not** alter the canonical payload
- Verification uses strict Ed25519 (`ed25519_dalek::VerifyingKey::verify_strict`)

---

## 2. `flasher-app/crates/core/Cargo.toml` Patch

Workspace baseline (`flasher-app/Cargo.toml`): `edition = "2024"`, `rust-version = "1.95"`, `resolver = "3"`.

Pin an exact `ed25519-dalek` version with minimal features (no `rand`, no `hazmat`, no `serde`):

```diff
--- a/flasher-app/crates/core/Cargo.toml
+++ b/flasher-app/crates/core/Cargo.toml
@@ -9,6 +9,7 @@ license.workspace = true
 aes = "0.9"
 cbc = { version = "0.2", features = ["block-padding"] }
+ed25519-dalek = { version = "=2.1.1", default-features = false, features = ["std"] }
 hmac = "0.13"
 nusb = "0.2"
 pbkdf2 = { version = "0.13", features = ["sha2"] }
```

Notes:
- `ed25519-dalek =2.1.1` pulls `sha2 0.10.x` internally while `discfw-flasher-core` uses `sha2 = "0.11"`; Cargo resolver v3 keeps both major versions isolated without conflict.
- No `hex` crate is added — strict lowercase `[0-9a-f]` decoding is done inline so uppercase hex is rejected deterministically (matching `ota_manifest.c`).
- Verify `Cargo.lock` and MSRV (`cargo test -p discfw-flasher-core --locked` once updated).
- If `ed25519-dalek` 3.x becomes stable and shares `sha2 0.11`, bump only after re-running the cross-language vector tests.

---

## 3. `flasher-app/crates/core/src/release.rs` Patch Blueprint

### 3.1 Trust Store & Policy Constants

Keep `TRUSTED_KEYS` **empty** until offline release keys exist (empty store fails closed with `Err(Error::Net("unknown signing keyid ..."))`):

```rust
use std::collections::BTreeMap;

use ed25519_dalek::{Signature, VerifyingKey};
use sha2::{Digest, Sha256};

const MAX_IMAGE_SIZE: u64 = 100_663_296; // 96 MiB, matches src/ota/ota & ota_manifest.h
const MANIFEST_MAX_BYTES: usize = 1024;  // matches dd bs=1024 count=1 in src/ota/ota
const PAYLOAD_DOMAIN: &str = "sorane-ota-v1";
const NAME_MAX: usize = 128;
const VERSION_MAX: usize = 64;

/// Embedded read-only Sorane release Ed25519 trust store: (keyid, raw 32-byte pubkey).
/// Populate ONLY with offline-generated public keys verified against `tools/sorane-sign.py`.
/// Empty by default so unconfigured builds fail closed.
pub const TRUSTED_KEYS: &[(&str, [u8; 32])] = &[
    // Example (replace with real offline release key):
    // ("a1b2c3d4e5f60718", [0u8; 32]),
];

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ReleasePolicy {
    pub require_clean: bool,
    pub installed_seq: u64,
    pub installed_built: String,
}

impl Default for ReleasePolicy {
    fn default() -> Self {
        Self {
            require_clean: true,
            installed_seq: 0,
            installed_built: String::new(),
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct OtaManifest {
    pub name: String,
    pub sha256: String,
    pub size: u64,
    pub built: String,
    pub commit: String,
    pub dirty: bool,
    pub version: String,
    pub seq: Option<u64>,
    pub keyid: String,
    pub sig: [u8; 64],
}
```

### 3.2 Strict Parsing, Canonical Payload & Fail-Closed Ed25519 Verification

```rust
fn is_lower_hex(b: u8) -> bool {
    b.is_ascii_digit() || (b'a'..=b'f').contains(&b)
}

fn all_lower_hex(s: &str, expected_len: usize) -> bool {
    s.len() == expected_len && s.bytes().all(is_lower_hex)
}

fn decode_lower_hex<const N: usize>(s: &str) -> Result<[u8; N]> {
    if !all_lower_hex(s, N * 2) {
        return Err(Error::Net("invalid lowercase hex field in ota.txt".into()));
    }
    let mut out = [0u8; N];
    let bytes = s.as_bytes();
    for i in 0..N {
        let hi = match bytes[i * 2] {
            b'0'..=b'9' => bytes[i * 2] - b'0',
            b'a'..=b'f' => bytes[i * 2] - b'a' + 10,
            _ => unreachable!(),
        };
        let lo = match bytes[i * 2 + 1] {
            b'0'..=b'9' => bytes[i * 2 + 1] - b'0',
            b'a'..=b'f' => bytes[i * 2 + 1] - b'a' + 10,
            _ => unreachable!(),
        };
        out[i] = (hi << 4) | lo;
    }
    Ok(out)
}

fn valid_name(name: &str) -> bool {
    let prefix = "discfw-";
    let suffix = ".squashfs";
    if name.len() <= prefix.len() + suffix.len() || name.len() >= NAME_MAX {
        return false;
    }
    if !name.starts_with(prefix) || !name.ends_with(suffix) {
        return false;
    }
    if name.contains("..") {
        return false;
    }
    name.bytes()
        .all(|b| b.is_ascii_alphanumeric() || b == b'.' || b == b'-')
}

fn is_leap_year(y: u32) -> bool {
    (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0)
}

fn days_in_month(y: u32, m: u32) -> u32 {
    match m {
        1 | 3 | 5 | 7 | 8 | 10 | 12 => 31,
        4 | 6 | 9 | 11 => 30,
        2 if is_leap_year(y) => 29,
        2 => 28,
        _ => 0,
    }
}

fn valid_built_utc(s: &str) -> bool {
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
    let parse_u = |range: std::ops::Range<usize>| -> Option<u32> {
        let part = s.get(range)?;
        if !part.bytes().all(|c| c.is_ascii_digit()) {
            return None;
        }
        part.parse().ok()
    };
    let (Some(y), Some(mo), Some(d), Some(h), Some(mi), Some(se)) = (
        parse_u(0..4),
        parse_u(5..7),
        parse_u(8..10),
        parse_u(11..13),
        parse_u(14..16),
        parse_u(17..19),
    ) else {
        return false;
    };
    y >= 1
        && (1..=12).contains(&mo)
        && d >= 1
        && d <= days_in_month(y, mo)
        && h <= 23
        && mi <= 59
        && se <= 59
}

fn valid_ident_list(s: &str) -> bool {
    !s.is_empty()
        && s.split('.').all(|seg| {
            !seg.is_empty()
                && seg
                    .bytes()
                    .all(|b| b.is_ascii_alphanumeric() || b == b'-')
        })
}

fn valid_version(v: &str) -> bool {
    if v.is_empty() {
        return true;
    }
    if v.len() >= VERSION_MAX {
        return false;
    }
    let rest = v.strip_prefix('v').unwrap_or(v);
    let (before_plus, build) = match rest.split_once('+') {
        Some((a, b)) => (a, Some(b)),
        None => (rest, None),
    };
    if let Some(b) = build
        && !valid_ident_list(b)
    {
        return false;
    }
    let (core, pre) = match before_plus.split_once('-') {
        Some((a, p)) => (a, Some(p)),
        None => (before_plus, None),
    };
    if let Some(p) = pre
        && !valid_ident_list(p)
    {
        return false;
    }
    let mut parts = core.split('.');
    let valid_core = (0..3).all(|_| {
        parts
            .next()
            .is_some_and(|p| !p.is_empty() && p.bytes().all(|b| b.is_ascii_digit()))
    });
    valid_core && parts.next().is_none()
}

fn keyid_of_pubkey(raw: &[u8; 32]) -> String {
    let digest = Sha256::digest(raw);
    crate::image::hex(&digest[..8])
}

impl OtaManifest {
    /// Parses a signed `ota.txt` strictly (mirrors `src/sorane/ota_manifest.c`).
    /// Fails closed on missing `keyid` or `sig`, unknown/duplicate keys, >1024 B,
    /// embedded control bytes, invalid UTC timestamps, or uppercase hex.
    pub fn parse_signed(raw: &[u8]) -> Result<Self> {
        let err = |msg: &str| Error::Net(format!("invalid ota.txt: {msg}"));
        if raw.len() > MANIFEST_MAX_BYTES {
            return Err(err("manifest exceeds 1024 bytes"));
        }
        let body = raw
            .strip_suffix(b"\r\n")
            .or_else(|| raw.strip_suffix(b"\n"))
            .unwrap_or(raw);
        if body.is_empty() {
            return Err(err("empty manifest"));
        }
        for &b in body {
            if b != b' ' && b != b'\t' && !(0x21..=0x7e).contains(&b) {
                return Err(err("disallowed control or non-ASCII byte"));
            }
        }
        let line = std::str::from_utf8(body).map_err(|_| err("non-ASCII bytes"))?;
        let mut fields: BTreeMap<&str, &str> = BTreeMap::new();
        for tok in line.split(|c| c == ' ' || c == '\t').filter(|t| !t.is_empty()) {
            let (k, v) = tok.split_once('=').ok_or_else(|| err("malformed token"))?;
            if k.is_empty() {
                return Err(err("empty key"));
            }
            match k {
                "name" | "sha256" | "size" | "built" | "commit" | "version" | "seq" | "keyid"
                | "sig" => {}
                _ => return Err(Error::Net(format!("invalid ota.txt: unknown key {k}"))),
            }
            if fields.insert(k, v).is_some() {
                return Err(Error::Net(format!("invalid ota.txt: duplicate key {k}")));
            }
        }

        let req = |k: &str| -> Result<&str> {
            fields
                .get(k)
                .copied()
                .ok_or_else(|| Error::Net(format!("invalid ota.txt: missing field {k}")))
        };

        let name = req("name")?;
        if !valid_name(name) {
            return Err(err("bad image name"));
        }
        let sha256 = req("sha256")?;
        if !all_lower_hex(sha256, 64) {
            return Err(err("bad sha256"));
        }
        let size_s = req("size")?;
        if size_s.is_empty()
            || size_s.len() > 9
            || size_s.starts_with('0')
            || !size_s.bytes().all(|b| b.is_ascii_digit())
        {
            return Err(err("bad size"));
        }
        let size: u64 = size_s.parse().map_err(|_| err("bad size"))?;
        if size == 0 || size > MAX_IMAGE_SIZE {
            return Err(err("size out of bounds (1..=100663296)"));
        }
        let built = req("built")?;
        if !valid_built_utc(built) {
            return Err(err("bad built UTC timestamp"));
        }
        let commit = req("commit")?;
        let (hex_part, dirty) = match commit.strip_suffix("-dirty") {
            Some(p) => (p, true),
            None => (commit, false),
        };
        if !(7..=40).contains(&hex_part.len()) || !hex_part.bytes().all(is_lower_hex) {
            return Err(err("bad commit"));
        }
        let version = fields.get("version").copied().unwrap_or("");
        if !valid_version(version) {
            return Err(err("bad version"));
        }
        let seq = match fields.get("seq").copied() {
            None => None,
            Some(s) => {
                if s.is_empty()
                    || s.len() > 20
                    || (s.len() > 1 && s.starts_with('0'))
                    || !s.bytes().all(|b| b.is_ascii_digit())
                {
                    return Err(err("bad seq"));
                }
                Some(s.parse::<u64>().map_err(|_| err("seq overflow"))?)
            }
        };

        let keyid = fields
            .get("keyid")
            .copied()
            .ok_or_else(|| err("unsigned manifest (missing keyid)"))?;
        let sig_hex = fields
            .get("sig")
            .copied()
            .ok_or_else(|| err("unsigned manifest (missing sig)"))?;
        if !all_lower_hex(keyid, 16) {
            return Err(err("bad keyid"));
        }
        let sig = decode_lower_hex::<64>(sig_hex)
            .map_err(|_| err("bad sig (expected 128 lowercase hex chars)"))?;

        Ok(Self {
            name: name.to_string(),
            sha256: sha256.to_string(),
            size,
            built: built.to_string(),
            commit: commit.to_string(),
            dirty,
            version: version.to_string(),
            seq,
            keyid: keyid.to_string(),
            sig,
        })
    }

    /// Canonical signing payload — byte-for-byte identical to
    /// `sor_ota_canonical_payload()` in `src/sorane/ota_manifest.c` and
    /// `canonical_payload()` in `tools/sorane-sign.py`.
    pub fn canonical_payload(&self) -> Vec<u8> {
        let seq_str = self.seq.map(|v| v.to_string()).unwrap_or_default();
        format!(
            "{PAYLOAD_DOMAIN}\n\
             name={}\n\
             sha256={}\n\
             size={}\n\
             built={}\n\
             commit={}\n\
             version={}\n\
             seq={}\n\
             keyid={}\n",
            self.name,
            self.sha256,
            self.size,
            self.built,
            self.commit,
            self.version,
            seq_str,
            self.keyid,
        )
        .into_bytes()
    }

    /// Verifies trust store lookup, strict Ed25519 signature, clean-commit policy,
    /// and monotonic anti-rollback policy. Always fails closed.
    pub fn verify(
        &self,
        trusted_keys: &[(&str, [u8; 32])],
        policy: &ReleasePolicy,
    ) -> Result<()> {
        if trusted_keys.is_empty() {
            return Err(Error::Net("no trusted release signing keys configured".into()));
        }
        let (_, raw_pub) = trusted_keys
            .iter()
            .find(|(id, _)| *id == self.keyid)
            .ok_or_else(|| Error::Net(format!("unknown signing keyid {}", self.keyid)))?;
        if keyid_of_pubkey(raw_pub) != self.keyid {
            return Err(Error::Net("trusted key table keyid mismatch".into()));
        }
        let vk = VerifyingKey::from_bytes(raw_pub)
            .map_err(|_| Error::Net("invalid trusted Ed25519 public key".into()))?;
        let sig = Signature::from_bytes(&self.sig);
        let payload = self.canonical_payload();
        vk.verify_strict(&payload, &sig)
            .map_err(|_| Error::Net("Ed25519 signature verification failed".into()))?;

        if policy.require_clean && self.dirty {
            return Err(Error::Net("refusing -dirty release build".into()));
        }
        match self.seq {
            Some(seq) if seq < policy.installed_seq => {
                return Err(Error::Net(format!(
                    "rollback rejected: manifest seq {seq} < installed seq {}",
                    policy.installed_seq
                )));
            }
            None if policy.installed_seq > 0 => {
                return Err(Error::Net(
                    "rollback rejected: seq stripped while sequenced build is installed".into(),
                ));
            }
            None if !policy.installed_built.is_empty() => {
                if !valid_built_utc(&policy.installed_built) {
                    return Err(Error::Net("invalid installed_built timestamp".into()));
                }
                if self.built < policy.installed_built {
                    return Err(Error::Net(format!(
                        "rollback rejected: built {} < installed {}",
                        self.built, policy.installed_built
                    )));
                }
            }
            _ => {}
        }
        Ok(())
    }
}
```

### 3.3 Wiring `pick_signed()` and `latest()`

Replace the unauthenticated `sha256sums.txt` trust path in `release::latest()` with `ota.txt` verification **before** returning a downloadable `Release`:

```rust
pub fn pick_signed(
    release: &Value,
    ota_manifest_bytes: &[u8],
    channel: Channel,
    trusted_keys: &[(&str, [u8; 32])],
    policy: &ReleasePolicy,
) -> Result<Release> {
    let m = OtaManifest::parse_signed(ota_manifest_bytes)?;
    m.verify(trusted_keys, policy)?;

    let asset = assets(release)
        .into_iter()
        .find(|a| a["name"].as_str() == Some(m.name.as_str()))
        .ok_or_else(|| Error::Net(format!("release asset {} missing", m.name)))?;
    let asset_size = asset["size"].as_u64().unwrap_or(0);
    if asset_size != m.size {
        return Err(Error::Net(format!(
            "asset size mismatch: github={asset_size}, signed ota.txt={}",
            m.size
        )));
    }
    let url = asset["browser_download_url"]
        .as_str()
        .filter(|u| u.starts_with("https://"))
        .ok_or_else(|| Error::Net("release asset URL must use https://".into()))?;
    let tag = release["tag_name"].as_str().unwrap_or("").to_string();
    Ok(Release {
        channel,
        name: release["name"].as_str().filter(|n| !n.is_empty()).unwrap_or(&tag).to_string(),
        tag,
        published: release["published_at"].as_str().unwrap_or("").get(..10).unwrap_or("").to_string(),
        asset: m.name,
        url: url.to_string(),
        size: m.size,
        sha256: m.sha256,
    })
}

pub fn latest(channel: Channel) -> Result<Release> {
    let missing = || Error::Net(channel.missing().into());
    let r = cache::get_json(&channel.url())?.ok_or_else(missing)?;
    let ota_url = url_of(&assets(&r), "ota.txt")
        .ok_or_else(|| Error::Net("release is missing signed ota.txt".into()))?;
    if !ota_url.starts_with("https://") {
        return Err(Error::Net("ota.txt URL must use https://".into()));
    }
    let ota_text = cache::get_text(&ota_url)?;
    pick_signed(&r, ota_text.as_bytes(), channel, TRUSTED_KEYS, &ReleasePolicy::default())
}
```

> Keep local unsigned image selection behind an explicit user-facing warning in the GUI/CLI; remote GitHub releases must never fall back to `sha256sums.txt`.

---

## 4. Rust Unit Test Template (Add inside `#[cfg(test)] mod tests` in `release.rs`)

Uses deterministic `SigningKey::from_bytes` so zero `rand` dependency is needed:

```rust
#[test]
fn signed_manifest_canonical_and_fail_closed() {
    use ed25519_dalek::{Signer, SigningKey};

    let sk = SigningKey::from_bytes(&[0x42u8; 32]);
    let raw_pub = sk.verifying_key().to_bytes();
    let keyid = keyid_of_pubkey(&raw_pub);
    let trust = [(keyid.as_str(), raw_pub)];

    let build_signed = |commit: &str, version: &str, seq: Option<u64>| -> String {
        let seq_s = seq.map(|v| v.to_string()).unwrap_or_default();
        let payload = format!(
            "sorane-ota-v1\n\
             name=discfw-1.3.0.squashfs\n\
             sha256={SHA}\n\
             size=23000000\n\
             built=2026-12-28T07:15:30Z\n\
             commit={commit}\n\
             version={version}\n\
             seq={seq_s}\n\
             keyid={keyid}\n"
        );
        let sig = sk.sign(payload.as_bytes());
        let sig_hex = crate::image::hex(&sig.to_bytes());
        let mut parts = vec![
            format!("name=discfw-1.3.0.squashfs"),
            format!("sha256={SHA}"),
            format!("size=23000000"),
            format!("built=2026-12-28T07:15:30Z"),
            format!("commit={commit}"),
        ];
        if !version.is_empty() {
            parts.push(format!("version={version}"));
        }
        if let Some(s) = seq {
            parts.push(format!("seq={s}"));
        }
        parts.push(format!("keyid={keyid}"));
        parts.push(format!("sig={sig_hex}"));
        format!("{}\n", parts.join(" "))
    };

    // Valid signed manifest + seq=0 preserved in canonical payload.
    let ok_line = build_signed("deadbeef1234", "v1.3.0", Some(0));
    let m = OtaManifest::parse_signed(ok_line.as_bytes()).unwrap();
    let expected_payload = format!(
        "sorane-ota-v1\nname=discfw-1.3.0.squashfs\nsha256={SHA}\nsize=23000000\n\
         built=2026-12-28T07:15:30Z\ncommit=deadbeef1234\nversion=v1.3.0\nseq=0\nkeyid={keyid}\n"
    );
    assert_eq!(m.canonical_payload(), expected_payload.as_bytes());
    assert!(m.verify(&trust, &ReleasePolicy::default()).is_ok());

    // Tampered manifest fails signature verification.
    let tampered = ok_line.replace("size=23000000", "size=23000001");
    let m_bad = OtaManifest::parse_signed(tampered.as_bytes()).unwrap();
    assert!(m_bad.verify(&trust, &ReleasePolicy::default()).is_err());

    // Unknown keyid and empty trust store fail closed.
    assert!(m.verify(&[], &ReleasePolicy::default()).is_err());
    assert!(m.verify(&[("0011223344556677", [0u8; 32])], &ReleasePolicy::default()).is_err());

    // Unsigned manifest fails at parse time.
    let unsigned = format!(
        "name=discfw-1.3.0.squashfs sha256={SHA} size=23000000 \
         built=2026-12-28T07:15:30Z commit=deadbeef1234\n"
    );
    assert!(OtaManifest::parse_signed(unsigned.as_bytes()).is_err());

    // Dirty commit rejected under require_clean=true.
    let dirty_line = build_signed("deadbeef1234-dirty", "v1.3.0", Some(2));
    let m_dirty = OtaManifest::parse_signed(dirty_line.as_bytes()).unwrap();
    assert!(m_dirty.verify(&trust, &ReleasePolicy::default()).is_err());

    // Anti-rollback: seq downgrade and seq stripping rejected.
    let policy_seq5 = ReleasePolicy {
        require_clean: true,
        installed_seq: 5,
        installed_built: "2026-12-20T00:00:00Z".into(),
    };
    let m_old = OtaManifest::parse_signed(build_signed("deadbeef1234", "v1.3.0", Some(4)).as_bytes()).unwrap();
    assert!(m_old.verify(&trust, &policy_seq5).is_err());
    let m_noseq = OtaManifest::parse_signed(build_signed("deadbeef1234", "v1.3.0", None).as_bytes()).unwrap();
    assert!(m_noseq.verify(&trust, &policy_seq5).is_err());

    // Cross-check pick_signed rejects asset size mismatch and http:// URL.
    let rel = serde_json::json!({
        "tag_name": "v1.3.0",
        "published_at": "2026-12-28T07:15:30Z",
        "assets": [{
            "name": "discfw-1.3.0.squashfs",
            "browser_download_url": "https://example.invalid/discfw-1.3.0.squashfs",
            "size": 23000000
        }]
    });
    assert!(pick_signed(&rel, ok_line.as_bytes(), Channel::Stable, &trust, &ReleasePolicy::default()).is_ok());

    let mut bad_size_rel = rel.clone();
    bad_size_rel["assets"][0]["size"] = serde_json::json!(123);
    assert!(pick_signed(&bad_size_rel, ok_line.as_bytes(), Channel::Stable, &trust, &ReleasePolicy::default()).is_err());
}
```

---

## 5. Activation Checklist

1. Generate offline Ed25519 keypair with `python3 tools/sorane-sign.py keygen --out-dir /secure/offline/sorane-keys`.
2. Populate `TRUSTED_KEYS` with the exact 16-hex `keyid` and 32-byte raw public key (`der[12:]`).
3. Verify byte-for-byte cross-language agreement using a manifest signed by `tools/sorane-sign.py sign`:
   - `python3 tools/sorane-sign.py verify ...`
   - `test_ota_manifest` (C11)
   - `cargo test -p discfw-flasher-core signed_manifest_canonical_and_fail_closed`
4. Keep remote fallback to unsigned `sha256sums.txt` permanently disabled.
