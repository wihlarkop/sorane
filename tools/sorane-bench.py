#!/usr/bin/env python3
"""Sorane Next synthetic library generator, telemetry parser, and probe script emitter.

Python 3 stdlib only. Aligns with Report C §6 provisional memory/performance budgets:
  - Usable memory (MemAvailable - HighAtomic) >= 25 MiB idle
  - Usable memory (MemAvailable - HighAtomic) >= 12 MiB worst scenario
  - UI + core RSS <= 12 MiB idle (Now Playing)
  - UI + core RSS <= 20 MiB Songs open
"""

from __future__ import annotations

import argparse
import json
import os
import random
import re
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path
from typing import Any

ALLOWED_COUNTS = (1000, 10000, 30000, 60000)
MIB = 1024 * 1024

# Report C §6 PROVISIONAL budgets (revise after first device baseline).
BUDGET_USABLE_IDLE_MIB = 25.0
BUDGET_USABLE_WORST_MIB = 12.0
BUDGET_UI_CORE_IDLE_MIB = 12.0
BUDGET_UI_CORE_SONGS_MIB = 20.0

ASCII_ARTISTS = (
    "Northern Drift",
    "Glass Harbor",
    "Autumn Signal",
    "Quiet Telegraph",
    "Cedar & Wire",
    "Silver Meridian",
    "Paper Observatory",
    "Echoes of Nine",
    "Field Notes Ensemble",
    "Lantern District",
)

CJK_ARTISTS = (
    "宇多田ヒカル",
    "坂本龍一",
    "久石譲",
    "陳奕迅",
    "王菲",
    "아이유",
    "東京事変",
    "星野源",
)

ACCENTED_ARTISTS = (
    "Björk Synthetic",
    "Sigur Rós Test",
    "Cafè Lumière",
    "Noël & Co",
)

ALBUM_WORDS = (
    "Sessions",
    "Nocturnes",
    "Blueprints",
    "Postcards",
    "Horizon",
    "Sketches",
    "Monoliths",
    "夜想曲",
    "記憶の風景",
    "밤하늘",
)

TRACK_WORDS = (
    "Prelude",
    "Drift",
    "Transit",
    "Courtyard",
    "Rain on Glass",
    "Still Water",
    "風の通り道",
    "光と影",
    "새벽의노래",
    "Epilogue",
)

# Valid minimal 44.1 kHz, 16-bit, stereo silent WAV (1 silent frame = 48 bytes total).
def make_minimal_silent_wav(frames: int = 1, sample_rate: int = 44100, channels: int = 2) -> bytes:
    bits = 16
    block_align = channels * (bits // 8)
    byte_rate = sample_rate * block_align
    data_size = frames * block_align
    riff_size = 36 + data_size
    header = struct.pack(
        "<4sI4s4sIHHIIHH4sI",
        b"RIFF",
        riff_size,
        b"WAVE",
        b"fmt ",
        16,
        1,  # PCM
        channels,
        sample_rate,
        byte_rate,
        block_align,
        bits,
        b"data",
        data_size,
    )
    return header + (b"\x00" * data_size)


def _png_chunk(tag: bytes, payload: bytes) -> bytes:
    crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
    return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)


def make_synthetic_png(width: int, height: int) -> bytes:
    """Create a valid RGB PNG using only Python stdlib (zero copyrighted imagery)."""
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    # Use a deterministic striped scanline pattern that compresses quickly.
    raw_rows = bytearray()
    row_a = b"\x00" + (b"\x18\x32\x4d" * width)
    row_b = b"\x00" + (b"\x4d\x6a\x82" * width)
    for y in range(height):
        raw_rows.extend(row_a if (y // 16) % 2 == 0 else row_b)
    idat = zlib.compress(bytes(raw_rows), level=1)
    return b"\x89PNG\r\n\x1a\n" + _png_chunk(b"IHDR", ihdr) + _png_chunk(b"IDAT", idat) + _png_chunk(b"IEND", b"")


def _safe_component(s: str, max_bytes: int = 120) -> str:
    s = re.sub(r'[<>:"/\\|?*\x00-\x1f]', "_", s).strip(" .")
    raw = s.encode("utf-8")
    if len(raw) <= max_bytes:
        return s
    return raw[:max_bytes].decode("utf-8", errors="ignore").rstrip(" .")


def generate_library(
    out_dir: Path,
    count: int,
    with_covers: bool = False,
    seed: int = 42,
    stub_mode: str = "wav",
    force: bool = False,
) -> dict[str, Any]:
    """Generate a synthetic audio library tree for benchmarking."""
    if out_dir.exists() and any(out_dir.iterdir()) and not force:
        raise FileExistsError(f"Output directory is not empty: {out_dir} (use --force to allow)")

    rng = random.Random(seed)
    out_dir.mkdir(parents=True, exist_ok=True)
    wav_bytes = make_minimal_silent_wav() if stub_mode == "wav" else b""

    all_artists = ASCII_ARTISTS + CJK_ARTISTS + ACCENTED_ARTISTS
    cjk_count = 0
    multidisc_count = 0
    longpath_count = 0
    covers_created = 0
    created_album_dirs: set[Path] = set()

    # Keep average ~10 tracks per album to produce realistic album/artist fan-out.
    tracks_per_album = 10
    num_albums = max(1, (count + tracks_per_album - 1) // tracks_per_album)

    written = 0
    for album_idx in range(num_albums):
        if written >= count:
            break
        artist = rng.choice(all_artists)
        is_cjk = any(ord(ch) > 0x2E80 for ch in artist)
        is_multidisc = (album_idx % 5 == 0)
        is_longpath = (album_idx % 7 == 0)
        year = rng.randint(1975, 2026)
        album_base = f"{year} - {rng.choice(ALBUM_WORDS)} Vol.{album_idx + 1}"
        if is_longpath:
            album_dir_name = _safe_component(
                f"{album_base} - Extended Synthetic Benchmark Edition With Long Directory Title",
                max_bytes=96,
            )
            sub_bucket = "LongPathCollection/SyntheticArchive"
        else:
            album_dir_name = _safe_component(album_base, max_bytes=80)
            sub_bucket = "Library"

        artist_dir = _safe_component(artist, max_bytes=64)
        album_path = out_dir / sub_bucket / artist_dir / album_dir_name

        discs = (1, 2) if is_multidisc else (1,)
        for disc in discs:
            if written >= count:
                break
            target_dir = album_path / f"Disc {disc}" if is_multidisc else album_path
            target_dir.mkdir(parents=True, exist_ok=True)
            tracks_this_disc = 5 if is_multidisc else tracks_per_album
            for t in range(1, tracks_this_disc + 1):
                if written >= count:
                    break
                word = rng.choice(TRACK_WORDS)
                if is_longpath:
                    fname = _safe_component(
                        f"{t:02d} - {word} (Synthetic Benchmark Silent Test Take {album_idx + 1}-{disc}-{t}).wav",
                        max_bytes=96,
                    )
                else:
                    fname = _safe_component(f"{t:02d} - {word}.wav", max_bytes=80)
                if not fname.lower().endswith(".wav"):
                    fname += ".wav"
                file_path = target_dir / fname
                file_path.write_bytes(wav_bytes)
                written += 1
                if is_cjk or any(ord(ch) > 0x2E80 for ch in fname):
                    cjk_count += 1
                if is_multidisc:
                    multidisc_count += 1
                if is_longpath:
                    longpath_count += 1

        if with_covers and album_path not in created_album_dirs:
            created_album_dirs.add(album_path)
            if covers_created < 20:
                (album_path / "cover.png").write_bytes(make_synthetic_png(600, 600))
                covers_created += 1

    stress_cover_info: dict[str, Any] | None = None
    if with_covers:
        # 2400x2400 RGB PNG = 5.76 Mpx (just under cover.c MAX_PIXELS=6M) -> ~23 MiB RGBA decode peak.
        stress_dir = out_dir / "CoverStress_LargePNG"
        stress_dir.mkdir(parents=True, exist_ok=True)
        stress_path = stress_dir / "cover.png"
        png_bytes = make_synthetic_png(2400, 2400)
        stress_path.write_bytes(png_bytes)
        (stress_dir / "01 - Cover Budget Probe.wav").write_bytes(wav_bytes)
        (stress_dir / "README.txt").write_text(
            "Synthetic 2400x2400 (5.76 Mpx) RGB PNG for cover.c peak-decode memory testing.\n"
            "Just under MAX_PIXELS (6M): full RGBA decode allocates ~23 MiB.\n",
            encoding="utf-8",
        )
        stress_cover_info = {
            "path": str(stress_path),
            "dimensions": "2400x2400",
            "pixels": 2400 * 2400,
            "file_bytes": len(png_bytes),
            "estimated_rgba_bytes": 2400 * 2400 * 4,
        }
        covers_created += 1

    manifest = {
        "schema": "sorane.bench.library.v1",
        "out_dir": str(out_dir),
        "tracks_generated": written,
        "albums_generated": num_albums,
        "stub_mode": stub_mode,
        "stub_file_bytes": len(wav_bytes),
        "cjk_tracks": cjk_count,
        "multidisc_tracks": multidisc_count,
        "longpath_tracks": longpath_count,
        "covers_created": covers_created,
        "stress_cover": stress_cover_info,
        "seed": seed,
        "copyrighted_content": False,
        "note": (
            "Each .wav is a valid 44.1 kHz 16-bit stereo silent stub (48 bytes)."
            if stub_mode == "wav"
            else "Each .wav is a 0-byte empty stub (path/tree scaling only; not playable by MPD)."
        ),
    }
    (out_dir / "manifest.json").write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    return manifest


def parse_meminfo_text(text: str) -> dict[str, Any]:
    kv_kb: dict[str, int] = {}
    for line in text.splitlines():
        m = re.match(r"^([A-Za-z0-9_()]+):\s+(\d+)\s*kB", line.strip())
        if m:
            kv_kb[m.group(1)] = int(m.group(2))
    mem_total = kv_kb.get("MemTotal")
    mem_free = kv_kb.get("MemFree")
    cached = kv_kb.get("Cached", 0)
    buffers = kv_kb.get("Buffers", 0)
    estimated = False
    if "MemAvailable" in kv_kb:
        mem_avail = kv_kb["MemAvailable"]
    else:
        mem_avail = (mem_free or 0) + cached + buffers
        estimated = True
    return {
        "mem_total_bytes": mem_total * 1024 if mem_total is not None else None,
        "mem_free_bytes": mem_free * 1024 if mem_free is not None else None,
        "mem_available_bytes": mem_avail * 1024,
        "mem_available_estimated": estimated,
        "buffers_bytes": buffers * 1024,
        "cached_bytes": cached * 1024,
        "swap_total_bytes": kv_kb.get("SwapTotal", 0) * 1024,
    }


def parse_pagetypeinfo_text(text: str, page_size: int = 4096) -> dict[str, Any]:
    """Sum free HighAtomic pages across all orders from /proc/pagetypeinfo."""
    high_atomic_bytes = 0
    lines_matched = 0
    for line in text.splitlines():
        if "type" not in line or "HighAtomic" not in line:
            continue
        m = re.search(r"type\s+HighAtomic\s+(.*)$", line)
        if not m:
            continue
        counts = [int(tok) for tok in m.group(1).split() if tok.isdigit()]
        for order, n_pages in enumerate(counts):
            high_atomic_bytes += n_pages * (page_size << order)
        lines_matched += 1
    return {
        "high_atomic_bytes": high_atomic_bytes,
        "high_atomic_lines": lines_matched,
        "page_size": page_size,
    }


def parse_smaps_text(text: str) -> dict[str, int]:
    """Aggregate RSS/PSS/Private_Dirty/Clean from /proc/<pid>/smaps (kernel 4.4 safe)."""
    totals = {
        "size_bytes": 0,
        "rss_bytes": 0,
        "pss_bytes": 0,
        "private_dirty_bytes": 0,
        "private_clean_bytes": 0,
        "shared_dirty_bytes": 0,
        "shared_clean_bytes": 0,
    }
    key_map = {
        "Size": "size_bytes",
        "Rss": "rss_bytes",
        "Pss": "pss_bytes",
        "Private_Dirty": "private_dirty_bytes",
        "Private_Clean": "private_clean_bytes",
        "Shared_Dirty": "shared_dirty_bytes",
        "Shared_Clean": "shared_clean_bytes",
    }
    for line in text.splitlines():
        m = re.match(r"^([A-Za-z_]+):\s+(\d+)\s*kB", line.strip())
        if m and m.group(1) in key_map:
            totals[key_map[m.group(1)]] += int(m.group(2)) * 1024
    return totals


def parse_proc_status_text(text: str) -> dict[str, int | None]:
    out: dict[str, int | None] = {"vm_rss_bytes": None, "vm_hwm_bytes": None, "vm_size_bytes": None}
    key_map = {"VmRSS": "vm_rss_bytes", "VmHWM": "vm_hwm_bytes", "VmSize": "vm_size_bytes"}
    for line in text.splitlines():
        m = re.match(r"^([A-Za-z]+):\s+(\d+)\s*kB", line.strip())
        if m and m.group(1) in key_map:
            out[key_map[m.group(1)]] = int(m.group(2)) * 1024
    return out


def parse_proc_stat_text(text: str) -> dict[str, Any] | None:
    """Parse /proc/<pid>/stat safely even when comm contains spaces or parentheses."""
    s = text.strip()
    lp = s.find("(")
    rp = s.rfind(")")
    if lp < 0 or rp < 0 or rp <= lp:
        return None
    comm = s[lp + 1 : rp]
    fields = s[rp + 2 :].split()
    # After comm: fields[0]=state, [7]=minflt, [9]=majflt, [11]=utime, [12]=stime
    if len(fields) < 13:
        return None
    return {
        "comm": comm,
        "state": fields[0],
        "minflt": int(fields[7]),
        "majflt": int(fields[9]),
        "utime": int(fields[11]),
        "stime": int(fields[12]),
    }


def evaluate_telemetry(
    meminfo_text: str,
    pagetypeinfo_text: str,
    smaps_text: str | None = None,
    status_text: str | None = None,
    stat_text: str | None = None,
    mode: str = "idle",
    page_size: int = 4096,
) -> dict[str, Any]:
    mem = parse_meminfo_text(meminfo_text)
    pt = parse_pagetypeinfo_text(pagetypeinfo_text, page_size=page_size)
    usable_bytes = mem["mem_available_bytes"] - pt["high_atomic_bytes"]

    smaps = parse_smaps_text(smaps_text) if smaps_text is not None else None
    status = parse_proc_status_text(status_text) if status_text is not None else None
    stat = parse_proc_stat_text(stat_text) if stat_text is not None else None

    vm_rss_bytes: int | None = None
    vm_hwm_bytes: int | None = None
    if status is not None and status["vm_rss_bytes"] is not None:
        vm_rss_bytes = status["vm_rss_bytes"]
    elif smaps is not None:
        vm_rss_bytes = smaps["rss_bytes"]
    if status is not None:
        vm_hwm_bytes = status["vm_hwm_bytes"]

    private_dirty_bytes = smaps["private_dirty_bytes"] if smaps is not None else None

    # Check against Report C §6 PROVISIONAL budgets.
    checks: list[dict[str, Any]] = []
    usable_mib = usable_bytes / MIB

    def add_check(name: str, actual_mib: float | None, op: str, limit_mib: float, applicable: bool = True) -> None:
        if not applicable or actual_mib is None:
            checks.append(
                {
                    "name": name,
                    "status": "SKIP",
                    "actual_mib": round(actual_mib, 2) if actual_mib is not None else None,
                    "rule": f"{op} {limit_mib:.1f} MiB (provisional)",
                }
            )
            return
        ok = actual_mib >= limit_mib if op == ">=" else actual_mib <= limit_mib
        checks.append(
            {
                "name": name,
                "status": "PASS" if ok else "FAIL",
                "actual_mib": round(actual_mib, 2),
                "rule": f"{op} {limit_mib:.1f} MiB (provisional)",
            }
        )

    add_check(
        "usable_memory_idle",
        usable_mib,
        ">=",
        BUDGET_USABLE_IDLE_MIB,
        applicable=(mode == "idle"),
    )
    add_check(
        "usable_memory_worst",
        usable_mib,
        ">=",
        BUDGET_USABLE_WORST_MIB,
        applicable=True,
    )
    rss_mib = (vm_rss_bytes / MIB) if vm_rss_bytes is not None else None
    add_check(
        "ui_core_rss_idle",
        rss_mib,
        "<=",
        BUDGET_UI_CORE_IDLE_MIB,
        applicable=(mode == "idle"),
    )
    add_check(
        "ui_core_rss_songs_open",
        rss_mib,
        "<=",
        BUDGET_UI_CORE_SONGS_MIB,
        applicable=(mode == "songs-open"),
    )

    overall_pass = all(c["status"] != "FAIL" for c in checks)
    return {
        "schema": "sorane.bench.telemetry.v1",
        "budget_source": "Report C §6 (PROVISIONAL - not yet device-measured)",
        "mode": mode,
        "mem_available_bytes": mem["mem_available_bytes"],
        "mem_available_estimated": mem["mem_available_estimated"],
        "high_atomic_bytes": pt["high_atomic_bytes"],
        "usable_bytes": usable_bytes,
        "vm_rss_bytes": vm_rss_bytes,
        "vm_hwm_bytes": vm_hwm_bytes,
        "private_dirty_bytes": private_dirty_bytes,
        "majflt": stat["majflt"] if stat is not None else None,
        "meminfo": mem,
        "pagetypeinfo": pt,
        "smaps": smaps,
        "proc_stat": stat,
        "checks": checks,
        "overall": "PASS" if overall_pass else "FAIL",
    }


def format_telemetry_text(res: dict[str, Any]) -> str:
    def fmt_mib(val: int | None) -> str:
        return "n/a" if val is None else f"{val / MIB:.2f} MiB ({val} B)"

    lines = [
        f"Sorane Next telemetry [{res['overall']}] mode={res['mode']}",
        f"Budgets: {res['budget_source']}",
        f"  MemAvailable : {fmt_mib(res['mem_available_bytes'])}"
        + (" [estimated]" if res["mem_available_estimated"] else ""),
        f"  HighAtomic   : {fmt_mib(res['high_atomic_bytes'])}",
        f"  usable_bytes : {fmt_mib(res['usable_bytes'])}",
        f"  VmRSS        : {fmt_mib(res['vm_rss_bytes'])}",
        f"  VmHWM        : {fmt_mib(res['vm_hwm_bytes'])}",
        f"  Private_Dirty: {fmt_mib(res['private_dirty_bytes'])}",
    ]
    if res["majflt"] is not None:
        lines.append(f"  majflt       : {res['majflt']}")
    lines.append("Checks:")
    for c in res["checks"]:
        act = "n/a" if c["actual_mib"] is None else f"{c['actual_mib']:.2f} MiB"
        lines.append(f"  [{c['status']}] {c['name']}: {act} (target {c['rule']})")
    return "\n".join(lines) + "\n"


def render_device_probe_script(
    interval: int = 1,
    out_log: str = "/tmp/sorane-bench.log",
    procs: str = "discui mpd discsys discd",
) -> str:
    """Return a read-only POSIX sh probe script suitable for BusyBox ash on the Disc."""
    return f"""#!/bin/sh
# Sorane Next read-only device memory telemetry probe (Report C §6).
# Strictly read-only on /proc; appends only to {out_log}.
# Stop with Ctrl-C (SIGINT) or SIGTERM.

OUT="{out_log}"
INTERVAL="{interval}"
PROCS="{procs}"

echo "# sorane-bench probe start $(date -u +%Y-%m-%dT%H:%M:%SZ)" >> "$OUT"

while true; do
    ts="$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    {{
        echo "=== SAMPLE ts=$ts ==="
        echo "--- /proc/meminfo ---"
        cat /proc/meminfo
        echo "--- /proc/pagetypeinfo ---"
        cat /proc/pagetypeinfo
        for name in $PROCS; do
            for pid in $(pidof "$name" 2>/dev/null); do
                [ -r "/proc/$pid/stat" ] || continue
                echo "--- proc name=$name pid=$pid status ---"
                grep -E '^(Name|VmSize|VmRSS|VmHWM):' "/proc/$pid/status" 2>/dev/null || true
                echo "--- proc name=$name pid=$pid stat ---"
                cat "/proc/$pid/stat" 2>/dev/null || true
                echo "--- proc name=$name pid=$pid smaps ---"
                if [ -r "/proc/$pid/smaps" ]; then
                    grep -E '^(Size|Rss|Pss|Shared_Clean|Shared_Dirty|Private_Clean|Private_Dirty):' "/proc/$pid/smaps" 2>/dev/null || true
                fi
            done
        done
    }} >> "$OUT"
    sleep "$INTERVAL"
done
"""


def _run_self_test() -> int:
    class BenchSelfTest(unittest.TestCase):
        def test_minimal_wav_header(self) -> None:
            wav = make_minimal_silent_wav()
            self.assertEqual(len(wav), 48)
            self.assertEqual(wav[0:4], b"RIFF")
            self.assertEqual(wav[8:12], b"WAVE")
            riff_size = struct.unpack("<I", wav[4:8])[0]
            self.assertEqual(riff_size, len(wav) - 8)
            self.assertEqual(wav[44:48], b"\x00\x00\x00\x00")

        def test_synthetic_library_and_covers(self) -> None:
            with tempfile.TemporaryDirectory() as td:
                out = Path(td) / "lib"
                manifest = generate_library(out, count=40, with_covers=True, seed=7, stub_mode="wav")
                self.assertEqual(manifest["tracks_generated"], 40)
                self.assertGreater(manifest["cjk_tracks"], 0)
                self.assertGreater(manifest["multidisc_tracks"], 0)
                self.assertGreater(manifest["longpath_tracks"], 0)
                self.assertIsNotNone(manifest["stress_cover"])
                stress_png = Path(manifest["stress_cover"]["path"]).read_bytes()
                self.assertTrue(stress_png.startswith(b"\x89PNG\r\n\x1a\n"))
                w, h = struct.unpack(">II", stress_png[16:24])
                self.assertEqual((w, h), (2400, 2400))

        def test_parse_telemetry_pass_and_fail(self) -> None:
            mem_ok = (
                "MemTotal:       120320 kB\n"
                "MemFree:         20000 kB\n"
                "Buffers:          2048 kB\n"
                "Cached:          18000 kB\n"
                "MemAvailable:    40960 kB\n"  # 40 MiB
                "SwapTotal:           0 kB\n"
            )
            pt_low = (
                "Node 0, zone   Normal, type   HighAtomic 0 0 0 0 0 0 0 0 0 0 0\n"
                "Node 0, zone   Normal, type      Movable 10 5 2 1 0 0 0 0 0 0 0\n"
            )
            # 10 MiB RSS, 2 MiB Private_Dirty
            smaps_ok = (
                "Size:              20480 kB\n"
                "Rss:                6144 kB\n"
                "Private_Dirty:      1536 kB\n"
                "Rss:                4096 kB\n"
                "Private_Dirty:       512 kB\n"
            )
            status_ok = "VmRSS:\t   10240 kB\nVmHWM:\t   11264 kB\n"
            stat_ok = "123 (disc ui(v2)) S 1 1 1 0 -1 0 100 0 7 0 55 12 0 0 20 0 1 0 100 0 0\n"
            res_ok = evaluate_telemetry(mem_ok, pt_low, smaps_ok, status_ok, stat_ok, mode="idle")
            self.assertEqual(res_ok["overall"], "PASS")
            self.assertEqual(res_ok["usable_bytes"], 40 * MIB)
            self.assertEqual(res_ok["vm_rss_bytes"], 10 * MIB)
            self.assertEqual(res_ok["vm_hwm_bytes"], 11 * MIB)
            self.assertEqual(res_ok["private_dirty_bytes"], 2 * MIB)
            self.assertEqual(res_ok["majflt"], 7)

            # HighAtomic reserves 16 MiB (4 * order-10 = 4 * 4 MiB = 16 MiB)
            # MemAvailable 24 MiB -> usable = 8 MiB (< 12 MiB worst budget!)
            mem_tight = (
                "MemTotal:       120320 kB\n"
                "MemAvailable:    24576 kB\n"
            )
            pt_high = "Node 0, zone   Normal, type   HighAtomic 0 0 0 0 0 0 0 0 0 0 4\n"
            status_big = "VmRSS:\t   22528 kB\nVmHWM:\t   26624 kB\n"  # 22 MiB > 20 MiB songs-open
            res_fail = evaluate_telemetry(mem_tight, pt_high, smaps_ok, status_big, stat_ok, mode="songs-open")
            self.assertEqual(res_fail["overall"], "FAIL")
            self.assertEqual(res_fail["high_atomic_bytes"], 16 * MIB)
            self.assertEqual(res_fail["usable_bytes"], 8 * MIB)
            statuses = {c["name"]: c["status"] for c in res_fail["checks"]}
            self.assertEqual(statuses["usable_memory_worst"], "FAIL")
            self.assertEqual(statuses["ui_core_rss_songs_open"], "FAIL")

        def test_device_probe_script_is_readonly(self) -> None:
            script = render_device_probe_script()
            self.assertTrue(script.startswith("#!/bin/sh\n"))
            for token in ("/proc/meminfo", "/proc/pagetypeinfo", "smaps", "stat", "/tmp/sorane-bench.log"):
                self.assertIn(token, script)
            for forbidden in ("/media/sd", "/usr/data", "/dev/mtd", "rm -rf"):
                self.assertNotIn(forbidden, script)

    suite = unittest.defaultTestLoader.loadTestsFromTestCase(BenchSelfTest)
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    return 0 if result.wasSuccessful() else 1


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="Sorane Next benchmark library generator and telemetry helper.")
    p.add_argument("--self-test", action="store_true", help="Run embedded unit tests and exit.")
    sub = p.add_subparsers(dest="command")

    g = sub.add_parser("gen-library", help="Generate synthetic audio library tree (zero copyrighted audio).")
    g.add_argument("--out", required=True, help="Destination directory for generated library.")
    g.add_argument("--count", type=int, choices=ALLOWED_COUNTS, required=True, help="Track count.")
    g.add_argument("--with-covers", action="store_true", help="Generate synthetic PNG covers including large 2400x2400 stress PNG.")
    g.add_argument("--stub-mode", choices=("wav", "empty"), default="wav", help="Minimal silent WAV (default) or 0-byte empty stubs.")
    g.add_argument("--seed", type=int, default=42, help="Deterministic RNG seed (default: 42).")
    g.add_argument("--force", action="store_true", help="Allow writing into a non-empty directory.")

    t = sub.add_parser("parse-telemetry", help="Parse /proc snapshots and check Report C §6 provisional budgets.")
    t.add_argument("--meminfo", required=True, help="Path to captured /proc/meminfo.")
    t.add_argument("--pagetypeinfo", required=True, help="Path to captured /proc/pagetypeinfo.")
    t.add_argument("--smaps", help="Optional path to captured /proc/<pid>/smaps.")
    t.add_argument("--status", help="Optional path to captured /proc/<pid>/status (for VmRSS/VmHWM).")
    t.add_argument("--stat", help="Optional path to captured /proc/<pid>/stat (for majflt).")
    t.add_argument("--page-size", type=int, default=4096, help="Kernel page size in bytes (default: 4096).")
    t.add_argument("--mode", choices=("idle", "songs-open", "worst"), default="idle", help="Scenario budget profile.")
    t.add_argument("--json", action="store_true", help="Emit JSON output.")

    d = sub.add_parser("device-probe-script", help="Print a read-only POSIX sh probe script for the Disc.")
    d.add_argument("--interval", type=int, default=1, help="Sample interval in seconds (default: 1).")
    d.add_argument("--out", default="/tmp/sorane-bench.log", help="Log path on device (default: /tmp/sorane-bench.log).")
    d.add_argument("--procs", default="discui mpd discsys discd", help="Process names to sample.")
    return p


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)

    if args.self_test:
        return _run_self_test()

    if args.command == "gen-library":
        try:
            manifest = generate_library(
                out_dir=Path(args.out),
                count=args.count,
                with_covers=bool(args.with_covers),
                seed=args.seed,
                stub_mode=args.stub_mode,
                force=bool(args.force),
            )
        except Exception as exc:
            print(f"error: {exc}", file=sys.stderr)
            return 1
        print(json.dumps(manifest, ensure_ascii=False, indent=2))
        return 0

    if args.command == "parse-telemetry":
        try:
            res = evaluate_telemetry(
                meminfo_text=Path(args.meminfo).read_text(encoding="utf-8", errors="replace"),
                pagetypeinfo_text=Path(args.pagetypeinfo).read_text(encoding="utf-8", errors="replace"),
                smaps_text=Path(args.smaps).read_text(encoding="utf-8", errors="replace") if args.smaps else None,
                status_text=Path(args.status).read_text(encoding="utf-8", errors="replace") if args.status else None,
                stat_text=Path(args.stat).read_text(encoding="utf-8", errors="replace") if args.stat else None,
                mode=args.mode,
                page_size=args.page_size,
            )
        except Exception as exc:
            print(f"error: {exc}", file=sys.stderr)
            return 1
        if args.json:
            print(json.dumps(res, ensure_ascii=False, indent=2))
        else:
            print(format_telemetry_text(res), end="")
        return 0 if res["overall"] == "PASS" else 1

    if args.command == "device-probe-script":
        sys.stdout.write(
            render_device_probe_script(
                interval=args.interval,
                out_log=args.out,
                procs=args.procs,
            )
        )
        return 0

    parser.print_help()
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
