#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Ed25519 signing and verification CLI for Sorane Next OTA manifests (#75).

Zero custom cryptography: delegates all Ed25519 operations to `openssl`
(`genpkey -algorithm ED25519`, `pkeyutl -sign -rawin`, `pkeyutl -verify -rawin`).

Canonical signed payload (byte-for-byte identical to sor_ota_canonical_payload
in src/sorane/ota_manifest.c):

    sorane-ota-v1\\n
    name=<name>\\n
    sha256=<sha256>\\n
    size=<size>\\n
    built=<built>\\n
    commit=<commit>\\n
    version=<version-or-empty>\\n
    seq=<seq-or-empty>\\n
    keyid=<keyid>\\n

NEVER commit private keys to git. Store release signing keys offline.
"""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

MAX_IMAGE_SIZE = 100_663_296  # 96 MiB, matches src/ota/ota & post-image.sh
MANIFEST_MAX_BYTES = 1024     # matches dd bs=1024 count=1 in src/ota/ota
PAYLOAD_DOMAIN = "sorane-ota-v1"
ED25519_SPKI_PREFIX = bytes.fromhex("302a300506032b6570032100")

RE_NAME = re.compile(r"^(?:discfw|sorane)-[0-9A-Za-z.-]+\.squashfs$")
RE_SHA256 = re.compile(r"^[0-9a-f]{64}$")
RE_BUILT = re.compile(r"^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z$")
RE_COMMIT = re.compile(r"^[0-9a-f]{7,40}(-dirty)?$")
RE_VERSION = re.compile(r"^v?[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?(\+[0-9A-Za-z.-]+)?$")
RE_KEYID = re.compile(r"^[0-9a-f]{16}$")
RE_SIG = re.compile(r"^[0-9a-f]{128}$")
ALLOWED_KEYS = {"name", "sha256", "size", "built", "commit", "version", "seq", "keyid", "sig"}
REQUIRED_KEYS = {"name", "sha256", "size", "built", "commit"}


class SigningError(RuntimeError):
    """Raised on validation, policy, or OpenSSL errors. code matches sor_ota_err_name()."""

    def __init__(self, message: str, code: str = "arg"):
        super().__init__(message)
        self.code = code


def _find_openssl() -> str:
    exe = shutil.which("openssl")
    if not exe:
        raise SigningError("openssl not found in PATH")
    return exe


def _run_openssl(args: list[str], *, check: bool = True) -> subprocess.CompletedProcess[bytes]:
    exe = _find_openssl()
    proc = subprocess.run([exe, *args], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if check and proc.returncode != 0:
        err = proc.stderr.decode("utf-8", errors="replace").strip()
        if "ED25519" in err or "algorithm" in err.lower() or "rawin" in err.lower():
            raise SigningError(
                f"openssl does not support Ed25519 rawin operations ({err}). "
                "Install OpenSSL >= 1.1.1 (3.x recommended)."
            )
        raise SigningError(f"openssl failed (exit {proc.returncode}): {err}")
    return proc


def _validate_built(built: str) -> None:
    if not RE_BUILT.match(built):
        raise SigningError(f"invalid built timestamp (expected YYYY-MM-DDTHH:MM:SSZ): {built!r}", "bad_built")
    try:
        dt.datetime.strptime(built, "%Y-%m-%dT%H:%M:%SZ")
    except ValueError as exc:
        raise SigningError(f"invalid calendar date/time in built: {built!r}", "bad_built") from exc


def _validate_name(name: str) -> None:
    if len(name) >= 128 or not RE_NAME.match(name) or ".." in name:
        raise SigningError(f"invalid image name: {name!r}", "bad_name")


def _validate_ident_list(s: str) -> bool:
    return bool(s) and all(bool(seg) for seg in s.split("."))


def _validate_version(version: str) -> None:
    if not version:
        return
    if len(version) >= 64 or not RE_VERSION.match(version):
        raise SigningError(f"invalid semver version: {version!r}", "bad_version")
    rest = version[1:] if version.startswith("v") else version
    if "+" in rest:
        before_plus, build = rest.split("+", 1)
        if not _validate_ident_list(build):
            raise SigningError(f"invalid semver build metadata: {version!r}", "bad_version")
    else:
        before_plus = rest
    if "-" in before_plus:
        _, pre = before_plus.split("-", 1)
        if not _validate_ident_list(pre):
            raise SigningError(f"invalid semver prerelease: {version!r}", "bad_version")


def _validate_size(size: int) -> None:
    if size < 1 or size > MAX_IMAGE_SIZE:
        raise SigningError(f"size out of bounds (1..{MAX_IMAGE_SIZE}): {size}", "bad_size")


def _validate_seq(seq_str: str) -> None:
    if not seq_str.isdigit() or (len(seq_str) > 1 and seq_str.startswith("0")):
        raise SigningError(f"invalid seq: {seq_str!r}", "bad_seq")
    val = int(seq_str)
    if val < 0 or val > (1 << 64) - 1:
        raise SigningError(f"seq out of uint64 range: {seq_str!r}", "bad_seq")


def _derive_pubkey_der_and_keyid(key_path: Path, *, is_private: bool) -> tuple[bytes, str]:
    cmd = ["pkey"]
    if is_private:
        cmd += ["-in", str(key_path), "-pubout", "-outform", "DER"]
    else:
        cmd += ["-pubin", "-in", str(key_path), "-outform", "DER"]
    proc = _run_openssl(cmd)
    der = proc.stdout
    if len(der) != 44 or not der.startswith(ED25519_SPKI_PREFIX):
        raise SigningError(
            f"key {key_path} is not a valid Ed25519 key (unexpected SPKI DER length {len(der)})"
        )
    raw_pub = der[len(ED25519_SPKI_PREFIX) :]
    keyid = hashlib.sha256(raw_pub).hexdigest()[:16]
    return der, keyid


def _sha256_and_size(path: Path) -> tuple[str, int]:
    h = hashlib.sha256()
    size = 0
    with path.open("rb") as f:
        while True:
            chunk = f.read(1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
            size += len(chunk)
    return h.hexdigest(), size


def canonical_payload(fields: dict[str, str]) -> bytes:
    """Builds the exact LF-terminated canonical signing payload (no sig=)."""
    keyid = fields.get("keyid", "")
    if not RE_KEYID.match(keyid):
        raise SigningError(f"invalid keyid for canonical payload: {keyid!r}")
    text = (
        f"{PAYLOAD_DOMAIN}\n"
        f"name={fields['name']}\n"
        f"sha256={fields['sha256']}\n"
        f"size={fields['size']}\n"
        f"built={fields['built']}\n"
        f"commit={fields['commit']}\n"
        f"version={fields.get('version', '')}\n"
        f"seq={fields.get('seq', '')}\n"
        f"keyid={keyid}\n"
    )
    return text.encode("ascii")


def parse_manifest_bytes(data: bytes) -> dict[str, str]:
    """Strictly parses ota.txt bytes matching src/sorane/ota_manifest.c."""
    if len(data) > MANIFEST_MAX_BYTES:
        raise SigningError(f"manifest exceeds {MANIFEST_MAX_BYTES} bytes ({len(data)})", "too_large")
    if data.endswith(b"\r\n"):
        data = data[:-2]
    elif data.endswith(b"\n"):
        data = data[:-1]
    if not data:
        raise SigningError("empty manifest", "syntax")
    for b in data:
        if b in (0x09, 0x20):
            continue
        if b < 0x21 or b > 0x7E:
            raise SigningError(f"disallowed byte 0x{b:02x} in manifest", "syntax")
    line = data.decode("ascii")
    fields: dict[str, str] = {}
    for tok in line.split():
        if "=" not in tok:
            raise SigningError(f"malformed token (missing '='): {tok!r}", "syntax")
        k, v = tok.split("=", 1)
        if not k:
            raise SigningError(f"empty key in token: {tok!r}", "syntax")
        if k not in ALLOWED_KEYS:
            raise SigningError(f"unknown manifest key: {k!r}", "unknown_key")
        if k in fields:
            raise SigningError(f"duplicate manifest key: {k!r}", "duplicate_key")
        fields[k] = v

    missing = REQUIRED_KEYS - fields.keys()
    if missing:
        raise SigningError(f"missing required fields: {', '.join(sorted(missing))}", "missing_field")

    _validate_name(fields["name"])
    if not RE_SHA256.match(fields["sha256"]):
        raise SigningError(f"invalid sha256: {fields['sha256']!r}", "bad_sha256")
    size_s = fields["size"]
    if not size_s.isdigit() or len(size_s) > 9 or size_s.startswith("0"):
        raise SigningError(f"invalid size: {size_s!r}", "bad_size")
    _validate_size(int(size_s))
    _validate_built(fields["built"])
    if not RE_COMMIT.match(fields["commit"]):
        raise SigningError(f"invalid commit: {fields['commit']!r}", "bad_commit")
    _validate_version(fields.get("version", ""))
    if "seq" in fields:
        _validate_seq(fields["seq"])

    has_keyid = "keyid" in fields
    has_sig = "sig" in fields
    if has_keyid != has_sig:
        raise SigningError("incomplete signature metadata (both keyid and sig are required)", "unsigned")
    if has_keyid and not RE_KEYID.match(fields["keyid"]):
        raise SigningError(f"invalid keyid: {fields['keyid']!r}", "bad_keyid")
    if has_sig and not RE_SIG.match(fields["sig"]):
        raise SigningError(f"invalid sig (expected 128 lowercase hex chars): {fields['sig']!r}", "bad_sig")
    return fields


def cmd_keygen(args: argparse.Namespace) -> int:
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    priv = out_dir / "sorane-ota.key.pem"
    pub = out_dir / "sorane-ota.pub.pem"
    if (priv.exists() or pub.exists()) and not args.force:
        raise SigningError(f"key files already exist in {out_dir}; pass --force to overwrite")

    _run_openssl(["genpkey", "-algorithm", "ED25519", "-out", str(priv)])
    try:
        os.chmod(priv, 0o600)
    except OSError:
        pass
    _run_openssl(["pkey", "-in", str(priv), "-pubout", "-out", str(pub)])
    _, keyid = _derive_pubkey_der_and_keyid(pub, is_private=False)
    # The name the trust store wants: board/disc/ota-keys/<keyid>.pub
    store = out_dir / f"{keyid}.pub"
    store.write_bytes(pub.read_bytes())

    print(f"generated Ed25519 keypair in {out_dir}", file=sys.stderr)
    print(f"  private: {priv}", file=sys.stderr)
    print(f"  public:  {pub}", file=sys.stderr)
    print(f"  keyid:   {keyid}", file=sys.stderr)
    print(f"  trust:   copy {store} into board/disc/ota-keys/", file=sys.stderr)
    print(
        "WARNING: NEVER commit private keys (*.key.pem) to git. "
        "Move the private key to offline storage and back it up encrypted.",
        file=sys.stderr,
    )
    return 0


def cmd_sign(args: argparse.Namespace) -> int:
    key_path = Path(args.key)
    img_path = Path(args.image)
    if not key_path.is_file():
        raise SigningError(f"private key not found: {key_path}")
    if not img_path.is_file():
        raise SigningError(f"image not found: {img_path}")

    name = args.name or img_path.name
    _validate_name(name)
    sha256, size = _sha256_and_size(img_path)
    _validate_size(size)

    built = args.built or dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    _validate_built(built)

    commit = args.commit
    if not RE_COMMIT.match(commit):
        raise SigningError(f"invalid commit: {commit!r}")
    if commit.endswith("-dirty") and not args.allow_dirty:
        raise SigningError("refusing to sign a -dirty build (pass --allow-dirty for testing only)")

    version = args.version or ""
    _validate_version(version)

    seq_str = str(args.seq)
    _validate_seq(seq_str)

    _, keyid = _derive_pubkey_der_and_keyid(key_path, is_private=True)
    fields: dict[str, str] = {
        "name": name,
        "sha256": sha256,
        "size": str(size),
        "built": built,
        "commit": commit,
        "keyid": keyid,
    }
    if version:
        fields["version"] = version
    fields["seq"] = seq_str

    payload = canonical_payload(fields)
    with tempfile.TemporaryDirectory() as td:
        pfile = Path(td) / "payload"
        sfile = Path(td) / "sig.bin"
        pfile.write_bytes(payload)
        _run_openssl(
            ["pkeyutl", "-sign", "-inkey", str(key_path), "-rawin", "-in", str(pfile), "-out", str(sfile)]
        )
        sig_bytes = sfile.read_bytes()
    if len(sig_bytes) != 64:
        raise SigningError(f"unexpected Ed25519 signature length: {len(sig_bytes)} (expected 64)")
    sig_hex = sig_bytes.hex()

    parts = [
        f"name={name}",
        f"sha256={sha256}",
        f"size={size}",
        f"built={built}",
        f"commit={commit}",
    ]
    if version:
        parts.append(f"version={version}")
    parts.append(f"seq={seq_str}")
    parts.append(f"keyid={keyid}")
    parts.append(f"sig={sig_hex}")
    line = " ".join(parts) + "\n"
    encoded = line.encode("ascii")
    if len(encoded) > MANIFEST_MAX_BYTES:
        raise SigningError(f"generated manifest exceeds {MANIFEST_MAX_BYTES} bytes ({len(encoded)})")

    if args.out:
        out_path = Path(args.out)
        out_path.write_bytes(encoded)
        print(f"wrote signed manifest: {out_path} (keyid={keyid})", file=sys.stderr)
    else:
        sys.stdout.write(line)
    return 0


def verify_release(data: bytes, pubkeys: dict, installed_seq: int = 0) -> dict[str, str]:
    """What sorane-verify does: pubkeys maps keyid to public key PEM. Returns the manifest's fields."""
    fields = parse_manifest_bytes(data)
    if "sig" not in fields:
        raise SigningError("manifest is unsigned (missing keyid/sig)", "unsigned")
    pub_path = pubkeys.get(fields["keyid"])
    if pub_path is None:
        raise SigningError(f"signed by an unknown key: {fields['keyid']}", "unknown_keyid")

    with tempfile.TemporaryDirectory() as td:
        pfile = Path(td) / "payload"
        sfile = Path(td) / "sig.bin"
        pfile.write_bytes(canonical_payload(fields))
        sfile.write_bytes(bytes.fromhex(fields["sig"]))
        proc = _run_openssl(
            ["pkeyutl", "-verify", "-pubin", "-inkey", str(pub_path), "-rawin", "-in", str(pfile), "-sigfile", str(sfile)],
            check=False,
        )
    if proc.returncode != 0:
        raise SigningError("Ed25519 signature verification FAILED", "bad_sig")

    if fields["commit"].endswith("-dirty"):
        raise SigningError("manifest references a -dirty build", "dirty")
    if "seq" not in fields:
        raise SigningError("manifest has no seq", "bad_seq")
    if int(fields["seq"]) < installed_seq:
        raise SigningError(f"seq {fields['seq']} is older than the installed {installed_seq}", "downgrade")
    return fields


def cmd_verify(args: argparse.Namespace) -> int:
    pub_path = Path(args.pubkey)
    man_path = Path(args.manifest)
    if not pub_path.is_file():
        raise SigningError(f"public key not found: {pub_path}")
    if not man_path.is_file():
        raise SigningError(f"manifest not found: {man_path}")

    _, pub_keyid = _derive_pubkey_der_and_keyid(pub_path, is_private=False)
    fields = verify_release(man_path.read_bytes(), {pub_keyid: pub_path}, args.installed_seq)

    if args.image:
        img_path = Path(args.image)
        if not img_path.is_file():
            raise SigningError(f"image not found: {img_path}")
        sha256, size = _sha256_and_size(img_path)
        if size != int(fields["size"]):
            raise SigningError(f"image size mismatch: actual {size}, manifest {fields['size']}")
        if sha256 != fields["sha256"]:
            raise SigningError(f"image sha256 mismatch: actual {sha256}, manifest {fields['sha256']}")

    print(f"ok: name={fields['name']} keyid={pub_keyid} commit={fields['commit']} seq={fields['seq']}")
    return 0


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        description="Sign and verify Sorane Next Ed25519 OTA manifests (uses openssl)."
    )
    sub = p.add_subparsers(dest="cmd", required=True)

    p_kg = sub.add_parser("keygen", help="Generate a new Ed25519 signing keypair.")
    p_kg.add_argument("--out-dir", required=True, help="Directory for sorane-ota.{key,pub}.pem")
    p_kg.add_argument("--force", action="store_true", help="Overwrite existing key files")
    p_kg.set_defaults(func=cmd_keygen)

    p_s = sub.add_parser("sign", help="Sign a squashfs image and emit ota.txt.")
    p_s.add_argument("--key", required=True, help="Path to Ed25519 private key PEM")
    p_s.add_argument("--image", required=True, help="Path to discfw-*.squashfs or sorane-*.squashfs image")
    p_s.add_argument("--name", help="Override manifest name (defaults to image basename)")
    p_s.add_argument("--built", help="UTC timestamp YYYY-MM-DDTHH:MM:SSZ (defaults to now)")
    p_s.add_argument("--commit", required=True, help="Git commit hex (7-40 lowercase hex)")
    p_s.add_argument("--version", help="Optional semver version")
    p_s.add_argument("--seq", type=int, required=True, help="Anti-rollback number; the image's board/disc/ota-seq")
    p_s.add_argument("--allow-dirty", action="store_true", help="Allow signing -dirty commits (testing only)")
    p_s.add_argument("--out", help="Write manifest to file instead of stdout")
    p_s.set_defaults(func=cmd_sign)

    p_v = sub.add_parser("verify", help="Verify an Ed25519-signed ota.txt (and optionally image).")
    p_v.add_argument("--pubkey", required=True, help="Path to Ed25519 public key PEM")
    p_v.add_argument("--manifest", required=True, help="Path to ota.txt")
    p_v.add_argument("--image", help="Optional path to squashfs image to verify size & sha256")
    p_v.add_argument("--installed-seq", type=int, default=0, help="Reject a lower seq than this")
    p_v.set_defaults(func=cmd_verify)

    return p


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        return args.func(args)
    except SigningError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
