#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Sign a Sorane OTA manifest (ota.txt) using an Ed25519 PKCS#8 private key.

The canonical payload matches flasher-app/crates/core/src/manifest.rs and
src/sorane/ota_manifest.c:
    sorane-ota-v1
    name=<name>
    sha256=<sha256>
    size=<size>
    built=<YYYY-MM-DDTHH:MM:SSZ>
    commit=<hex>
    version=<version>
    seq=<seq>
    keyid=<16-hex-sha256-prefix>
"""

import argparse
import datetime
import hashlib
import os
import sys

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey


def main() -> int:
    p = argparse.ArgumentParser(description="Create a signed Sorane ota.txt manifest.")
    p.add_argument("--key", required=True, help="Path to Ed25519 PKCS#8 PEM private key (keep outside git!)")
    p.add_argument("--image", required=True, help="Path to *.squashfs firmware image")
    p.add_argument("--version", required=True, help="Release version (e.g. 1.0.0)")
    p.add_argument("--commit", required=True, help="Git commit hash (7-40 lowercase hex chars, clean)")
    p.add_argument("--seq", required=True, type=int, help="Monotonic anti-rollback sequence number")
    p.add_argument("--built", default="", help="UTC ISO8601 timestamp YYYY-MM-DDTHH:MM:SSZ (defaults to now)")
    p.add_argument("--out", default="ota.txt", help="Output manifest path (default: ota.txt)")
    args = p.parse_args()

    if args.commit.endswith("-dirty"):
        sys.exit("Refusing to sign a dirty commit")
    if args.seq < 0:
        sys.exit("Sequence number must be non-negative")

    with open(args.key, "rb") as f:
        sk = serialization.load_pem_private_key(f.read(), password=None)
    if not isinstance(sk, Ed25519PrivateKey):
        sys.exit("Private key must be Ed25519")

    pk_raw = sk.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    keyid = hashlib.sha256(pk_raw).digest()[:8].hex()

    with open(args.image, "rb") as f:
        data = f.read()
    name = os.path.basename(args.image)
    sha256 = hashlib.sha256(data).hexdigest()
    size = len(data)
    built = args.built or datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")

    payload = (
        "sorane-ota-v1\n"
        f"name={name}\n"
        f"sha256={sha256}\n"
        f"size={size}\n"
        f"built={built}\n"
        f"commit={args.commit.lower()}\n"
        f"version={args.version}\n"
        f"seq={args.seq}\n"
        f"keyid={keyid}\n"
    )
    sig = sk.sign(payload.encode("ascii")).hex()

    manifest = (
        f"name={name}\n"
        f"sha256={sha256}\n"
        f"size={size}\n"
        f"built={built}\n"
        f"commit={args.commit.lower()}\n"
        f"version={args.version}\n"
        f"seq={args.seq}\n"
        f"keyid={keyid}\n"
        f"sig={sig}\n"
    )
    with open(args.out, "w", encoding="ascii", newline="\n") as f:
        f.write(manifest)

    print(f"Signed {args.out} (name={name}, version={args.version}, seq={args.seq}, keyid={keyid})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
