"""The shared manifest vectors (test/vectors/ota.json) against the device verifier and the signing tool."""

import os
import shutil
import subprocess

import pytest

from harness.signing import VERIFIER, Key, load_tool, openssl, render, vectors
from harness.stack import BIN, TOP

pytestmark = pytest.mark.sys

tool = load_tool()
CASES = vectors()


@pytest.fixture(scope="module")
def keys(tmp_path_factory):
    d = tmp_path_factory.mktemp("keys")
    trusted, other = Key(d / "a"), Key(d / "b")
    trusted.trust(d / "trust")
    return trusted, other, str(d / "trust")


def verify(manifest, installed_seq, trust, tmp_path, binary=VERIFIER):
    path = tmp_path / "ota.txt"
    path.write_bytes(manifest)
    return subprocess.run([binary, str(path), str(installed_seq)], capture_output=True, text=True,
                          env={**os.environ, "DISC_OTA_KEYS": trust})


def rejection(r):
    assert r.returncode != 0 and r.stdout == ""
    return r.stderr.strip().removeprefix("sorane-verify: ")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_device_verifier(case, keys, tmp_path):
    trusted, other, trust = keys
    r = verify(render(case, trusted, other), case["installed_seq"], trust, tmp_path)
    if case["expect"] == "ok":
        assert r.returncode == 0, r.stderr
        assert r.stdout.startswith("name=discfw-") and f"keyid={trusted.keyid}\n" in r.stdout
    else:
        assert rejection(r) == case["expect"]
        assert r.returncode == (3 if case["expect"] == "downgrade" else 1)


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_signing_tool(case, keys, tmp_path):
    trusted, other, _ = keys
    data = render(case, trusted, other)
    pubs = {trusted.keyid: trusted.pub}
    if case["expect"] == "ok":
        assert tool.verify_release(data, pubs, case["installed_seq"])["keyid"] == trusted.keyid
    else:
        with pytest.raises(tool.SigningError) as e:
            tool.verify_release(data, pubs, case["installed_seq"])
        assert e.value.code == case["expect"]


def valid(keys, tmp_path):
    case = next(c for c in CASES if c["name"] == "valid")
    return render(case, keys[0], keys[1])


def test_prints_the_signed_fields(keys, tmp_path):
    r = verify(valid(keys, tmp_path), 3, keys[2], tmp_path)
    assert r.stdout == ("name=discfw-1.3.0.squashfs sha256=4f1c0d9e2b7a6c5d4e3f2a1b0c9d8e7f6a5b4c3d2e1f0a9b8c7d6e5f4a3b2c1d"
                        " size=24000000 built=2026-12-28T07:15:30Z commit=deadbeef1234 version=v1.3.0 seq=7"
                        f" keyid={keys[0].keyid}\n")


def test_empty_trust_store_refuses_everything(keys, tmp_path):
    empty = tmp_path / "trust"
    empty.mkdir()
    assert rejection(verify(valid(keys, tmp_path), 0, str(empty), tmp_path)) == "unknown_keyid"
    assert rejection(verify(valid(keys, tmp_path), 0, str(tmp_path / "missing"), tmp_path)) == "unknown_keyid"


@pytest.mark.parametrize("spoil", ["symlink", "renamed", "garbage", "rsa"])
def test_untrustworthy_key_files_are_refused(keys, tmp_path, spoil):
    trusted, other, _ = keys
    d = tmp_path / "trust"
    d.mkdir()
    path = d / f"{trusted.keyid}.pub"
    if spoil == "symlink":
        path.symlink_to(trusted.pub)
    elif spoil == "renamed":
        shutil.copy(other.pub, path)
    elif spoil == "garbage":
        path.write_text("not a key\n")
    else:
        openssl("genrsa", "-out", str(tmp_path / "rsa.pem"), "2048")
        openssl("rsa", "-in", str(tmp_path / "rsa.pem"), "-pubout", "-out", str(path))
    assert rejection(verify(valid(keys, tmp_path), 0, str(d), tmp_path)) == "unknown_keyid"


@pytest.mark.parametrize("seq", ["", "x", "-1", "1 2", "1\n2", "99999999999999999999"])
def test_unreadable_installed_seq_is_refused(keys, tmp_path, seq):
    assert rejection(verify(valid(keys, tmp_path), seq, keys[2], tmp_path)) == "arg"


def test_missing_manifest_is_refused(keys, tmp_path):
    r = subprocess.run([VERIFIER, str(tmp_path / "none"), "0"], capture_output=True, text=True,
                       env={**os.environ, "DISC_OTA_KEYS": keys[2]})
    assert rejection(r) == "arg"


def build_release(tmp_path, keys_dir):
    out = str(tmp_path / "sorane-verify")
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", f'-DSOR_KEYS_DIR="{keys_dir}"',
                    f"-I{BIN}/sorane/include", "-o", out, os.path.join(TOP, "src", "ota", "verify", "sorane-verify.c"),
                    os.path.join(TOP, "src", "sorane", "ota_manifest.c"), "-lcrypto"], check=True)
    return out


def test_release_build_ignores_the_key_override_and_wants_a_read_only_store(keys, tmp_path):
    compiled = tmp_path / "compiled"
    keys[0].trust(compiled)
    binary = build_release(tmp_path, compiled)
    assert subprocess.run([binary, "dev"]).returncode == 1
    assert subprocess.run([VERIFIER, "dev"]).returncode == 0
    # The store holds the right key but sits on a writable file system.
    assert rejection(verify(valid(keys, tmp_path), 0, keys[2], tmp_path, binary)) == "unknown_keyid"


def test_tool_signs_what_every_verifier_accepts(keys, tmp_path):
    trusted, _, trust = keys
    image = tmp_path / "discfw-1.3.0.squashfs"
    image.write_bytes(b"hsqs" + bytes(100))
    out = tmp_path / "ota.txt"
    args = ["sign", "--key", trusted.priv, "--image", str(image), "--commit", "deadbee", "--version", "1.3.0",
            "--seq", "4", "--out", str(out)]
    assert tool.main(args) == 0
    check = ["verify", "--pubkey", trusted.pub, "--manifest", str(out), "--image", str(image)]
    assert tool.main(check + ["--installed-seq", "4"]) == 0
    assert tool.main(check + ["--installed-seq", "5"]) == 1
    assert verify(out.read_bytes(), 4, trust, tmp_path).returncode == 0
    image.write_bytes(b"hsqs" + bytes(99) + b"x")
    assert tool.main(check) == 1


@pytest.mark.parametrize("drop, add", [("--seq", []), (None, ["--commit", "deadbee-dirty"])])
def test_tool_refuses_to_sign_what_no_device_accepts(keys, tmp_path, drop, add):
    image = tmp_path / "discfw-1.3.0.squashfs"
    image.write_bytes(b"hsqs")
    args = {"--key": keys[0].priv, "--image": str(image), "--commit": "deadbee", "--seq": "4"}
    args.pop(drop, None)
    args.update(dict(zip(add[::2], add[1::2])))
    try:
        code = tool.main(["sign"] + [x for kv in args.items() for x in kv])
    except SystemExit as e:
        code = e.code
    assert code != 0


def test_keygen_writes_the_trust_store_file(tmp_path):
    assert tool.main(["keygen", "--out-dir", str(tmp_path)]) == 0
    stores = [p for p in tmp_path.iterdir() if p.suffix == ".pub" and len(p.stem) == 16]
    assert len(stores) == 1
    assert stores[0].read_bytes() == (tmp_path / "sorane-ota.pub.pem").read_bytes()
