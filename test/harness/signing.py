"""Throwaway Ed25519 keys and signed OTA manifests; nothing here outlives its temp directory."""

import hashlib
import importlib.util
import json
import os
import subprocess

from harness.stack import BIN, TOP

VERIFIER = os.path.join(BIN, "ota", "verify", "sorane-verify")
VECTORS = os.path.join(TOP, "test", "vectors", "ota.json")
ORDER = ("name", "sha256", "size", "built", "commit", "version", "seq")


def load_tool():
    spec = importlib.util.spec_from_file_location("sorane_sign", os.path.join(TOP, "tools", "sorane-sign.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def openssl(*args):
    return subprocess.run(["openssl", *args], check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE).stdout


class Key:
    def __init__(self, folder, label="key"):
        self.folder = str(folder)
        os.makedirs(self.folder, exist_ok=True)
        self.priv = os.path.join(self.folder, f"{label}.key.pem")
        openssl("genpkey", "-algorithm", "ED25519", "-out", self.priv)
        der = openssl("pkey", "-in", self.priv, "-pubout", "-outform", "DER")
        self.keyid = hashlib.sha256(der[12:]).hexdigest()[:16]
        self.pub = os.path.join(self.folder, f"{label}.pub.pem")
        openssl("pkey", "-in", self.priv, "-pubout", "-out", self.pub)

    def trust(self, folder):
        os.makedirs(folder, exist_ok=True)
        with open(self.pub, "rb") as src, open(os.path.join(folder, f"{self.keyid}.pub"), "wb") as dst:
            dst.write(src.read())

    def sign(self, data):
        payload, sig = os.path.join(self.folder, "payload"), os.path.join(self.folder, "sig")
        with open(payload, "wb") as f:
            f.write(data)
        openssl("pkeyutl", "-sign", "-inkey", self.priv, "-rawin", "-in", payload, "-out", sig)
        with open(sig, "rb") as f:
            return f.read().hex()

    def manifest(self, **fields):
        """A signed ota.txt line; fields set to None or "" are left out."""
        f = {k: str(v) for k, v in fields.items() if v is not None and v != ""}
        payload = "sorane-ota-v1\n" + "".join(f"{k}={f.get(k, '')}\n" for k in ORDER) + f"keyid={self.keyid}\n"
        toks = [f"{k}={f[k]}" for k in ORDER if k in f]
        return (" ".join(toks + [f"keyid={self.keyid}", f"sig={self.sign(payload.encode())}"]) + "\n").encode()


def vectors():
    with open(VECTORS, encoding="utf-8") as f:
        return json.load(f)["cases"]


def render(case, trusted, other):
    """The manifest bytes of one shared vector, signed with this run's keys."""
    def keys(s):
        return s.replace("{KEYID}", trusted.keyid).replace("{OTHER}", other.keyid)

    signer = trusted if case["signer"] == "trusted" else other
    sig = signer.sign(keys(case["payload"]).encode())
    text = keys(case["manifest"]).replace("{SIG_UPPER}", sig.upper()).replace("{SIG}", sig)
    data = text.encode()
    if case.get("pad"):
        data = data.rstrip(b"\n") + b" " * case["pad"] + b"\n"
    return data
