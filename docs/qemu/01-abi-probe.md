# QEMU-01: firmware-free MIPS ELF probe

**Status for this worktree:** source recipe prepared; compiler provenance and
actual ELF **NOT RUN**; isolated QEMU execution **NOT RUN / BLOCKED**. There is
no DISC firmware, sysroot, device, or proprietary artifact involved. A future
successful result is only a Linux syscall translation smoke, not a stock
kernel/player, UI, audio, or device compatibility result.

## Pinned candidate source recipe

The recipe is a community-derived build profile and does not establish the ABI
of any installed DISC firmware. The upstream musl-cross-make repository is
pinned to commit
[`227df8b99103f9c59f6570babf892978e293082f`](https://github.com/richfelker/musl-cross-make/tree/227df8b99103f9c59f6570babf892978e293082f).
That revision supplies source archive versions and SHA-1 pins in its `hashes/`
directory. Its configuration builds GCC 11.2.0, GNU Binutils 2.44, musl 1.2.6,
GMP 6.3.0, MPC 1.3.1, MPFR 4.2.2, and Linux headers 4.19.88-2 for
`mipsel-linux-musl`. GNU components are sourced from GNU release mirrors;
musl is sourced from musl libc's release site. The recipe consumes those
upstream sources locally and does not vendor toolchain binaries in Sorane.

The source project uses SHA-1 archive checksums; the build script retains that
upstream verification and records SHA-256 for each fetched archive and the
resulting compiler/readelf executables. GNU release signature files are
available alongside GCC and Binutils source releases, but this recipe does not
claim signature verification. Review signatures and applicable license texts
before redistributing any output. musl-cross-make build scripts are MIT; the
resulting components retain their respective upstream licenses. No toolchain
binary or source archive is committed here.

The configuration follows the cited community recipe's little-endian MIPS32r2
and NaN2008 settings, and explicitly sets o32. The probe compiler invocation
also passes `-march=mips32r2 -mabi=32 -mhard-float -mfp64 -mnan=2008 -static`.
The expected target is a statically linked ELF32 little-endian MIPS executable
with no interpreter or dynamic dependencies. These are candidate flags only;
they are not inferred from the X2000 product label or a stock executable.

Sources: [community profile](https://github.com/b0hemia/diskOS/blob/53a9cc512d7aec766fd7c5e304e78cac6ca9b7d3/ui/toolchain/mcm-config.mak),
[musl-cross-make license and scope](https://github.com/richfelker/musl-cross-make/blob/227df8b99103f9c59f6570babf892978e293082f/LICENSE),
[upstream README](https://github.com/richfelker/musl-cross-make/blob/227df8b99103f9c59f6570babf892978e293082f/README.md),
[GNU GCC releases](https://ftp.gnu.org/gnu/gcc/gcc-11.2.0/),
[GNU Binutils releases](https://sourceware.org/pub/binutils/releases/),
[musl releases](https://musl.libc.org/releases/).

## Reproduction

Use a new disposable, nonprivileged Linux VM or runner with bounded resources.
The preparation/build stage may need network access to fetch the pinned source
revision and upstream archives. Stop network access before launching QEMU. Do
not mount host devices, secrets, firmware, or private data into the VM. The
scripts refuse root; the QEMU runner also requires an operator-reviewed JSON
receipt affirming the VM gates and applies CPU, address-space, file-size,
core-dump, and wall-clock limits. The receipt is an assertion to review, not an
automatic proof of isolation.

```sh
export SORANE_QEMU_WORKDIR=/tmp/sorane-qemu01-work
tools/qemu/abi-probe/build-toolchain.sh
export SORANE_MIPS_TOOLCHAIN_ROOT="$SORANE_QEMU_WORKDIR/musl-cross-make/output"
tools/qemu/abi-probe/build_probe.sh
```

`build_probe.sh` runs Sorane's conservative
[`verify_elf.py`](../../tools/toolchain/device/verify_elf.py) against real
`readelf -h -A -l -d` output and writes a text receipt containing compiler
version/target, flags and SHA-256 hashes. Preserve the exact output and the
toolchain provenance file from the Linux runner. A source-only test of the ELF
parser is not evidence of a compiler or a real ELF.

After independently confirming the disposable VM, network-disabled execution
phase and no-device/no-firmware conditions, create an operator-reviewed JSON
receipt with these fields:

```json
{
  "disposable_linux_vm": true,
  "nonprivileged_user": true,
  "network_disabled": true,
  "host_devices_unavailable": true,
  "firmware_and_private_data_absent": true,
  "limits": {
    "cpu_seconds": 3,
    "memory_bytes": 134217728,
    "file_size_bytes": 1048576,
    "wall_seconds": 5
  }
}
```

Then run the explicit target executable with the pinned candidate ELF:

```sh
python3 tools/qemu/abi-probe/run_isolated_qemu.py \
  "$PWD/tools/qemu/abi-probe/elf_probe.mipsel" \
  --qemu /usr/bin/qemu-mipsel \
  --isolation-receipt /path/to/reviewed-isolation.json \
  --output qemu-smoke-receipt.json
```

The runner selects QEMU's documented `34Kf` MIPS32 Release 2 model and records
QEMU version/binary SHA-256, ELF SHA-256, stdout, exit code,
timeout, elapsed time, isolation receipt digest and enforced resource limits.
Do not run the command outside a verified disposable Linux VM. `qemu-mipsel`
does not emulate a DISC system, stock kernel, `mq_player`, display, touch,
audio, or device update.

## Evidence status at preparation

| Evidence | Status | Basis |
| --- | --- | --- |
| Pinned source/toolchain recipe | **PASS (recipe only)** | Exact musl-cross-make commit plus its pinned component versions and archive checksum files; no binary toolchain claimed. |
| Compiler/source artifact SHA-256 receipts | **NOT RUN** | This Windows session has no Linux build runner; shell access to GitHub is unavailable. |
| Actual static target ELF and readelf checks | **NOT RUN / BLOCKED** | No MIPS compiler or cross-readelf was installed. |
| qemu-mipsel version, binary hash, execution output/exit | **NOT RUN / BLOCKED** | No QEMU binary and no verified disposable Linux VM/runner were available. |
| Local Python verifier/runner checks | **NOT RUN** | Python launchers are present but inaccessible, and no repository-local Python runtime was found. Bash syntax checks for both shell helpers passed. |
| Sorane UI / stock `mq_player` / DISC compatibility | **NOT RUN** | Outside this issue's acceptance scope; no stock firmware or device was accessed. |

QEMU-02 #40 remains blocked until its separate dependencies and owner gates
are met. This deliverable does not authorize firmware or device activity.
