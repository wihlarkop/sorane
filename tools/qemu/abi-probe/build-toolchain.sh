#!/usr/bin/env bash
set -euo pipefail

# Builds an operator-local candidate compiler from the exact source recipe
# recorded in docs/qemu/01-abi-probe.md. It never handles firmware.
readonly MCM_URL="https://github.com/richfelker/musl-cross-make.git"
readonly MCM_COMMIT="227df8b99103f9c59f6570babf892978e293082f"
readonly SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"

if [[ "$(id -u)" -eq 0 ]]; then
  echo "Refusing to build the toolchain as root." >&2
  exit 2
fi
if [[ -z "${SORANE_QEMU_WORKDIR:-}" ]]; then
  echo "Set SORANE_QEMU_WORKDIR to a new, disposable Linux work directory." >&2
  exit 2
fi
if [[ -e "$SORANE_QEMU_WORKDIR" ]]; then
  echo "Refusing to reuse existing work directory: $SORANE_QEMU_WORKDIR" >&2
  exit 2
fi
mkdir -p -- "$SORANE_QEMU_WORKDIR"
git clone --no-checkout --filter=blob:none "$MCM_URL" "$SORANE_QEMU_WORKDIR/musl-cross-make"
git -C "$SORANE_QEMU_WORKDIR/musl-cross-make" fetch --depth=1 origin "$MCM_COMMIT"
git -C "$SORANE_QEMU_WORKDIR/musl-cross-make" checkout --detach FETCH_HEAD
test "$(git -C "$SORANE_QEMU_WORKDIR/musl-cross-make" rev-parse HEAD)" = "$MCM_COMMIT"
cp -- "$SCRIPT_DIR/config.mak" "$SORANE_QEMU_WORKDIR/musl-cross-make/config.mak"

# musl-cross-make verifies source tarballs against the SHA-1 values committed
# in the pinned upstream revision. Record modern local hashes after fetch/build.
make -C "$SORANE_QEMU_WORKDIR/musl-cross-make" -j2
make -C "$SORANE_QEMU_WORKDIR/musl-cross-make" install

readonly TOOLCHAIN="$SORANE_QEMU_WORKDIR/musl-cross-make/output/bin"
readonly CC="$TOOLCHAIN/mipsel-linux-musl-gcc"
readonly READELF="$TOOLCHAIN/mipsel-linux-musl-readelf"
test -x "$CC"
test -x "$READELF"
{
  echo "musl-cross-make commit: $MCM_COMMIT"
  git -C "$SORANE_QEMU_WORKDIR/musl-cross-make" status --short --branch
  "$CC" --version | head -n 1
  "$CC" -dumpmachine
  sha256sum "$CC" "$READELF"
  find "$SORANE_QEMU_WORKDIR/musl-cross-make/sources" -maxdepth 1 -type f -print0 \
    | sort -z | xargs -0 -r sha256sum
} > "$SORANE_QEMU_WORKDIR/toolchain-provenance.txt"
cat "$SORANE_QEMU_WORKDIR/toolchain-provenance.txt"
echo "Toolchain build complete. The generated compiler is a candidate profile, not DISC compatibility evidence."
