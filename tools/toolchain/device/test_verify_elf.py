"""Deterministic fixtures for the conservative MIPS ELF evidence checker.

Run with ``python tools/toolchain/device/test_verify_elf.py``. These fixtures
exercise parser behavior only; they are not evidence from a target compiler or
ELF artifact.
"""

from __future__ import annotations

import subprocess
import unittest
from pathlib import Path
from unittest.mock import patch

from verify_elf import run, verify_outputs


HEADER = """\
ELF Header:
  Class:                             ELF32
  Data:                              2's complement, little endian
  Machine:                           MIPS R3000
  Flags:                             0x70001007, o32, mips32r2, nan2008
"""

ATTRIBUTES = """\
MIPS ABI Flags Version: 0
ISA: MIPS32r2
GPR size: 32
CPR1 size: 64
FP ABI: Hard float (32-bit CPU, 64-bit FPU)
"""

PROGRAM = "Program Headers:\n  LOAD 0x000000 0x00000000 0x00000000\n"
DYNAMIC = "There is no dynamic section in this file.\n"


def evidence(
    *, header: str = HEADER, attrs: str = ATTRIBUTES,
    program: str = PROGRAM, dynamic: str = DYNAMIC,
) -> list[str]:
    return verify_outputs(header, attrs, program, dynamic)


class VerifyElfFixtureTests(unittest.TestCase):
    def test_accepts_explicit_o32_fp64_nan2008_and_static_fixture(self) -> None:
        self.assertEqual([], evidence())

    def test_rejects_abi2_even_when_o32_token_is_also_present(self) -> None:
        self.assertTrue(evidence(header=HEADER.replace("o32, ", "abi2, o32, ")))

    def test_rejects_abi2_without_o32(self) -> None:
        self.assertTrue(evidence(header=HEADER.replace("o32, ", "abi2, ")))

    def test_gpr64_never_substitutes_for_fp64(self) -> None:
        attrs = ATTRIBUTES.replace("GPR size: 32", "GPR size: 64")
        self.assertTrue(evidence(attrs=attrs))

    def test_rejects_missing_fp_precision_evidence(self) -> None:
        self.assertTrue(evidence(attrs="GPR size: 32\n"))

    def test_rejects_contradictory_fp_precision_fields(self) -> None:
        attrs = ATTRIBUTES.replace("CPR1 size: 64", "CPR1 size: 32")
        self.assertTrue(evidence(attrs=attrs))

    def test_accepts_explicit_fp_abi_without_cpr1_size(self) -> None:
        attrs = "GPR size: 32\nTag_GNU_MIPS_ABI_FP: Hard float (32-bit CPU, 64-bit FPU)\n"
        self.assertEqual([], evidence(attrs=attrs))

    def test_accepts_consistent_dual_fp_abi_representations(self) -> None:
        attrs = ATTRIBUTES + "Tag_GNU_MIPS_ABI_FP: Hard float (32-bit CPU, 64-bit FPU)\n"
        self.assertEqual([], evidence(attrs=attrs))

    def test_rejects_contradictory_dual_fp_abi_representations(self) -> None:
        attrs = ATTRIBUTES + "Tag_GNU_MIPS_ABI_FP: Soft float\n"
        self.assertTrue(evidence(attrs=attrs))

    def test_rejects_duplicate_field_within_either_fp_abi_representation(self) -> None:
        tag = "GPR size: 32\nTag_GNU_MIPS_ABI_FP: Hard float (32-bit CPU, 64-bit FPU)\nTag_GNU_MIPS_ABI_FP: Hard float (32-bit CPU, 64-bit FPU)\n"
        fp = ATTRIBUTES + "FP ABI: Hard float (32-bit CPU, 64-bit FPU)\n"
        self.assertTrue(evidence(attrs=tag))
        self.assertTrue(evidence(attrs=fp))

    def test_rejects_unsupported_fp_abi_values_even_with_cpr1_64(self) -> None:
        attrs = ATTRIBUTES.replace(
            "FP ABI: Hard float (32-bit CPU, 64-bit FPU)",
            "FP ABI: Hard float (64-bit CPU, 64-bit FPU)",
        )
        self.assertTrue(evidence(attrs=attrs))

    def test_rejects_dual_fp_abi_when_cpr1_is_inconsistent(self) -> None:
        attrs = ATTRIBUTES.replace("CPR1 size: 64", "CPR1 size: 32")
        attrs += "Tag_GNU_MIPS_ABI_FP: Hard float (32-bit CPU, 64-bit FPU)\n"
        self.assertTrue(evidence(attrs=attrs))

    def test_rejects_missing_explicit_o32(self) -> None:
        self.assertTrue(evidence(header=HEADER.replace("o32, ", "")))

    def test_rejects_missing_or_contradictory_nan2008_signal(self) -> None:
        self.assertTrue(evidence(header=HEADER.replace(", nan2008", "")))
        self.assertTrue(evidence(header=HEADER.replace("nan2008", "nan2000")))

    def test_rejects_missing_or_conflicting_required_attributes(self) -> None:
        self.assertTrue(evidence(attrs=ATTRIBUTES.replace("GPR size: 32\n", "")))
        self.assertTrue(evidence(attrs=ATTRIBUTES + "GPR size: 64\n"))

    def test_rejects_dynamic_loader_and_needed_dependency(self) -> None:
        self.assertTrue(evidence(program=PROGRAM + "  INTERP 0x1234\n"))
        self.assertTrue(evidence(dynamic="Dynamic section at offset 0x0:\n (NEEDED) Shared library: [libc.so]\n"))

    def test_run_raises_for_subprocess_failure(self) -> None:
        failed = subprocess.CompletedProcess(["readelf"], 1, "", "bad input")
        with patch("verify_elf.subprocess.run", return_value=failed):
            with self.assertRaisesRegex(RuntimeError, "bad input"):
                run("readelf", "-h", "sample.elf")

    def test_run_propagates_timeout(self) -> None:
        timeout = subprocess.TimeoutExpired(["readelf"], 10)
        with patch("verify_elf.subprocess.run", side_effect=timeout):
            with self.assertRaises(subprocess.TimeoutExpired):
                run("readelf", "-h", "sample.elf")


if __name__ == "__main__":
    unittest.main()
