#!/usr/bin/env sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cc=${CC:-}
if [ -z "$cc" ]; then
    if command -v clang >/dev/null 2>&1; then cc=clang
    elif command -v gcc >/dev/null 2>&1; then cc=gcc
    elif command -v cc >/dev/null 2>&1; then cc=cc
    else echo "NOT RUN: no C11 compiler found (set CC)" >&2; exit 2
    fi
fi
tmp=$(mktemp -d "${TMPDIR:-/tmp}/sorane-lyrics.XXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM

"$cc" -std=c11 -Wall -Wextra -Wpedantic -Wconversion -Werror \
    -fsanitize=address,undefined -fno-omit-frame-pointer \
    "$root/src/lyrics/lrc.c" "$root/tools/lyrics/test_lrc.c" \
    -o "$tmp/test_lrc"
"$tmp/test_lrc"
