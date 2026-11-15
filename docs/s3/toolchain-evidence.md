# DISC toolchain evidence and readiness

**Scope:** S3-A-001 issue #18, firmware-free readiness records only. This document does not select compiler flags or authorize a target build.

## Status vocabulary

- **VERIFIED** — the cited evidence directly establishes the value at the stated scope.
- **UNKNOWN** — available evidence does not establish the value.
- **BLOCKED** — the check or build requires an unmet Lab gate, lawful artifact, or separate owner authorization.

Do not promote a generic SoC capability, compiler self-report, source hint, or host build result into a verified DISC firmware ABI fact.

## Current evidence ledger

| Fact | Status | Evidence and limit |
| --- | --- | --- |
| FiiO identifies SNOWSKY DISC with the Ingenic X2000 family. | **VERIFIED** | [FiiO DISC product page](https://www.fiio.com/DISC). Product description only; no userspace ABI. |
| Ingenic describes X2000 cores as MIPS ISA cores. | **VERIFIED** | [Ingenic X2000 specifications](https://www.ingenic.com.cn/products-detail/id-15.html). SoC capability does not identify the core/ABI selected by a particular firmware process. |
| Exact DISC board revision, firmware image/profile and user-process CPU ISA revision. | **UNKNOWN** | No authorized target artifact or first-party build manifest was inspected. |
| Firmware endianness, ELF class/flags, ABI, float calling convention, FPU mode or NaN convention. | **UNKNOWN** | No revision-specific compiler manifest, sysroot, executable, or approved target runtime evidence is available. |
| Compiler/binutils identity, exact version/hash, target triple and supported flags used for DISC. | **UNKNOWN** | No DISC SDK/toolchain provenance was supplied. A local compiler's `--version` or `-dumpmachine` output describes that compiler, not the firmware that is installed on DISC. |
| libc, dynamic loader, headers, sysroot, required libraries and their redistribution terms. | **UNKNOWN** | No authorized sysroot/library inventory was inspected. |
| Generic CMake toolchain-file mechanism exists. | **VERIFIED** | [CMake toolchain manual](https://cmake.org/cmake/help/latest/manual/cmake-toolchains.7.html) and [`CMAKE_SYSROOT`](https://cmake.org/cmake/help/latest/variable/CMAKE_SYSROOT.html) document generic cross-compilation inputs. This is not a DISC toolchain configuration. |
| Sorane target cross-build matching an installed DISC firmware profile. | **BLOCKED** | Exact target ABI, licensed inputs, and target libraries are unverified. Do not configure or claim a target build from generic Ingenic or MIPS information. |

The prior [S3 readiness research](../research/s3-platform-readiness.md) records the broader evidence and Lab boundaries. GCC documents MIPS ISA (`-march`), ABI (`-mabi`) and endianness (`-EB`/`-EL`) as separate decisions in its [MIPS options reference](https://gcc.gnu.org/onlinedocs/gcc-14.3.0/gcc/MIPS-Options.html); these options do not reveal which values DISC uses.

## Evidence manifest format

Use [`toolchain-evidence-template.json`](toolchain-evidence-template.json) as the record shape. Every value has a status, value and evidence list. Each evidence item should identify its lawful source, revision and SHA-256 where applicable. For an unknown field, keep `value` null and state what evidence is missing. For a blocked field, name the unmet gate. Do not fill a value from a generic SoC page unless that page directly proves the same specific fact.

Before marking any target fact **VERIFIED**, record:

1. Firmware/device profile identity and provenance.
2. Compiler and binutils vendor, executable identity, version and hashes; target triple and the exact invocation/flags.
3. CPU ISA revision, endianness, ELF class/flags, ABI, floating-point calling convention, FPU/NaN behavior.
4. libc and loader identity/version, sysroot identity/hash, headers and linked libraries.
5. License/source provenance for each SDK, sysroot and library, including redistribution conditions.
6. Independent, revision-specific validation against an authorized runtime or equivalent first-party contract.

Keep the evidence artifact local if it contains identifying paths or proprietary details. Commit only material that is lawful to redistribute and reviewed for secrets/private device data.

## Host inspection helper

[`tools/toolchain/inspect_compiler.py`](../../tools/toolchain/inspect_compiler.py) queries only the compiler explicitly named by the operator. It invokes `--version`, `-dumpmachine`, and `-print-sysroot` without a shell, limits each command to four seconds, and bounds displayed output. It performs no downloads, installs, writes, firmware inspection, or target compatibility inference. Its report always leaves `target_compatibility` **UNKNOWN**.

Example using an operator-selected compiler already installed on the host:

```powershell
python tools/toolchain/inspect_compiler.py --compiler C:\path\to\selected-gcc.exe
```

No DISC compiler was selected or inspected while preparing this change. Target compiler inspection and target build are **NOT RUN**; target build remains **BLOCKED**.
