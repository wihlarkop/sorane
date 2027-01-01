# Sorane Next — Cryptographic Signing & OTA Verification Spec (#75)

Status: **OTA remains disabled** in `configs/disc_defconfig` (`# BR2_PACKAGE_DISCFW_OTA is not set`) until offline Ed25519 release keys are generated, public keys are embedded in target images and the flasher, and the verification flow below is wired and tested on hardware.

See also: `sorane/docs/OTA-REBRAND-SECURITY.md` and Wave 0 §8 public-release gate 1.

---

## 1. Threat Model & Goals

The inherited `src/ota/ota` script verifies only HTTPS transport + `sha256sum` from the same GitHub release endpoint and allows `/run/ota.url` to downgrade to plain HTTP. A compromised release host, account, or local override can substitute an arbitrary squashfs image.

Sorane Next enforces **end-to-end Ed25519 release integrity**:
- Release images are authorized by an **offline Ed25519 private key**, independent of GitHub/CI credentials.
- Every client (`src/ota/ota`, `libsorane` C consumers, and `flasher-app`) parses `ota.txt` strictly and verifies the **exact same canonical payload** before mounting squashfs, arming `try`, or flashing NAND.
- Verification is **fail-closed**: unsigned manifests, half-signed manifests, unknown `keyid`, `-dirty` builds, path traversal names, oversized images, invalid UTC dates, duplicate/unknown keys, and anti-rollback downgrades are all rejected.

---

## 2. Manifest Format (`ota.txt`)

`ota.txt` is a single ASCII line, **≤ 1024 bytes** (matching `dd if="$1" bs=1024 count=1` in `src/ota/ota`), ending with an optional `\n` or `\r\n`. Fields are space-separated `key=value` pairs.

| Key | Required | Validation |
|---|---|---|
| `name` | yes | `^discfw-[0-9A-Za-z.-]+\.squashfs$`, length `< 128`, no `..`, `/`, or `\` |
| `sha256` | yes | Exact 64 lowercase hex chars (`[0-9a-f]{64}`) |
| `size` | yes | Decimal integer `1..100663296` (96 MiB max, matches `src/ota/ota` and `board/disc/post-image.sh`), no leading zeros |
| `built` | yes | Exact UTC `YYYY-MM-DDTHH:MM:SSZ` with strict Gregorian calendar and time ranges |
| `commit` | yes | `^[0-9a-f]{7,40}(-dirty)?$`; `-dirty` rejected in release policy (`require_clean=true`) |
| `version` | no | Empty/absent, or semver `^v?[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?(\+[0-9A-Za-z.-]+)?$` (no empty dot segments) |
| `seq` | no | Unsigned decimal `uint64` anti-rollback sequence number (no leading zeros except single `0`) |
| `keyid` | signed* | Exact 16 lowercase hex chars: first 8 bytes of `SHA-256(raw_ed25519_pubkey_32_bytes)` |
| `sig` | signed* | Exact 128 lowercase hex chars: 64-byte raw Ed25519 signature over the canonical payload |

\* In release mode both `keyid` and `sig` are mandatory. At parse time, providing only one of `keyid` or `sig` is always rejected (`SOR_OTA_ERR_UNSIGNED`).

Parser safety rules (shared by `src/sorane/ota_manifest.c` and `tools/sorane-sign.py`):
- Reject manifests larger than 1024 bytes (`SOR_OTA_ERR_TOO_LARGE`).
- Reject embedded NUL, CR, LF, non-printable ASCII, or extra lines (`SOR_OTA_ERR_SYNTAX`).
- Reject unknown keys (`SOR_OTA_ERR_UNKNOWN_KEY`) and duplicate keys (`SOR_OTA_ERR_DUPLICATE_KEY`) to eliminate parser-differential smuggling between shell, C, Python, and Rust.
- Reject uppercase hex in `sha256`, `keyid`, and `sig`.

### Reference C Implementation
- Header: `src/sorane/include/sorane/ota_manifest.h`
- Implementation: `src/sorane/ota_manifest.c`
- Unit tests: `src/sorane/test_ota_manifest.c`

Pure ISO C11, zero LVGL dependencies, zero dynamic allocation.

---

## 3. Canonical Signing Payload (Byte-for-Byte Spec)

All tools sign and verify **the exact ASCII/UTF-8 bytes below** — fixed key order, LF (`0x0A`) line endings, trailing LF, **NO `sig=` line**, empty values emitted explicitly when optional fields are absent:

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

Notes:
- `sorane-ota-v1` is a domain separator preventing cross-protocol signature replay.
- `keyid` is inside the signed payload to prevent key-ID substitution.
- Reordering keys in `ota.txt` does **not** change the canonical payload.
- If `seq` is absent (`has_seq == false`), emit `seq=\n`. If `seq` is present with value `0`, emit `seq=0\n`.
- Never sign or verify truncated output: in C, callers **must** check `ret > 0 && (size_t)ret < cap` after calling `sor_ota_canonical_payload()`.
- Key ID derivation: export the Ed25519 public key as SubjectPublicKeyInfo DER (always 44 bytes: fixed 12-byte prefix `302a300506032b6570032100` + 32-byte raw public key), then take `SHA-256(der[12:])[:8]` formatted as 16 lowercase hex chars.

### Signing Tool (`tools/sorane-sign.py`)

Uses `openssl` (`genpkey -algorithm ED25519`, `pkeyutl -sign -rawin`, `pkeyutl -verify -rawin`) — zero custom crypto:

```sh
# Generate an offline release keypair (DO NOT run inside a git working tree to commit!)
python3 tools/sorane-sign.py keygen --out-dir /secure/offline/sorane-keys

# Sign a built squashfs image and write ota.txt
python3 tools/sorane-sign.py sign \
    --key /secure/offline/sorane-keys/sorane-ota.key.pem \
    --image output/images/sorane-1.3.0.squashfs \
    --commit deadbeef1234 \
    --version v1.3.0 \
    --seq 1 \
    --out output/images/ota.txt

# Verify manifest signature and image hash/size
python3 tools/sorane-sign.py verify \
    --pubkey sorane-ota.pub.pem \
    --manifest output/images/ota.txt \
    --image output/images/sorane-1.3.0.squashfs \
    --require-clean
```

**Never commit private keys (`*.key.pem`).** Only public keys (`*.pub.pem`) and their 16-hex `keyid` belong in the repository.

---

## 4. Integration Outline: `src/ota/ota` (Before Re-Enabling OTA)

> Do **not** apply this patch until signing keys are generated and `BR2_PACKAGE_DISCFW_OTA` is intentionally re-enabled.

Required changes to `src/ota/ota`:

1. **Disable `/run/ota.url` plain-HTTP override in release builds.**
   - Currently lines 21–22 and 48–49 set `TEST=1` whenever `/run/ota.url` exists, clearing `--proto =https --proto-redir =https`.
   - In release builds (i.e., unless a compile-time/build-time dev flag or explicit non-production marker absent from release images is present), ignore `/run/ota.url` completely and always enforce `--proto =https --proto-redir =https`.
2. **Parse and verify `ota.txt` strictly using `sorane-ota-verify` (tiny C helper built from `ota_manifest.c` + minimal Ed25519 verifier such as Monocypher/libsodium/OpenSSL `pkeyutl -verify -rawin`).**
   - Read trusted public keys from read-only `/usr/share/discfw/ota-keys/*.pub` (inside the verified squashfs rootfs — never from writable `/usr/data`).
   - Enforce `require_signed=1`, `require_clean=1` (reject `-dirty` on release channels), and anti-rollback against installed `seq` (stored in `/etc/discfw-release` or signed build metadata) and `built` when `installed_seq == 0`.
   - Reject missing/unknown `keyid`, duplicate keys, unknown keys, and manifests > 1024 bytes.
3. **Verify signature BEFORE mounting squashfs or arming `try`.**
   - Order in `cmd_download()`:
     1. Download & strictly parse `ota.txt`.
     2. Check release policy (`require_signed`, `require_clean`, allowed `keyid`, anti-rollback).
     3. Verify Ed25519 signature over `sor_ota_canonical_payload()` against `/usr/share/discfw/ota-keys/<keyid>.pub`. **Abort before downloading the image if invalid.**
     4. Download image to `$B/ota.part` with size limit `$SIZE`.
     5. Verify exact `size`, `sha256sum`, and `hsqs` magic.
     6. Only now `mount -t squashfs -o loop,ro` and check `$REQUIRED` and `etc/discfw-release == release_line`.
     7. Write `$B/ota`, move `$B/ota.part` → `$B/rootfs.sqfs`, and `touch $B/try`.
4. **Canonical payload snippet in POSIX `sh` (for reference/diagnostics only — prefer calling the C helper):**
   ```sh
   printf 'sorane-ota-v1\nname=%s\nsha256=%s\nsize=%s\nbuilt=%s\ncommit=%s\nversion=%s\nseq=%s\nkeyid=%s\n' \
       "$NAME" "$SHA" "$SIZE" "$BUILT" "$COMMIT" "$VERSION" "$SEQ" "$KEYID"
   ```
5. **Re-verify before `discflash` in `cmd_finish()`** (optional defense-in-depth): persist `keyid` and `seq` in `$B/ota` alongside `sha256`/`release` or verify the embedded release metadata still matches the signed manifest.
6. **Track `seq` in `/etc/discfw-release`** (e.g., an optional `seq <uint64>` line in `board/disc/post-build.sh`) so subsequent OTA runs enforce monotonic anti-rollback without relying solely on writable `/usr/data`.

---

## 5. Integration Plan: `flasher-app/crates/core/src/release.rs`

Current state of `flasher-app/crates/core/Cargo.toml`:
- Existing crypto crates: `aes = "0.9"`, `cbc = "0.2"`, `hmac = "0.13"`, `pbkdf2 = "0.13"`, `sha2 = "0.11"`.
- **No Ed25519 verification crate is currently present.**

Recommended changes:
1. Add pinned `ed25519-dalek` (exact minor version, e.g., `ed25519-dalek = { version = "2.1", default-features = false, features = ["std"] }` or current audited release matching `sha2` / Rust 1.95 MSRV) to `flasher-app/crates/core/Cargo.toml`. Verify no duplicate conflicting `sha2` issues in `Cargo.lock` (`ed25519-dalek` uses `sha2 0.10` internally while `discfw-flasher-core` uses `sha2 0.11`; Cargo handles both major versions cleanly, or track `ed25519-dalek` 3.x when stable).
2. Embed the trusted Sorane public key table (`&[(&str, [u8; 32])]` mapping 16-hex `keyid` → 32-byte raw Ed25519 public key) as compile-time constants in `crates/core/src/release.rs`.
3. Update `release::latest()` / `release::pick()` to:
   - Fetch the release's `ota.txt` asset (in addition to or replacing `sha256sums.txt`).
   - Strictly parse `ota.txt` with the exact same validation rules as `src/sorane/ota_manifest.c` (max 1024 bytes, exact key set, no duplicates, lowercase hex, valid UTC date, size `1..=100_663_296`).
   - Look up `keyid` in the embedded trusted key table (fail closed if missing or revoked).
   - Construct the exact `sorane-ota-v1\n...` canonical payload bytes and verify the 64-byte raw `sig` via `ed25519_dalek::VerifyingKey::verify_strict()`.
   - Cross-check that the GitHub asset `name` and `size` match `ota.txt`, and pass `ota.txt`'s verified `sha256` to `cache::fetch()`.
   - Keep an explicit, user-visible warning/opt-in flag for local unsigned image files selected from disk (never silently treat unsigned remote releases as verified).
4. Add Rust unit tests sharing the exact canonical payload test vector from `src/sorane/test_ota_manifest.c` to prevent cross-language drift.

---

## 6. Offline Key Management, Rotation & Revocation

### Storage & Generation
- Generate **at least two** Ed25519 keypairs offline on an air-gapped machine (primary signing key + offline backup/next-generation rotation key).
- Store private keys encrypted at rest on separate physical hardware (e.g., encrypted USB / hardware token / paper backup for recovery).
- **Never** upload private keys to GitHub Actions secrets for stable releases; CI builds unsigned artifacts + hashes, maintainer verifies build reproducibility/diff, signs `ota.txt` offline using `tools/sorane-sign.py`, and uploads `ota.txt` to the release.
- (Optional) If automated nightly signing is later wanted, use a **separate, low-trust nightly keyid** that is accepted **only** on the `nightly` channel and never trusted for `stable`.

### Key Rotation
1. Ship a transitional release **N** signed by **old key A**, whose `/usr/share/discfw/ota-keys/` and `flasher-app` embedded trust store contain **both key A and key B**.
2. Once users upgrade to **N**, sign release **N+1** with **new key B**.
3. In a subsequent release **N+2** (signed by **key B**), remove **key A** from the trust store.

### Key Compromise & Revocation
1. Immediately yank/unpublish compromised release assets and disable OTA channel pointers if possible.
2. Remove the compromised `keyid` from `/usr/share/discfw/ota-keys/` and `flasher-app`'s embedded trust store.
3. Ship an emergency release signed with the **pre-positioned backup key B** with a strictly higher `seq` number so devices reject any replay of older compromised-key images.
4. Publish a revocation advisory listing the revoked `keyid`, affected `seq` range, and SHA-256 of the recovery release.

---

## 7. Public-Release Gate Checklist (#75)

Before enabling `BR2_PACKAGE_DISCFW_OTA=y` or publishing a public Sorane Next release:

- [ ] Offline Ed25519 primary and backup keypairs generated (`tools/sorane-sign.py keygen`); private keys stored offline and verified **not** present in git history or CI secrets.
- [ ] Public keys and 16-hex `keyid`s committed to read-only `/usr/share/discfw/ota-keys/` and `flasher-app` trust store.
- [ ] `src/ota/ota` updated to disable `/run/ota.url` plain-HTTP override in release builds.
- [ ] `src/ota/ota` calls strict manifest parser + Ed25519 verifier **before** downloading/mounting squashfs or arming `try`.
- [ ] Anti-rollback `seq` persisted in `/etc/discfw-release` and checked fail-closed (no stripping `seq`).
- [ ] `flasher-app` pins `ed25519-dalek` and verifies `ota.txt` strictly before flashing.
- [ ] Cross-language test vector verified identically across C (`test_ota_manifest.c`), Python (`tools/sorane-sign.py`), `src/ota/ota`, and Rust (`release.rs`).
- [ ] End-to-end negative tests pass on hardware: unsigned rejected, bad sig rejected, wrong `keyid` rejected, `-dirty` rejected, downgrade `seq` rejected, corrupted image rejected.
- [ ] `ota.conf` points to Sorane-controlled HTTPS release endpoints (`wihlarkop/sorane`), not upstream `olegantonyan/discfw`.
