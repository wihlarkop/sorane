# S3-TGT-01: MIPS toolchain and ELF readiness

## Evidence boundary

The candidate profile below is **VERIFIED as a reported community build recipe**,
not as the ABI used by any specific installed DISC firmware. Firmware revision,
board revision, stock executable ABI, loader, sysroot and Sorane target
compatibility remain **UNKNOWN**. No firmware or device artifact was accessed.

| Item | Status | Evidence / limit |
|---|---|---|
| Community toolchain target | VERIFIED (community recipe only) | diskOS pinned source `53a9cc512d7aec766fd7c5e304e78cac6ca9b7d3`, `ui/toolchain/mcm-config.mak`: `mipsel-linux-musl`; musl-cross-make commit `227df8b99103f9c59f6570babf892978e293082f`. |
| Community compiler/runtime versions | VERIFIED (reported recipe only) | Same file reports GCC 11.2.0, musl 1.2.6, binutils 2.44; its pinned musl-cross-make hashes directory governs source tarballs. These are not compiler binaries or hashes verified by this PR. |
| Reported ISA/ABI flags | VERIFIED (reported recipe only) | Same file reports MIPS32r2, o32 target triple, FP64, NaN2008, with GCC configuration `--with-arch=mips32r2 --with-nan=2008 --with-fp-32=64`. diskos-disco pinned build manifest independently reports static little-endian MIPS32r2/o32/FP64/NaN2008. |
| Exact installed DISC ABI/profile | UNKNOWN | Community records are not first-party firmware manifests and do not identify this owner's installed image. |
| Stock sysroot required | UNKNOWN | Community projects use static musl; Sorane has not inspected a lawful stock sysroot. The candidate static probe intentionally does not require one. |
| Local cross compiler / ELF probe | NOT RUN | `mipsel-linux-musl-gcc` and matching `readelf` were not available on this host; no toolchain was downloaded or built. |
| Sorane runtime/device compatibility | BLOCKED | Requires an exact authorized firmware profile, toolchain provenance, audited ABI/library contract, and separately approved runtime acceptance. |

## Pinned source and licensing notes

- [diskOS toolchain config](https://github.com/b0hemia/diskOS/blob/53a9cc512d7aec766fd7c5e304e78cac6ca9b7d3/ui/toolchain/mcm-config.mak) and [UI README](https://github.com/b0hemia/diskOS/blob/53a9cc512d7aec766fd7c5e304e78cac6ca9b7d3/ui/README.md).
- [diskos-disco build manifest](https://github.com/zmd22/diskos-disco/blob/8707260f35fd77a90f0461ef6026b2bb6c461b5b/payload/mq_ui.build.json) and [workflow](https://github.com/zmd22/diskos-disco/blob/8707260f35fd77a90f0461ef6026b2bb6c461b5b/docs/DEV_WORKFLOW.md).
- Both referenced repositories identify the UI as GPL-3.0-or-later. This PR copies no upstream source code or assets. CMake, Python, and compiler documentation is Sorane-original; the profile values are short factual configuration observations with citations.
- The toolchain itself is not downloaded or redistributed here. Before supplying a toolchain, validate source/archive hashes from its own pinned manifest and applicable licenses.

## Fail-closed opt-in recipe

`cmake/toolchains/sorane-community-mipsel-linux-musl.cmake` requires an
operator-supplied toolchain root via `SORANE_MIPS_TOOLCHAIN_ROOT`. It fails if
the expected target tools are absent; it does not search PATH or select a
system compiler. Its flags implement only the cited community-reported profile.
They do not certify the installed DISC ABI. No `CMAKE_SYSROOT` is inferred.

With a separately reviewed toolchain installed:

```powershell
$env:SORANE_MIPS_TOOLCHAIN_ROOT = 'C:\reviewed\mipsel-toolchain'
$cc = Join-Path $env:SORANE_MIPS_TOOLCHAIN_ROOT 'bin\mipsel-linux-musl-gcc'
$readelf = Join-Path $env:SORANE_MIPS_TOOLCHAIN_ROOT 'bin\mipsel-linux-musl-readelf'
& $cc -march=mips32r2 -mabi=32 -mfp64 -mnan=2008 -static tools/toolchain/device/elf_probe.c -o build-mips-elf-probe
python tools/toolchain/device/verify_elf.py build-mips-elf-probe --readelf $readelf
```

The project-wide CMake file is intentionally not changed here; a future
integration change can add a target-specific probe without affecting the host
app. Expected output is **NOT RUN** until an approved matching compiler is
available.

The verifier checks ELF header, attributes, PT_INTERP and DT_NEEDED. It fails
closed when it cannot confirm a field. A successful check validates only the
candidate ELF's reported properties; it cannot prove stock compatibility,
runtime behavior, or physical device support.

Run the deterministic parser and subprocess regression fixtures with:

```powershell
python tools/toolchain/device/test_verify_elf.py
```

These tests use synthetic captured `readelf` output and subprocess results.
They validate rejection behavior only and are not target compiler or ELF
evidence. The target compiler and ELF probe remain **NOT RUN** until a reviewed,
matching toolchain is available.
