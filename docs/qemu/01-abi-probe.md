# QEMU-01: firmware-free MIPS ELF probe

**Status for this worktree:** source recipe prepared; the owner-reported WSL capacity is provisionally sufficient for the bounded toolchain build. Compiler provenance and actual ELF remain **NOT RUN**; isolated QEMU execution remains **BLOCKED / NOT RUN**. There is no DISC firmware, sysroot, device, or proprietary artifact involved. A future successful QEMU result is only a Linux syscall translation smoke, not a stock kernel/player, UI, audio, or device compatibility result.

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

## WSL exploratory build and evidence gates

**Owner-reported preflight (2026-11-18):** Ubuntu-26.04.1 LTS on WSL2, x86_64, 12 logical CPUs, 7.7 GiB total / 7.0 GiB available RAM, 2.0 GiB swap, and 954 GiB reported free on the Linux filesystem. The owner also reported Windows `C:` with 34,309,910,528 bytes free (31.95 GiB). `qemu-mipsel` is 10.2.1, host GCC is 15.2.0, Git is 2.53.0, and `make`, CMake, Python 3, and `readelf` are installed. This is owner-provided evidence, not independently observed by Codex.

The reported resources provisionally permit a `make -j2` build, subject to the fresh preflight below. The Windows `C:` free space is the physical backing limit to watch; WSL's virtual free-space figure does not override it. Build and temporary artifacts must stay under `/home/edo`, never `/tmp` or `/mnt/c`. `/mnt/c` is used only as a read-only source for archiving the exact PR commit into the Linux filesystem. This WSL environment is **not verified as disposable or isolated**. Building a candidate compiler and checking a harmless ELF are separate from executing it; the isolated QEMU gate remains closed.

### Stage 0 — Verify source and capacity, then stage a Linux-filesystem source snapshot

Before starting, rerun the Windows host check in PowerShell. Continue only with at least 25 GiB free on `C:`:

```powershell
$free = (Get-PSDrive -Name C).Free
$free
if ($free -lt 25GB) { throw 'Stop: less than 25 GiB free on host C:' }
```

Then run inside Ubuntu-26.04. Paths are deliberately unique to this exact source HEAD; stop if any already exists. The Linux home filesystem must be `ext4`, have at least 20 GiB available, and have at least 5 GiB `MemAvailable`. The source worktree must contain the expected commit object; the archive below reads that immutable commit, not working-tree files.

```bash
set -euo pipefail
REPO_C=/mnt/c/Users/Edo/Project/sorane/build-win/hux-qemu-20261117/qemu39
EXPECTED=56d7f3bd7afe5a11eef26577ff478405f381cb65
SOURCE=/home/edo/sorane-qemu01-source-56d7f3b
WORK=/home/edo/sorane-qemu01-build-20261118
SORANE_TEMP_DIR=/home/edo/sorane-qemu01-tmp-20261118
LOGDIR=/home/edo/sorane-qemu01-logs-20261118

test "$(id -u)" -ne 0
test "$(git -C "$REPO_C" rev-parse "$EXPECTED^{commit}")" = "$EXPECTED"
test -z "$(git -C "$REPO_C" status --porcelain)"
test "$(findmnt -n -T /home/edo -o FSTYPE)" = ext4
home_bytes=$(df -B1 --output=avail /home/edo | tail -n 1 | tr -d ' ')
mem_kib=$(awk '/^MemAvailable:/ {print $2}' /proc/meminfo)
test "$home_bytes" -ge 21474836480
test "$mem_kib" -ge 5242880
test ! -e "$SOURCE"
test ! -e "$WORK"
test ! -e "$SORANE_TEMP_DIR"
test ! -e "$LOGDIR"
printf 'uid=%s\nfilesystem=%s\nhome_available_bytes=%s\nmem_available_kib=%s\n' \
  "$(id -u)" "$(findmnt -n -T /home/edo -o FSTYPE)" "$home_bytes" "$mem_kib"
mkdir -p "$SOURCE" "$SORANE_TEMP_DIR" "$LOGDIR"
git -C "$REPO_C" archive --format=tar "$EXPECTED" | tar -xf - -C "$SOURCE"
cd "$SOURCE"
git --version
sha256sum tools/qemu/abi-probe/build-toolchain.sh \
  tools/qemu/abi-probe/build_probe.sh \
  tools/qemu/abi-probe/config.mak \
  tools/qemu/abi-probe/elf_probe.c \
  tools/toolchain/device/verify_elf.py
```

This archives tracked files from the verified commit into `/home/edo`; it writes no build output to `/mnt/c`.

### Stage 1 — Build the pinned cross-toolchain only

Run only after Stage 0 succeeds. The script refuses root and refuses an existing work directory. It pins musl-cross-make commit `227df8b99103f9c59f6570babf892978e293082f`, uses the reviewed `config.mak`, and invokes `make -j2`. Keep the full terminal output and log under `/home/edo`.

```bash
cd /home/edo/sorane-qemu01-source-56d7f3b
export SORANE_QEMU_WORKDIR=/home/edo/sorane-qemu01-build-20261118
export SORANE_TEMP_DIR=/home/edo/sorane-qemu01-tmp-20261118
export TMPDIR="$SORANE_TEMP_DIR"
set +e
tools/qemu/abi-probe/build-toolchain.sh 2>&1 | tee /home/edo/sorane-qemu01-logs-20261118/toolchain-build.log
build_rc=${PIPESTATUS[0]}
set -e
printf 'toolchain_build_exit=%s\n' "$build_rc" | tee -a /home/edo/sorane-qemu01-logs-20261118/toolchain-build.log
test "$build_rc" -eq 0
df -h /home/edo
```

**Expected evidence:** pinned musl-cross-make commit; GCC `11.2.0`; target `mipsel-linux-musl`; source archive SHA-256 values; compiler and matching cross-readelf SHA-256 values; exact exit code; and final Linux filesystem free space. These identify the candidate toolchain only; they do not establish DISC ABI compatibility.

### Stage 2 — Compile and inspect the real static ELF

Run only if Stage 1 succeeds. Output stays outside the Git checkout and under `/home/edo`.

```bash
cd /home/edo/sorane-qemu01-source-56d7f3b
export SORANE_MIPS_TOOLCHAIN_ROOT=/home/edo/sorane-qemu01-build-20261118/musl-cross-make/output
ELF=/home/edo/sorane-qemu01-build-20261118/elf_probe.mipsel
test ! -e "$ELF"
set +e
tools/qemu/abi-probe/build_probe.sh "$ELF" 2>&1 | tee /home/edo/sorane-qemu01-logs-20261118/elf-readelf.log
elf_rc=${PIPESTATUS[0]}
set -e
printf 'elf_readelf_exit=%s\n' "$elf_rc" | tee -a /home/edo/sorane-qemu01-logs-20261118/elf-readelf.log
test "$elf_rc" -eq 0
sha256sum "$ELF" "$ELF.receipt.txt"
```

**Expected evidence:** compiler version/target and flags; ELF, compiler, and readelf hashes; real `readelf -h -A -l -d` output; `verify_elf.py` result; receipt; and exact exit code. A successful Stage 2 verifies only that this real binary matches the configured candidate profile.

### Stage 3 — QEMU package identity only; no guest execution

The owner-reported `qemu-mipsel` version is `10.2.1`. If desired, record its resolved path, package provenance, and binary SHA-256 without launching the ELF:

```bash
qemu=$(readlink -f "$(command -v qemu-mipsel)")
qemu-mipsel --version
dpkg-query -S "$qemu"
dpkg-query -W -f='${Package} ${Version}\n' qemu-user qemu-user-binfmt 2>/dev/null || true
sha256sum "$qemu"
```

This is host executable identity only. **Do not create an all-true isolation receipt and do not run `run_isolated_qemu.py` in ordinary WSL.** QEMU execution requires separate, independently verified evidence for a disposable nonprivileged environment, effective network denial/non-escape, no devices or private data, and the runner's enforced resource limits. The isolation JSON fields are assertions, not proof. Until those gates are independently established, target execution is **BLOCKED / NOT RUN**.

## Evidence status after WSL preflight

| Gate | Status | Basis |
| --- | --- | --- |
| Pinned source/toolchain recipe | **PASS (recipe only)** | Exact musl-cross-make commit and upstream archive checksum pins; no binary toolchain claimed yet. |
| WSL capacity preflight | **PASS (owner-reported; provisional)** | 12 CPUs, 7.0 GiB available RAM, 2.0 GiB swap, 954 GiB reported Linux free space, and 31.95 GiB Windows `C:` free as reported on 2026-11-18. Must rerun the gates immediately before Stage 1. |
| Cross-compiler build and provenance hashes | **NOT RUN** | Awaiting manual Stage 1. Host GCC is not used as a substitute. |
| Real MIPS ELF and `readelf` / `verify_elf.py` | **NOT RUN** | Awaiting manual Stage 2 with the built cross-compiler. |
| QEMU package path/hash | **NOT RUN** | Version `10.2.1` is owner-reported; optional Stage 3 records package identity only. |
| Isolated `qemu-mipsel` execution | **BLOCKED / NOT RUN** | Ordinary WSL is not verified disposable or network-isolated. No isolation receipt will be fabricated. |
| Sorane UI, stock `mq_player`, DISC compatibility | **NOT RUN** | Outside this issue's acceptance scope; no stock firmware or device was accessed. |
QEMU-02 #40 remains blocked until its separate dependencies and owner gates
are met. This deliverable does not authorize firmware or device activity.
