#!/usr/bin/env python3
"""Bounded qemu-mipsel smoke; VM isolation must be reviewed outside this tool."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import resource
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path


EXPECTED_LIMITS = {
    "cpu_seconds": 3,
    "memory_bytes": 128 * 1024 * 1024,
    "file_size_bytes": 1024 * 1024,
    "wall_seconds": 5,
}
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


def validate_sha256(value: str, option: str, parser: argparse.ArgumentParser) -> str:
    normalized = value.lower()
    if not re.fullmatch(r"[0-9a-f]{64}", normalized):
        parser.error(f"{option} must be 64 hexadecimal SHA-256 characters")
    return normalized


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("--qemu", required=True, help="explicit qemu-mipsel executable")
    parser.add_argument("--expected-qemu-sha256", required=True)
    parser.add_argument("--expected-elf-sha256", required=True)
    parser.add_argument(
        "--isolation-receipt",
        required=True,
        type=Path,
        help="reviewed evidence index; JSON fields alone do not prove isolation",
    )
    parser.add_argument("--output", type=Path, default=Path("qemu-smoke-receipt.json"))
    args = parser.parse_args()

    if os.geteuid() == 0:
        parser.error("refusing to run as root")

    if not args.elf.is_absolute():
        parser.error("ELF path must be absolute")
    try:
        elf = args.elf.resolve(strict=True)
        qemu = Path(args.qemu).resolve(strict=True)
        isolation_path = args.isolation_receipt.resolve(strict=True)
    except OSError as exc:
        parser.error(f"cannot resolve input path: {exc}")
    if not elf.is_file():
        parser.error("ELF must be a regular file")
    if qemu.name != "qemu-mipsel" or not qemu.is_file() or not os.access(qemu, os.X_OK):
        parser.error("--qemu must name an executable qemu-mipsel file")

    expected_qemu = validate_sha256(args.expected_qemu_sha256, "--expected-qemu-sha256", parser)
    expected_elf = validate_sha256(args.expected_elf_sha256, "--expected-elf-sha256", parser)
    qemu_hash_before = sha256(qemu)
    elf_hash_before = sha256(elf)
    if qemu_hash_before != expected_qemu:
        parser.error(f"qemu SHA-256 mismatch: expected {expected_qemu}, got {qemu_hash_before}")
    if elf_hash_before != expected_elf:
        parser.error(f"ELF SHA-256 mismatch: expected {expected_elf}, got {elf_hash_before}")

    try:
        isolation_bytes = isolation_path.read_bytes()
        isolation_hash_before = hashlib.sha256(isolation_bytes).hexdigest()
        isolation = json.loads(isolation_bytes)
    except (OSError, json.JSONDecodeError) as exc:
        parser.error(f"cannot read reviewed evidence index: {exc}")
    if not isinstance(isolation, dict):
        parser.error("reviewed evidence index must be a JSON object")
    missing = [name for name in REQUIRED_TRUE if isolation.get(name) is not True]
    limits = isolation.get("limits")
    if missing:
        parser.error("evidence index does not affirm: " + ", ".join(missing))
    if limits != EXPECTED_LIMITS:
        parser.error(f"evidence index limits must exactly be {EXPECTED_LIMITS}")

    output = Path(os.path.abspath(args.output))
    if output in {elf, qemu, isolation_path}:
        parser.error("output path must differ from every input")
    if not output.parent.is_dir():
        parser.error("output parent directory must already exist")
    if output.exists():
        parser.error("refusing to overwrite an existing execution receipt")

    def set_limits() -> None:
        resource.setrlimit(resource.RLIMIT_CPU, (EXPECTED_LIMITS["cpu_seconds"],) * 2)
        resource.setrlimit(resource.RLIMIT_AS, (EXPECTED_LIMITS["memory_bytes"],) * 2)
        resource.setrlimit(resource.RLIMIT_FSIZE, (EXPECTED_LIMITS["file_size_bytes"],) * 2)
        resource.setrlimit(resource.RLIMIT_CORE, (0, 0))

    try:
        version = subprocess.run(
            [str(qemu), "--version"],
            check=False,
            capture_output=True,
            text=True,
            timeout=3,
            shell=False,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        parser.error(f"qemu identity command failed before guest launch: {exc}")
    if version.returncode != 0:
        parser.error(f"qemu --version exited {version.returncode}; refusing guest launch")

    started = time.monotonic()
    with tempfile.TemporaryFile() as stdout_file, tempfile.TemporaryFile() as stderr_file:
        try:
            process = subprocess.Popen(
                [str(qemu), "-cpu", "34Kf", str(elf)],
                stdin=subprocess.DEVNULL,
                stdout=stdout_file,
                stderr=stderr_file,
                shell=False,
                preexec_fn=set_limits,
                start_new_session=True,
            )
            try:
                exit_code = process.wait(timeout=EXPECTED_LIMITS["wall_seconds"])
                timed_out = False
            except subprocess.TimeoutExpired:
                try:
                    os.killpg(process.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                exit_code = process.wait()
                timed_out = True
        except OSError as exc:
            parser.error(f"failed to launch qemu-mipsel: {exc}")
        stdout_file.seek(0)
        stderr_file.seek(0)
        stdout = stdout_file.read(4096).decode("utf-8", errors="replace")
        stderr = stderr_file.read(4096).decode("utf-8", errors="replace")

    qemu_hash_after = sha256(qemu)
    elf_hash_after = sha256(elf)
    isolation_hash_after = sha256(isolation_path)
    identities_unchanged = (
        qemu_hash_after == qemu_hash_before
        and elf_hash_after == elf_hash_before
        and isolation_hash_after == isolation_hash_before
    )
    passed = not timed_out and exit_code == 0 and identities_unchanged
    payload = {
        "schema_version": 2,
        "scope": "qemu-mipsel Linux syscall smoke only; not stock firmware or DISC compatibility",
        "status": "PASS" if passed else "FAIL",
        "qemu_path_basename": qemu.name,
        "qemu_expected_sha256": expected_qemu,
        "qemu_sha256_before": qemu_hash_before,
        "qemu_sha256_after": qemu_hash_after,
        "qemu_version": (version.stdout or version.stderr).strip()[:2048],
        "elf_expected_sha256": expected_elf,
        "elf_sha256_before": elf_hash_before,
        "elf_sha256_after": elf_hash_after,
        "input_identities_unchanged": identities_unchanged,
        "isolation_evidence_index_sha256_before": isolation_hash_before,
        "isolation_evidence_index_sha256_after": isolation_hash_after,
        "isolation_evidence_index": isolation,
        "limits_enforced": {**EXPECTED_LIMITS, "core_dumps": 0},
        "timed_out": timed_out,
        "exit_code": None if timed_out else exit_code,
        "elapsed_seconds": round(time.monotonic() - started, 3),
        "stdout": stdout,
        "stderr": stderr,
    }
    encoded = (json.dumps(payload, indent=2) + "\n").encode("utf-8")
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL
    if hasattr(os, "O_NOFOLLOW"):
        flags |= os.O_NOFOLLOW
    fd = os.open(output, flags, 0o600)
    with os.fdopen(fd, "wb") as receipt_file:
        receipt_file.write(encoded)
        receipt_file.flush()
        os.fsync(receipt_file.fileno())
    receipt_hash = sha256(output)
    print(json.dumps(payload, indent=2))
    print(f"execution_receipt_sha256={receipt_hash}")
    return 0 if passed else 1


if __name__ == "__main__":
    if sys.platform != "linux":
        raise SystemExit("qemu-mipsel smoke is Linux-only")
    raise SystemExit(main())
