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


def _one_field(text: str, pattern: str) -> str | None:
    values = re.findall(pattern, text, re.IGNORECASE | re.MULTILINE)
    if len(values) != 1:
        return None
    return values[0].strip()


def _size_attribute(attrs: str, name: str, failures: list[str]) -> int | None:
    values = re.findall(
        rf"^\s*{re.escape(name)}\s*:\s*(\d+)\s*$",
        attrs, re.IGNORECASE | re.MULTILINE,
    )
    if len(values) != 1:
        failures.append(f"missing or ambiguous readelf -A {name}")
        return None
    return int(values[0])


def verify_outputs(header: str, attrs: str, program: str, dynamic: str) -> list[str]:
    """Validate captured readelf output. Fixture use does not establish target evidence."""
    failures: list[str] = []

    class_value = _one_field(header, r"^\s*Class:\s*(.+?)\s*$")
    data_value = _one_field(header, r"^\s*Data:\s*(.+?)\s*$")
    machine_value = _one_field(header, r"^\s*Machine:\s*(.+?)\s*$")
    flags_value = _one_field(header, r"^\s*Flags:\s*(.+?)\s*$")
    for label, value, expected in (
        ("ELF32 class", class_value, "ELF32"),
        ("little endian", data_value, "2's complement, little endian"),
    ):
        if value is None or value.casefold() != expected.casefold():
            failures.append(f"not independently confirmed: {label}")
    if machine_value is None or not re.search(r"\bMIPS\b", machine_value, re.IGNORECASE):
        failures.append("not independently confirmed: MIPS machine")
    if flags_value is None:
        failures.append("missing or ambiguous readelf -h Flags field")
        flag_tokens: set[str] = set()
    else:
        flag_tokens = {
            token.casefold()
            for token in re.findall(r"[A-Za-z][A-Za-z0-9_-]*", flags_value)
        }
        if "mips32r2" not in flag_tokens:
            failures.append("not independently confirmed: MIPS32r2 flags")
        if "o32" not in flag_tokens or "abi2" in flag_tokens:
            failures.append("not independently confirmed: explicit o32 ABI")
        nan_tokens = {token for token in flag_tokens if token.startswith("nan")}
        if nan_tokens != {"nan2008"}:
            failures.append("not independently confirmed: unambiguous NaN2008 flag")

    gpr_size = _size_attribute(attrs, "GPR size", failures)
    if gpr_size != 32:
        failures.append("not independently confirmed: 32-bit GPR size required for o32")

    cpr1_values = re.findall(
        r"^\s*CPR1 size\s*:\s*(\d+)\s*$", attrs, re.IGNORECASE | re.MULTILINE
    )
    if len(cpr1_values) > 1:
        failures.append("ambiguous readelf -A CPR1 size")
    cpr1_size = int(cpr1_values[0]) if len(cpr1_values) == 1 else None

    fp_abi_pattern = re.compile(
        r"Hard float \(32-bit CPU, 64-bit FPU\)", re.IGNORECASE
    )
    fp_abi_present = False
    fp_abi_valid = True
    for representation in ("Tag_GNU_MIPS_ABI_FP", "FP ABI"):
        values = re.findall(
            rf"^\s*{re.escape(representation)}\s*:\s*(.*?)\s*$",
            attrs, re.IGNORECASE | re.MULTILINE,
        )
        if len(values) > 1:
            failures.append(f"ambiguous readelf -A {representation}")
            fp_abi_valid = False
        elif values:
            fp_abi_present = True
            if fp_abi_pattern.fullmatch(values[0].strip()) is None:
                failures.append(
                    f"not independently confirmed: unsupported or inconsistent {representation} value"
                )
                fp_abi_valid = False
    if fp_abi_present and not fp_abi_valid:
        failures.append("not independently confirmed: required FP ABI profile")
    if cpr1_size is not None and cpr1_size != 64:
        failures.append("not independently confirmed: 64-bit CPR1 size")
    if cpr1_size is None and not fp_abi_present:
        failures.append("not independently confirmed: FP64 attribute evidence")

    if re.search(r"^\s*INTERP(?:\s|$)", program, re.IGNORECASE | re.MULTILINE):
        failures.append("unexpected PT_INTERP (dynamic loader)")
    if re.search(r"\(NEEDED\)", dynamic):
        failures.append("unexpected DT_NEEDED dependency")
    return failures


def verify(binary: Path, readelf: str) -> list[str]:
    header = run(readelf, "-h", str(binary))
    attrs = run(readelf, "-A", str(binary))
    program = run(readelf, "-l", str(binary))
    dynamic = run(readelf, "-d", str(binary))
    return verify_outputs(header, attrs, program, dynamic)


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
