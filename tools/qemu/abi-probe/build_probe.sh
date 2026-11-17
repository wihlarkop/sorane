#!/usr/bin/env bash
set -euo pipefail

if [[ "$(id -u)" -eq 0 ]]; then
  echo "Refusing to build the probe as root." >&2
  exit 2
fi
if [[ -z "${SORANE_MIPS_TOOLCHAIN_ROOT:-}" ]]; then
  echo "Set SORANE_MIPS_TOOLCHAIN_ROOT to the reviewed local toolchain output/bin parent." >&2
  exit 2
fi

readonly SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
readonly REPO_ROOT="$(cd -- "$SCRIPT_DIR/../../.." && pwd -P)"
readonly CC="$SORANE_MIPS_TOOLCHAIN_ROOT/bin/mipsel-linux-musl-gcc"
readonly READELF="$SORANE_MIPS_TOOLCHAIN_ROOT/bin/mipsel-linux-musl-readelf"
readonly ELF="${1:-$SCRIPT_DIR/elf_probe.mipsel}"
test -x "$CC" || { echo "Missing compiler: $CC" >&2; exit 2; }
test -x "$READELF" || { echo "Missing readelf: $READELF" >&2; exit 2; }

# This probe has no executable-stack requirement. Keep this linker hardening
# separate from the configured ABI checks performed by verify_elf.py.
flags=(-march=mips32r2 -mabi=32 -mhard-float -mfp64 -mnan=2008 -static -fno-pie -no-pie -Os -Wl,-z,noexecstack)
"$CC" "${flags[@]}" "$SCRIPT_DIR/elf_probe.c" -o "$ELF"
python3 "$REPO_ROOT/tools/toolchain/device/verify_elf.py" "$ELF" --readelf "$READELF"
stack_flags=$("$READELF" -l "$ELF" | awk '$1 == "GNU_STACK" { print $(NF - 1); count++ } END { if (count != 1) exit 1 }')
if [[ "$stack_flags" != "RW" ]]; then
  echo "FAIL: expected exactly one non-executable GNU_STACK segment with RW permissions; got: $stack_flags" >&2
  exit 1
fi
{
  echo "compiler: $CC"
  "$CC" --version | head -n 1
  echo "target: $("$CC" -dumpmachine)"
  printf 'flags:'; printf ' %q' "${flags[@]}"; echo
  sha256sum "$CC" "$READELF" "$ELF"
  "$READELF" -h -A -l -d "$ELF"
} > "${ELF}.receipt.txt"
echo "Receipt: ${ELF}.receipt.txt"
