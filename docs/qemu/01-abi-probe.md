# QEMU-01: firmware-free MIPS ELF probe

**Status:** owner-reported Stage 0, Stage 1, Stage 2 real-ELF ABI verification, separate non-executable-stack hardening, and Stage 3 QEMU binary identity are **PASS**. Stage 4 QEMU target execution remains **BLOCKED / NOT RUN** pending source review, host capability results, independently accepted isolation evidence, and a separate owner GO. See [Stage 4 isolation design and STOP/GO gates](01-isolation-design.md). There is no DISC firmware, sysroot, device, or proprietary artifact involved. A future successful QEMU result would be only a Linux syscall translation smoke, not a stock kernel/player, UI, audio, or device compatibility result.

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
REPO_GIT_DIR=/mnt/c/Users/Edo/Project/sorane/.git
BRANCH=codex/qemu-01-39-20261117
EXPECTED=56d7f3bd7afe5a11eef26577ff478405f381cb65
SOURCE=/home/edo/sorane-qemu01-source-56d7f3b
WORK=/home/edo/sorane-qemu01-build-20261118
SORANE_TEMP_DIR=/home/edo/sorane-qemu01-tmp-20261118
LOGDIR=/home/edo/sorane-qemu01-logs-20261118

test "$(id -u)" -ne 0
git --git-dir="$REPO_GIT_DIR" fetch origin "refs/heads/$BRANCH:refs/remotes/origin/$BRANCH"
if ! git --git-dir="$REPO_GIT_DIR" cat-file -e "$EXPECTED^{commit}" 2>/dev/null; then
  echo "Expected commit is absent from the Windows Git object store; fetch it with Windows Git, then rerun this check." >&2
  exit 2
fi
test "$(git --git-dir="$REPO_GIT_DIR" rev-parse "$EXPECTED^{commit}")" = "$EXPECTED"
git --git-dir="$REPO_GIT_DIR" merge-base --is-ancestor "$EXPECTED" "refs/remotes/origin/$BRANCH"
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
git --git-dir="$REPO_GIT_DIR" archive --format=tar "$EXPECTED" | tar -xf - -C "$SOURCE"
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
bash tools/qemu/abi-probe/build-toolchain.sh 2>&1 | tee /home/edo/sorane-qemu01-logs-20261118/toolchain-build.log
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
bash tools/qemu/abi-probe/build_probe.sh "$ELF" 2>&1 | tee /home/edo/sorane-qemu01-logs-20261118/elf-readelf.log
elf_rc=${PIPESTATUS[0]}
set -e
printf 'elf_readelf_exit=%s\n' "$elf_rc" | tee -a /home/edo/sorane-qemu01-logs-20261118/elf-readelf.log
test "$elf_rc" -eq 0
sha256sum "$ELF" "$ELF.receipt.txt"
```

**Expected evidence:** compiler version/target and flags; ELF, compiler, and readelf hashes; real `readelf -h -A -l -d` output; `verify_elf.py` result; receipt; and exact exit code. A successful Stage 2 verifies only that this real binary matches the configured candidate profile.

### Existing owner-reported Stage 2 artifact and verifier rerun

The owner reports the existing ELF SHA-256 as
`6070c751eedab76fe4e8dc34fd6cde2f5bc8b8e278298796cb9b926d7bf36612`.
Reported `readelf -h -A` evidence is ELF32, little-endian, MIPS R3000,
MIPS32r2, o32, NaN2008, GPR 32, CPR1 64, and hard-float (32-bit CPU,
64-bit FPU). Both `Tag_GNU_MIPS_ABI_FP` and `FP ABI` report that same profile.
The repaired verifier was rerun by the owner against that same artifact at PR
HEAD `3f8127003af5627f58b20853cfe64a003f9742c5` and **PASSed** with exit 0:

```text
PASS: candidate ELF matches configured static MIPS profile checks
This does not establish DISC firmware compatibility or runtime support.
verifier_exit=0
```

Owner-reported hashes for that run: ELF
`6070c751eedab76fe4e8dc34fd6cde2f5bc8b8e278298796cb9b926d7bf36612`,
cross-readelf
`bb2bd37c1b4294cba812eeba453d6c9f7d4f0cbf22730d0c617ad0c633700c0d`, and
repaired verifier
`dd982d14a07baf068c4e006b9e25700d3de0de43edec9846ea30d3150669d284`.
This is owner-reported real execution evidence, not independently reproduced
by Codex.

The owner also reports that `readelf -l` shows neither `PT_INTERP` nor
`PT_DYNAMIC`, but shows `PT_GNU_STACK` with `RWE`. The no-interpreter and no-
dynamic-segment observations are owner-reported; absence of the dynamic section
alone is not used as evidence about `PT_INTERP`.

The owner-reported original ELF has a `PT_GNU_STACK` program header with
`RWE`. The probe source is a trivial `main` and has no known executable-stack
requirement. GNU ld's documented policy makes the absent `.note.GNU-stack`
default target-specific; this evidence does not identify which linked input
caused the original permission, so the cause remains **NOT ISOLATED**.

A minimal probe-only hardening in `tools/qemu/abi-probe/build_probe.sh`
links with `-Wl,-z,noexecstack`, then requires exactly one `GNU_STACK`
program-header entry whose permission field is exactly `RW`. This remains
separate from `verify_elf.py`'s ABI profile checks. The owner reports a
separately built hardened ELF passed the ABI verifier and the strict
program-header check: ELF SHA-256
`8caa8ba468e9e5dda842af1653a5770366e8d66252a243cd6039e1c43b28e26a`,
receipt SHA-256
`6cbca966778cb69cf687e217817f94176d4ae70d6d85cb07aff4a8342cca4edc`,
one `GNU_STACK RW`, and no `PT_INTERP` or `PT_DYNAMIC`. The original
`RWE` artifact and its hash remain unchanged. GNU ld documents
`-z noexecstack` as marking that an executable stack is not required; see
[GNU ld 2.44 options](https://sourceware.org/binutils/docs-2.44/ld/Options.html).

To rerun only the repaired verifier against the existing ELF, fetch the PR
branch and confirm it contains the verifier repair commit, then use:

```bash
REPO_GIT_DIR=/mnt/c/Users/Edo/Project/sorane/.git
BRANCH=codex/qemu-01-39-20261117
VERIFIER_COMMIT=963a18ecf283913635febb79ccc7453069e2d8be
ELF=/home/edo/sorane-qemu01-build-20261118/elf_probe.mipsel
READELF=/home/edo/sorane-qemu01-build-20261118/musl-cross-make/output/bin/mipsel-linux-musl-readelf

git --git-dir="$REPO_GIT_DIR" fetch origin "refs/heads/$BRANCH:refs/remotes/origin/$BRANCH"
if ! git --git-dir="$REPO_GIT_DIR" cat-file -e "$VERIFIER_COMMIT^{commit}" 2>/dev/null; then
  echo "Verifier commit is absent from the Windows Git object store; fetch the PR branch and stop." >&2
  exit 2
fi
git --git-dir="$REPO_GIT_DIR" merge-base --is-ancestor "$VERIFIER_COMMIT" "refs/remotes/origin/$BRANCH"
git --git-dir="$REPO_GIT_DIR" show "$VERIFIER_COMMIT:tools/toolchain/device/verify_elf.py" \
  > /home/edo/sorane-qemu01-logs-20261118/verify_elf.py
test "$(sha256sum "$ELF" | cut -d' ' -f1)" = \
  6070c751eedab76fe4e8dc34fd6cde2f5bc8b8e278298796cb9b926d7bf36612
test -x "$READELF"
sha256sum "$ELF" "$READELF" \
  /home/edo/sorane-qemu01-logs-20261118/verify_elf.py
set +e
python3 /home/edo/sorane-qemu01-logs-20261118/verify_elf.py "$ELF" --readelf "$READELF"
verifier_rc=$?
set -e
printf 'verifier_exit=%s\n' "$verifier_rc"
```

This does not invoke the compiler or QEMU. Preserve the exact command output,
verifier exit code, and artifact hashes as owner-run evidence.

### Separate probe-only executable-stack hardening check

The owner-reported ABI verifier PASS above does not test executable-stack
permissions. The original ELF remains unchanged and its original hash remains
`6070c751eedab76fe4e8dc34fd6cde2f5bc8b8e278298796cb9b926d7bf36612`.

After the PR branch update has been fetched into the Windows Git object store,
archive the updated tracked source into a **new** Linux directory (do not
overwrite the earlier source snapshot). Then build a separately named hardened
ELF with the already-built cross-compiler. This does not rebuild the toolchain
or execute the ELF. Ensure the chosen paths do not already exist; do not delete
or reuse prior artifacts.

```bash
set -euo pipefail
REPO_GIT_DIR=/mnt/c/Users/Edo/Project/sorane/.git
BRANCH=codex/qemu-01-39-20261117
EXPECTED_HEAD=654abd24d1d37b65d939003e23d3e2f0619e4523
SOURCE=/home/edo/sorane-qemu01-source-hardening-654abd2
TOOLCHAIN=/home/edo/sorane-qemu01-build-20261118/musl-cross-make/output
LOGDIR=/home/edo/sorane-qemu01-logs-20261118
ORIGINAL=/home/edo/sorane-qemu01-build-20261118/elf_probe.mipsel
HARDENED=/home/edo/sorane-qemu01-build-20261118/elf_probe.noexecstack.mipsel
READELF="$TOOLCHAIN/bin/mipsel-linux-musl-readelf"

test ! -e "$SOURCE"
test ! -e "$HARDENED"
test -f "$ORIGINAL"
test "$(sha256sum "$ORIGINAL" | cut -d' ' -f1)" = \
  6070c751eedab76fe4e8dc34fd6cde2f5bc8b8e278298796cb9b926d7bf36612
git --git-dir="$REPO_GIT_DIR" fetch origin "refs/heads/$BRANCH:refs/remotes/origin/$BRANCH"
git --git-dir="$REPO_GIT_DIR" cat-file -e "$EXPECTED_HEAD^{commit}"
git --git-dir="$REPO_GIT_DIR" merge-base --is-ancestor "$EXPECTED_HEAD" "refs/remotes/origin/$BRANCH"
mkdir -p "$SOURCE"
git --git-dir="$REPO_GIT_DIR" archive --format=tar "$EXPECTED_HEAD" | tar -xf - -C "$SOURCE"
cd "$SOURCE"
export SORANE_MIPS_TOOLCHAIN_ROOT="$TOOLCHAIN"
set +e
bash tools/qemu/abi-probe/build_probe.sh "$HARDENED" 2>&1 | tee "$LOGDIR/hardened-elf.log"
build_rc=${PIPESTATUS[0]}
set -e
printf 'hardened_probe_exit=%s\n' "$build_rc" | tee -a "$LOGDIR/hardened-elf.log"
test "$build_rc" -eq 0
"$READELF" -l "$HARDENED" | tee "$LOGDIR/hardened-elf-program-headers.txt"
sha256sum "$ORIGINAL" "$HARDENED" "$HARDENED.receipt.txt" "$READELF"
test "$(sha256sum "$ORIGINAL" | cut -d' ' -f1)" = \
  6070c751eedab76fe4e8dc34fd6cde2f5bc8b8e278298796cb9b926d7bf36612
```

**Expected separate evidence:** build script exit 0; ABI verifier PASS for the new
ELF; a single `GNU_STACK` entry with `RW` and no `E`; new hardened ELF and
receipt hashes; and the original ELF hash unchanged. If the linker rejects the
option or emits other permissions, record failure and stop. Do not run
`qemu-mipsel`; this check is compile/link/readelf only.

### Stage 3 — QEMU package identity only; no guest execution

Owner-reported Stage 3 identity inspection completed without launching the ELF: `/usr/bin/qemu-mipsel`, version `10.2.1` (Debian package `1:10.2.1+ds-1ubuntu3.3`), provided by `qemu-user`, binary SHA-256 `7d30ccb62bb20c49fc405636df39362c41f748c0fc053675a8866ffabab13432`. This identifies the WSL binary only. The future disposable guest must record and pin its own binary identity; see [Stage 4 isolation design](01-isolation-design.md). The following commands reproduce package identity inspection only:

```bash
qemu=$(readlink -f "$(command -v qemu-mipsel)")
qemu-mipsel --version
dpkg-query -S "$qemu"
dpkg-query -W -f='${Package} ${Version}\n' qemu-user qemu-user-binfmt 2>/dev/null || true
sha256sum "$qemu"
```

This is host executable identity only. **Do not create an all-true isolation receipt and do not run `run_isolated_qemu.py` in ordinary WSL.** See the [Stage 4 isolation design and STOP/GO checklist](01-isolation-design.md) for evidence gates. The JSON fields remain assertions, not proof; target execution is **BLOCKED / NOT RUN** until independent review and a separate owner GO.

## Evidence status after owner-reported WSL Stages 0–3

| Gate | Status | Basis |
| --- | --- | --- |
| Pinned source/toolchain recipe | **PASS (recipe only)** | Exact musl-cross-make commit and upstream archive checksum pins. |
| WSL capacity and source preflight | **PASS (owner-reported)** | Owner reports Stage 0 passed; preflight values are recorded above. |
| Cross-compiler build and provenance hashes | **PASS (owner-reported)** | Pinned GCC 11.2.0 target `mipsel-linux-musl`, build exit 0, compiler/readelf SHA-256 captured by owner. Exact hash values were not included in this handoff. Host GCC was not substituted. |
| Original MIPS ELF and `readelf` | **PASS for ABI / RWE noted separately (owner-reported)** | Original ELF hash and ABI fields above; no `PT_INTERP` or `PT_DYNAMIC`; original `PT_GNU_STACK RWE` artifact is preserved for comparison. |
| `verify_elf.py` regression fixtures | **PASS (Windows CPython 3.11)** | 18 parser fixtures pass, including matching dual declarations, contradiction, duplicate fields, unsupported values, and CPR1 mismatch. These do not replace checking the real ELF. |
| `verify_elf.py` against real ELF | **PASS (owner-reported real run)** | At HEAD `3f8127003af5627f58b20853cfe64a003f9742c5`, exit 0 against the existing ELF; hashes and output recorded above. |
| Original ELF executable-stack policy | **PASS for separate hardened artifact (owner-reported)** | Original RWE ELF remains unchanged; separate hardened ELF reports GNU_STACK RW and has the owner-reported hash documented in the Stage 4 design note. |
| QEMU package path/hash | **PASS (owner-reported)** | WSL QEMU 10.2.1 package and binary SHA-256 are recorded in the Stage 4 design note. |
| Isolated `qemu-mipsel` execution | **BLOCKED / NOT RUN** | No disposable VM or independent host/guest isolation evidence exists. Ordinary WSL is not an approved execution environment. |
| Sorane UI, stock `mq_player`, DISC compatibility | **NOT RUN** | Outside this issue's acceptance scope; no stock firmware or device was accessed. |

QEMU-02 #40 remains blocked until its separate dependencies and owner gates
are met. This deliverable does not authorize firmware or device activity.
