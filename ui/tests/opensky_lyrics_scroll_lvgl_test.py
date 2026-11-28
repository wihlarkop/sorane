#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 diskOS contributors
"""Exercise Lyrics Focus style pointer scrolling against the vendored LVGL runtime."""
from pathlib import Path
import os
import subprocess
import tempfile

APP = Path(__file__).resolve().parents[1]
LVGL = APP / "lvgl"

with tempfile.TemporaryDirectory(prefix="diskos-lyrics-pointer-") as tmp:
    exe = Path(tmp) / "lyrics_scroll_test"
    sources = sorted((LVGL / "src").rglob("*.c"))
    command = [
        os.environ.get("CC", "cc"), "-g", "-O1", "-Wall", "-Wextra",
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        "-DLV_CONF_INCLUDE_SIMPLE", f"-I{APP}", f"-I{LVGL}",
        str(APP / "tests" / "opensky_lyrics_scroll_lvgl_test.c"),
        *(str(source) for source in sources), "-o", str(exe),
    ]
    subprocess.run(command, check=True)
    result = subprocess.run([str(exe)], check=True, capture_output=True, text=True, timeout=30)
    print(result.stdout, end="")
    if result.stderr:
        print(result.stderr, end="")
    if not result.stdout.rstrip().endswith("HARNESS COMPLETE"):
        raise SystemExit("FAIL LVGL pointer harness did not reach completion")

print("COMPLETE opensky_lyrics_scroll_lvgl_test.py")
