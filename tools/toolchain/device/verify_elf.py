#!/usr/bin/env python3
"""Conservative readelf checks for a candidate MIPS static ELF."""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path


def run(readelf: str, *args: str) -> str:
    result = subprocess.run(
        [readelf, *args], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
        stderr=subprocess.PIPE, text=True, encoding="utf-8", errors="replace",
        timeout=10, check=False, shell=False,
    )
    if result.returncode:
        raise RuntimeError(result.stderr.strip() or f"readelf exited {result.returncode}")
    return result.stdout


def verify(binary: Path, readelf: str) -> list[str]:
    failures: list[str] = []
    header = run(readelf, "-h", str(binary))
    attrs = run(readelf, "-A", str(binary))
    program = run(readelf, "-l", str(binary))
    dynamic = run(readelf, "-d", str(binary))

    checks = {
        "ELF32 class": r"Class:\s+ELF32",
        "little endian": r"Data:\s+2's complement, little endian",
        "MIPS machine": r"Machine:\s+MIPS",
        "MIPS32r2 flags": r"Flags:.*(?:mips32r2|MIPS32r2)",
        "o32 ABI": r"Flags:.*(?:o32|abi2|ABI.*O32)",
        "FP64 attributes": r"(?:FP ABI.*64-bit FPU|FP64|GPR size:.*64)",
        "NaN2008 flag": r"Flags:.*(?:nan2008|NaN2008)",
    }
    for label, pattern in checks.items():
        source = header + "\n" + attrs
        if not re.search(pattern, source, re.IGNORECASE):
            failures.append(f"not independently confirmed: {label}")

    if "INTERP" in program:
        failures.append("unexpected PT_INTERP (dynamic loader)")
    if re.search(r"\(NEEDED\)", dynamic):
        failures.append("unexpected DT_NEEDED dependency")
    return failures


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("--readelf", required=True, help="explicit matching readelf executable")
    args = parser.parse_args()
    if not args.elf.is_file():
        parser.error(f"ELF file does not exist: {args.elf}")
    try:
        failures = verify(args.elf, args.readelf)
    except (OSError, RuntimeError, subprocess.TimeoutExpired) as exc:
        print(f"NOT VERIFIED: {exc}", file=sys.stderr)
        return 2
    if failures:
        print("FAIL: " + "; ".join(failures), file=sys.stderr)
        return 1
    print("PASS: candidate ELF matches configured static MIPS profile checks")
    print("This does not establish DISC firmware compatibility or runtime support.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
