#!/usr/bin/env python3
"""Bounded host-only measurements for the Sorane SDL smoke preview."""

from __future__ import annotations

import argparse
import hashlib
import json
import platform
import re
import subprocess
import sys
import time
from pathlib import Path


MAX_SAMPLES = 5
MAX_TIMEOUT_SECONDS = 30
MAX_EXECUTABLE_BYTES = 256 * 1024 * 1024
EXPECTED_NAMES = {"sorane-preview", "sorane-preview.exe"}
BUILD_ID_PATTERN = re.compile(r"[A-Za-z0-9._+-]{1,64}\Z")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=(
            "Run a bounded number of host Sorane --smoke launches. "
            "This does not profile target hardware."
        )
    )
    parser.add_argument(
        "--executable",
        required=True,
        help="path to a locally built sorane-preview executable",
    )
    parser.add_argument("--samples", type=int, default=3, help="sample count (1-5; default: 3)")
    parser.add_argument(
        "--timeout-seconds",
        type=int,
        default=30,
        help="per-launch timeout (1-30 seconds; default: 30)",
    )
    parser.add_argument(
        "--build-id",
        help="optional short operator-supplied build label (letters, digits, . _ + -)",
    )
    return parser.parse_args()


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def resolve_executable(value: str) -> tuple[Path, int, str]:
    try:
        path = Path(value).expanduser().resolve(strict=True)
        size = path.stat().st_size
    except (OSError, RuntimeError):
        raise ValueError("executable path could not be resolved") from None

    if not path.is_file():
        raise ValueError("executable is not a regular file")
    if path.name.lower() not in EXPECTED_NAMES:
        raise ValueError("expected a sorane-preview executable")
    if size <= 0 or size > MAX_EXECUTABLE_BYTES:
        raise ValueError("executable size is outside the supported inspection bound")

    try:
        digest = sha256_file(path)
    except OSError:
        raise ValueError("executable could not be read for build identification") from None
    return path, size, digest


def run_sample(executable: Path, index: int, timeout_seconds: int) -> dict[str, object]:
    start_ns = time.perf_counter_ns()
    try:
        completed = subprocess.run(
            [str(executable), "--smoke"],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            check=False,
            timeout=timeout_seconds,
            shell=False,
        )
    except subprocess.TimeoutExpired:
        elapsed_ns = time.perf_counter_ns() - start_ns
        return {
            "sample": index,
            "status": "TIMEOUT",
            "exit_code": None,
            "elapsed_ms": round(elapsed_ns / 1_000_000, 3),
        }
    except OSError:
        elapsed_ns = time.perf_counter_ns() - start_ns
        return {
            "sample": index,
            "status": "LAUNCH_ERROR",
            "exit_code": None,
            "elapsed_ms": round(elapsed_ns / 1_000_000, 3),
        }

    elapsed_ns = time.perf_counter_ns() - start_ns
    return {
        "sample": index,
        "status": "PASS" if completed.returncode == 0 else "FAIL",
        "exit_code": completed.returncode,
        "elapsed_ms": round(elapsed_ns / 1_000_000, 3),
    }


def main() -> int:
    args = parse_args()
    if not 1 <= args.samples <= MAX_SAMPLES:
        print("error: --samples must be between 1 and 5", file=sys.stderr)
        return 2
    if not 1 <= args.timeout_seconds <= MAX_TIMEOUT_SECONDS:
        print("error: --timeout-seconds must be between 1 and 30", file=sys.stderr)
        return 2
    if args.build_id is not None and not BUILD_ID_PATTERN.fullmatch(args.build_id):
        print("error: --build-id must be 1-64 safe ASCII label characters", file=sys.stderr)
        return 2

    try:
        executable, size_bytes, digest = resolve_executable(args.executable)
    except ValueError as error:
        print("error: " + str(error), file=sys.stderr)
        return 2

    samples = [
        run_sample(executable, index, args.timeout_seconds)
        for index in range(1, args.samples + 1)
    ]
    passed = sum(sample["status"] == "PASS" for sample in samples)
    failed = len(samples) - passed
    result = {
        "schema_version": 1,
        "scope": "host-only SDL preview; mock player; no target/device/audio claim",
        "build": {
            "executable_name": executable.name,
            "sha256": digest,
            "size_bytes": size_bytes,
            "operator_build_id": args.build_id,
        },
        "environment": {
            "os": platform.system(),
            "architecture": platform.machine(),
            "python": platform.python_version(),
        },
        "probe": {
            "mode": "--smoke",
            "samples_requested": args.samples,
            "timeout_seconds_per_sample": args.timeout_seconds,
            "elapsed_clock": "time.perf_counter_ns",
            "resource_counters": {
                "status": "NOT_COLLECTED",
                "reason": "No process-memory sampler is included in this lightweight utility.",
            },
        },
        "summary": {"status": "PASS" if failed == 0 else "FAIL", "passed": passed, "failed": failed},
        "samples": samples,
    }
    print(json.dumps(result, indent=2, sort_keys=True))
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
