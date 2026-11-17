#!/usr/bin/env python3
"""Bounded qemu-mipsel smoke requiring a reviewed external isolation receipt."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import resource
import subprocess
import sys
import tempfile
import time
from pathlib import Path


REQUIRED_TRUE = (
    "disposable_linux_vm",
    "nonprivileged_user",
    "network_disabled",
    "host_devices_unavailable",
    "firmware_and_private_data_absent",
)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("--qemu", required=True, help="explicit qemu-mipsel executable")
    parser.add_argument("--isolation-receipt", required=True, type=Path,
                        help="operator-reviewed JSON describing the disposable VM gates")
    parser.add_argument("--output", type=Path, default=Path("qemu-smoke-receipt.json"))
    args = parser.parse_args()

    if os.geteuid() == 0:
        parser.error("refusing to run as root")
    if not args.elf.is_file() or not args.elf.is_absolute():
        parser.error("ELF must be an existing absolute path")
    qemu = Path(args.qemu).resolve(strict=True)
    if qemu.name != "qemu-mipsel" or not qemu.is_file() or not os.access(qemu, os.X_OK):
        parser.error("--qemu must name an executable qemu-mipsel file")
    try:
        isolation = json.loads(args.isolation_receipt.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        parser.error(f"cannot read isolation receipt: {exc}")
    missing = [name for name in REQUIRED_TRUE if isolation.get(name) is not True]
    limits = isolation.get("limits", {})
    expected_limits = {"cpu_seconds": 3, "memory_bytes": 128 * 1024 * 1024,
                       "file_size_bytes": 1024 * 1024, "wall_seconds": 5}
    if missing:
        parser.error("isolation receipt does not affirm: " + ", ".join(missing))
    if limits != expected_limits:
        parser.error(f"isolation receipt limits must exactly be {expected_limits}")

    def set_limits() -> None:
        resource.setrlimit(resource.RLIMIT_CPU, (3, 3))
        resource.setrlimit(resource.RLIMIT_AS, (128 * 1024 * 1024, 128 * 1024 * 1024))
        resource.setrlimit(resource.RLIMIT_FSIZE, (1024 * 1024, 1024 * 1024))
        resource.setrlimit(resource.RLIMIT_CORE, (0, 0))

    version = subprocess.run([str(qemu), "--version"], check=False, capture_output=True,
                             text=True, timeout=3, shell=False)
    started = time.monotonic()
    with tempfile.TemporaryFile() as stdout_file, tempfile.TemporaryFile() as stderr_file:
        try:
            process = subprocess.Popen([str(qemu), "-cpu", "34Kf", str(args.elf)], stdin=subprocess.DEVNULL,
                                       stdout=stdout_file, stderr=stderr_file, shell=False,
                                       preexec_fn=set_limits)
            try:
                exit_code = process.wait(timeout=5)
                timed_out = False
            except subprocess.TimeoutExpired:
                process.kill()
                exit_code = process.wait()
                timed_out = True
        except OSError as exc:
            parser.error(f"failed to launch qemu-mipsel: {exc}")
        stdout_file.seek(0)
        stderr_file.seek(0)
        stdout = stdout_file.read(4096).decode("utf-8", errors="replace")
        stderr = stderr_file.read(4096).decode("utf-8", errors="replace")
    payload = {
        "schema_version": 1,
        "scope": "qemu-mipsel Linux syscall smoke only; not stock firmware or DISC compatibility",
        "status": "PASS" if not timed_out and exit_code == 0 else "FAIL",
        "qemu_path_basename": qemu.name,
        "qemu_sha256": sha256(qemu),
        "qemu_version": (version.stdout or version.stderr).strip()[:2048],
        "elf_sha256": sha256(args.elf),
        "isolation_receipt_sha256": sha256(args.isolation_receipt),
        "isolation_receipt": isolation,
        "limits_enforced": {"cpu_seconds": 3, "memory_bytes": 128 * 1024 * 1024,
                            "file_size_bytes": 1024 * 1024, "wall_seconds": 5,
                            "core_dumps": 0},
        "timed_out": timed_out,
        "exit_code": None if timed_out else exit_code,
        "elapsed_seconds": round(time.monotonic() - started, 3),
        "stdout": stdout,
        "stderr": stderr,
    }
    args.output.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(payload, indent=2))
    return 0 if payload["status"] == "PASS" else 1


if __name__ == "__main__":
    if sys.platform != "linux":
        raise SystemExit("qemu-mipsel smoke is Linux-only")
    raise SystemExit(main())
