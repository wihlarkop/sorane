#!/usr/bin/env python3
"""Sorane Next legacy data migration tool (Python 3 stdlib only).

Converts a legacy diskOS / stock FiiO song.db, exported playlists (.m3u/.m3u8),
favorites lists, and optional EQ reference notes into Sorane Next formats:
  - UTF-8 .m3u8 playlists for the card's Playlists/ folder (paths relative to it, no BOM, LF)
  - `sorane.state` favorites (`fav\\t<uri>\\t<added_at>`, matching `src/sorane/store.c` percent-escaping)
  - Optional EQ reference notes copy

Dry-run is the default. Use `--apply` to write output files atomically.
"""

from __future__ import annotations

import argparse
import json
import os
import posixpath
import re
import sqlite3
import sys
import tempfile
import unittest
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any
from urllib.parse import unquote

# Known device mount prefixes mapped to the MPD music root.
DEFAULT_STRIP_PREFIXES = (
    "/tmp/sdcard/",  # diskOS
    "/media/sd/",
    "/mnt/sd/",
    "/mnt/ext_sd/",
    "/mnt/sdcard/",
    "/run/sdfile/",
)

WIN_DRIVE_RE = re.compile(r"^[A-Za-z]:/")
URL_SCHEME_RE = re.compile(r"^([A-Za-z][A-Za-z0-9+.-]*://)")
EXTINF_RE = re.compile(r"^#EXTINF:-?\d+(?:\.\d+)?,.*$")

FAV_HEADER = "sorane_state 1"
STATE_FILE = "sorane.state"
# SOR_STORE_MAX_FAV and SOR_STORE_MAX_URI in src/sorane/include/sorane/store.h
MAX_FAV = 4096
MAX_URI_BYTES = 1024
NAME_UNSAFE_RE = re.compile(r'[\x00-\x1f\\/:*?"<>|]')


@dataclass
class EntryOutcome:
    raw: str
    normalized: str | None
    status: str  # kept | verified | missing | case_mismatch | remote_skipped | traversal_rejected | unmapped
    detail: str = ""
    extinf: str | None = None


@dataclass
class PlaylistReport:
    source: str
    output: str
    encoding_used: str
    total_entries: int = 0
    kept_entries: int = 0
    verified_entries: int = 0
    missing_entries: int = 0
    case_mismatch_entries: int = 0
    remote_skipped: int = 0
    traversal_rejected: int = 0
    unmapped_entries: int = 0
    extinf_kept: int = 0
    extinf_dropped: int = 0
    issues: list[dict[str, str]] = field(default_factory=list)


@dataclass
class FavoritesReport:
    source: str
    output: str
    total_entries: int = 0
    kept_entries: int = 0
    deduplicated: int = 0
    verified_entries: int = 0
    missing_entries: int = 0
    case_mismatch_entries: int = 0
    remote_skipped: int = 0
    traversal_rejected: int = 0
    unmapped_entries: int = 0
    issues: list[dict[str, str]] = field(default_factory=list)


def escape_state_value(value: str) -> str:
    """Percent-escape a UTF-8 field to match `src/sorane/store.c` (`sw_put_escaped`).

    Escapes `%`, TAB (0x09), LF (0x0A), CR (0x0D), control bytes (< 0x20),
    and DEL (0x7F) as uppercase `%XX`. All other UTF-8 characters pass verbatim.
    """
    out: list[str] = []
    for ch in value:
        cp = ord(ch)
        if cp in (0x25, 0x09, 0x0A, 0x0D, 0x7F) or cp < 0x20:
            out.append(f"%{cp:02X}")
        else:
            out.append(ch)
    return "".join(out)


def unescape_state_value(value: str) -> str:
    """Inverse of `escape_state_value` matching `src/sorane/store.c` (`unescape_field`)."""
    out = bytearray()
    i = 0
    n = len(value)
    while i < n:
        ch = value[i]
        if ch == "%" and i + 2 < n:
            hex_pair = value[i + 1 : i + 3]
            try:
                b = int(hex_pair, 16)
            except ValueError:
                raise ValueError(f"Invalid percent-escape in sorane_state field: %{hex_pair}")
            if b == 0:
                raise ValueError("NUL byte percent-escape (%00) is invalid in sorane_state")
            out.append(b)
            i += 3
        elif ch == "%":
            raise ValueError(f"Truncated percent-escape in sorane_state field: {value[i:]}")
        else:
            out.extend(ch.encode("utf-8"))
            i += 1
    return out.decode("utf-8")


def atomic_write_text(dest: Path, content: str) -> None:
    """Atomically write UTF-8 LF text into `dest`."""
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp_path: str | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="wb",
            dir=str(dest.parent),
            prefix=f".{dest.name}.",
            suffix=".tmp",
            delete=False,
        ) as fh:
            tmp_path = fh.name
            fh.write(content.encode("utf-8"))
            fh.flush()
            os.fsync(fh.fileno())
        os.replace(tmp_path, dest)
        tmp_path = None
    finally:
        if tmp_path is not None:
            try:
                os.unlink(tmp_path)
            except OSError:
                pass


def read_text_with_bom(
    path: Path, encoding: str = "utf-8-sig", fallback_encoding: str | None = None
) -> tuple[str, str]:
    """Read file text, strip UTF-8 BOM if present, normalize CRLF/CR to LF."""
    raw = path.read_bytes()
    used = encoding
    try:
        text = raw.decode(encoding)
    except UnicodeDecodeError:
        if not fallback_encoding:
            raise
        used = fallback_encoding
        text = raw.decode(fallback_encoding)
    if text.startswith("\ufeff"):
        text = text.lstrip("\ufeff")
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    return text, used


def normalize_track_path(
    raw_entry: str, strip_prefixes: tuple[str, ...] = DEFAULT_STRIP_PREFIXES
) -> tuple[str | None, str, str]:
    """Normalize a legacy playlist/favorite entry to an MPD-relative POSIX URI.

    Returns (normalized_or_none, status, detail).
    status is one of: 'ok', 'remote_skipped', 'traversal_rejected', 'unmapped'.
    """
    s = raw_entry.strip()
    if s.startswith("\ufeff"):
        s = s.lstrip("\ufeff").strip()
    if not s:
        return None, "unmapped", "empty entry"

    # Handle file:// URLs before generic remote-scheme check.
    if s.lower().startswith("file://"):
        s = s[7:]
        # Handle file:///C:/... or file://localhost/...
        if s.lower().startswith("localhost/"):
            s = s[9:]
        s = unquote(s)
        # file:///D:/Music/... becomes /D:/Music/...
        if len(s) >= 3 and s[0] == "/" and s[2] == ":" and s[1].isalpha():
            s = s[1:]
    else:
        m = URL_SCHEME_RE.match(s)
        if m:
            return None, "remote_skipped", f"remote URL scheme ({m.group(1)})"

    # Normalize Windows backslashes and collapse duplicate slashes.
    s = s.replace("\\", "/")
    s = re.sub(r"/+", "/", s)

    # Strip Windows drive root prefix (e.g. X:/).
    if WIN_DRIVE_RE.match(s):
        s = s[3:]

    # Strip known device mount prefixes (case-insensitive check for prefix).
    s_lower = s.lower()
    for prefix in strip_prefixes:
        p = prefix.replace("\\", "/")
        if not p.endswith("/"):
            p += "/"
        if s_lower.startswith(p.lower()):
            s = s[len(p) :]
            s_lower = s.lower()
            break

    # Remove remaining leading slashes for POSIX normalization? Wait:
    # Keep unknown absolute paths flagged instead of silently chopping them!
    if s.startswith("/"):
        return None, "unmapped", f"unrecognized absolute path prefix: {s}"

    # Strip leading "./" segments.
    while s.startswith("./"):
        s = s[2:]

    if not s or s == ".":
        return None, "unmapped", "path resolves to music root"

    # Reject path traversal escaping the music root.
    norm = posixpath.normpath(s)
    if norm == ".." or norm.startswith("../"):
        return None, "traversal_rejected", f"path escapes music root: {raw_entry.strip()}"
    if norm == ".":
        return None, "unmapped", "path resolves to music root"

    return norm, "ok", ""


def verify_against_sd_root(rel_uri: str, sd_root: Path) -> tuple[str, str]:
    """Check whether `rel_uri` exists under `sd_root`.

    Returns (status, detail): 'verified', 'case_mismatch', or 'missing'.
    """
    parts = [p for p in rel_uri.split("/") if p]
    exact = sd_root.joinpath(*parts)
    if exact.exists():
        return "verified", ""

    # On-demand case-insensitive walk of only the components along this path.
    cur = sd_root
    matched_parts: list[str] = []
    for part in parts:
        candidate = cur / part
        if candidate.exists():
            matched_parts.append(part)
            cur = candidate
            continue
        try:
            entries = os.listdir(cur)
        except OSError:
            return "missing", f"directory unreadable: {cur}"
        part_cf = part.casefold()
        found = next((e for e in entries if e.casefold() == part_cf), None)
        if found is None:
            return "missing", f"not found under {sd_root}"
        matched_parts.append(found)
        cur = cur / found

    actual = "/".join(matched_parts)
    return "case_mismatch", f"found on disk as '{actual}'"


def resolve_relative(entry: str, base: str | None, sd_root: Path | None) -> str:
    """Join a relative playlist entry to the folder of its playlist.

    `base` is that folder below the card root, or None when unknown. An unknown
    folder is taken to be one level deep (Playlists/), so one `../` is accepted.
    """
    s = entry.replace("\\", "/")
    if s.startswith("/") or WIN_DRIVE_RE.match(s) or "://" in s or s.lower().startswith("file:"):
        return entry
    if base is None and not s.startswith("../"):
        return entry
    joined = posixpath.normpath(posixpath.join("Playlists" if base is None else base, s))
    if joined == ".." or joined.startswith("../"):
        return entry
    if base and not s.startswith("../") and sd_root is not None:
        if not sd_root.joinpath(*joined.split("/")).exists() and sd_root.joinpath(*s.split("/")).exists():
            return entry
    return joined


def parse_m3u_content(
    text: str,
    strip_prefixes: tuple[str, ...],
    sd_root: Path | None,
    base: str | None = None,
) -> tuple[list[EntryOutcome], int, int]:
    """Parse M3U/M3U8 text, returning outcomes plus (extinf_kept, extinf_dropped)."""
    outcomes: list[EntryOutcome] = []
    pending_extinf: str | None = None
    extinf_kept = 0
    extinf_dropped = 0

    for raw_line in text.split("\n"):
        line = raw_line.strip()
        if not line:
            continue
        if line.startswith("#"):
            if line.upper().startswith("#EXTINF:"):
                if pending_extinf is not None:
                    extinf_dropped += 1
                if EXTINF_RE.match(line):
                    pending_extinf = line
                else:
                    pending_extinf = None
                    extinf_dropped += 1
            # Other #EXT* or comments are skipped cleanly.
            continue

        norm, status, detail = normalize_track_path(resolve_relative(line, base, sd_root), strip_prefixes)
        extinf_for_entry: str | None = None
        if norm is not None and status == "ok":
            if sd_root is not None:
                v_status, v_detail = verify_against_sd_root(norm, sd_root)
                status = v_status
                detail = v_detail
            else:
                status = "kept"
            if pending_extinf is not None:
                extinf_for_entry = pending_extinf
                extinf_kept += 1
                pending_extinf = None
        else:
            if pending_extinf is not None:
                extinf_dropped += 1
                pending_extinf = None

        outcomes.append(
            EntryOutcome(
                raw=line,
                normalized=norm,
                status=status,
                detail=detail,
                extinf=extinf_for_entry,
            )
        )

    if pending_extinf is not None:
        extinf_dropped += 1

    return outcomes, extinf_kept, extinf_dropped


def render_m3u8(outcomes: list[EntryOutcome]) -> str:
    """Render UTF-8 LF .m3u8 content, paths relative to the card's Playlists/ folder."""
    lines = ["#EXTM3U"]
    for item in outcomes:
        if item.normalized is None:
            continue
        if item.status in ("kept", "verified", "missing", "case_mismatch"):
            if item.extinf:
                lines.append(item.extinf)
            lines.append("../" + item.normalized)
    return "\n".join(lines) + "\n"


def parse_favorites_file(path: Path, encoding: str, fallback_encoding: str | None) -> list[str]:
    """Parse favorites from plain text/.m3u/.m3u8, JSON, or `sorane_state` TSV."""
    text, _ = read_text_with_bom(path, encoding=encoding, fallback_encoding=fallback_encoding)
    stripped = text.strip()
    if not stripped:
        return []

    if path.suffix.lower() == ".json":
        data = json.loads(stripped)
        if isinstance(data, dict):
            for key in ("favorites", "favourites", "items", "tracks"):
                if key in data and isinstance(data[key], list):
                    data = data[key]
                    break
        if not isinstance(data, list):
            raise ValueError(f"Unsupported JSON favorites structure in {path}")
        out: list[str] = []
        for entry in data:
            if isinstance(entry, str):
                out.append(entry)
            elif isinstance(entry, dict):
                val = entry.get("uri") or entry.get("path") or entry.get("file")
                if isinstance(val, str):
                    out.append(val)
        return out

    lines = text.split("\n")
    out = []
    for idx, raw_line in enumerate(lines):
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        if idx == 0 and line == FAV_HEADER:
            continue
        if line.startswith("fav\t"):
            parts = line.split("\t")
            # Support both `fav\t<uri>\t<added_at>` (store.c) and legacy 2-col `fav\t<uri>`.
            out.append(unescape_state_value(parts[1]))
        else:
            out.append(line)
    return out


def render_favorites_state(uris: list[str], added_at: int = 0) -> str:
    """Render `sorane_state 1` favorites import file matching `src/sorane/store.c`."""
    lines = [FAV_HEADER]
    for uri in uris:
        lines.append(f"fav\t{escape_state_value(uri)}\t{added_at}")
    return "\n".join(lines) + "\n"


def read_song_db(path: Path, fallback_encoding: str | None) -> tuple[list[str], list[tuple[str, str]], list[str]]:
    """Read favorites and custom playlists from a diskOS / stock FiiO `song.db` (read-only).

    Returns (favorite paths, [(playlist name, m3u text)], CUE/ISO tracks left out).
    """
    con = sqlite3.connect(path.resolve().as_uri() + "?mode=ro", uri=True)
    con.text_factory = bytes
    skipped: list[str] = []

    def text(value: Any) -> str:
        if not isinstance(value, bytes):
            return "" if value is None else str(value)
        try:
            return value.decode("utf-8")
        except UnicodeDecodeError:
            return value.decode(fallback_encoding or "utf-8", errors="strict" if fallback_encoding else "replace")

    def columns(table: str) -> set[str]:
        return {text(r[1]).upper() for r in con.execute(f"PRAGMA table_info({table})")}

    def paths(table: str, where: str, args: tuple[Any, ...] = ()) -> list[str]:
        have = columns(table)
        if "PATH" not in have:
            return []
        flags = ["IS_CUE" if "IS_CUE" in have else "0", "IS_ISO" if "IS_ISO" in have else "0"]
        order = "ID" if "ID" in have else "rowid"
        sql = f"SELECT PATH, {flags[0]}, {flags[1]} FROM {table} WHERE {where} ORDER BY {order}"
        out = []
        for raw, is_cue, is_iso in con.execute(sql, args):
            value = text(raw)
            if not value:
                continue
            # A CUE/ISO track is a slice of one file; its path alone would add the whole image.
            if is_cue in (1, b"1") or is_iso in (1, b"1"):
                skipped.append(value)
            else:
                out.append(value)
        return out

    try:
        if not columns("MY_LOVE") and not columns("SONG") and not columns("PLAYLIST_INFO"):
            raise ValueError(f"{path} has no diskOS / FiiO song tables")
        favorites = paths("MY_LOVE", "1") if columns("MY_LOVE") else []
        if "IS_LOVE" in columns("SONG"):
            favorites += paths("SONG", "IS_LOVE = 1")

        names: dict[int, str] = {}
        if columns("PLAYLIST_INFO"):
            for pid, name in con.execute("SELECT ID, NAME FROM PLAYLIST_INFO ORDER BY ID"):
                names[int(pid)] = text(name)
        if columns("CUSTOM_PLAYLIST_INDEX"):
            for pid, name in con.execute("SELECT LIST_ID, LIST_NAME FROM CUSTOM_PLAYLIST_INDEX ORDER BY LIST_ID"):
                names.setdefault(int(pid), text(name))
        playlists = []
        for pid, name in sorted(names.items()):
            # Negative ids are diskOS's scratch queue, a leading 0x01 marks its hidden lists.
            if pid < 0 or name.startswith("\x01") or not columns("CUSTOM_PLAYLIST"):
                continue
            entries = paths("CUSTOM_PLAYLIST", "PLAYLIST_ID = ?", (pid,))
            if entries:
                playlists.append((name or f"Playlist {pid}", "".join(e + "\n" for e in entries)))
        return favorites, playlists, skipped
    finally:
        con.close()


def safe_stem(name: str) -> str:
    """A file name FAT/exFAT accepts."""
    return NAME_UNSAFE_RE.sub("_", name).strip().rstrip(". ").lstrip(".") or "playlist"


def discover_playlists(inputs: list[Path]) -> list[Path]:
    found: list[Path] = []
    for p in inputs:
        if p.is_dir():
            for child in sorted(p.rglob("*")):
                if child.is_file() and child.suffix.lower() in (".m3u", ".m3u8"):
                    found.append(child)
        elif p.is_file():
            found.append(p)
        else:
            raise FileNotFoundError(f"Playlist input not found: {p}")
    return found


def migrate(
    playlist_inputs: list[Path],
    out_dir: Path,
    favorites_path: Path | None,
    eq_notes_path: Path | None,
    sd_root: Path | None,
    strip_prefixes: tuple[str, ...],
    encoding: str,
    fallback_encoding: str | None,
    apply: bool,
    song_db: Path | None = None,
) -> dict[str, Any]:
    report: dict[str, Any] = {
        "mode": "apply" if apply else "dry-run",
        "out_dir": str(out_dir),
        "sd_root": str(sd_root) if sd_root else None,
        "strip_prefixes": list(strip_prefixes),
        "playlists": [],
        "favorites": None,
        "eq_notes": None,
        "totals": {
            "playlists": 0,
            "playlist_entries": 0,
            "playlist_kept": 0,
            "verified": 0,
            "missing": 0,
            "case_mismatch": 0,
            "remote_skipped": 0,
            "traversal_rejected": 0,
            "unmapped": 0,
            "favorites_kept": 0,
        },
        "files_written": [],
    }

    playlists = discover_playlists(playlist_inputs) if playlist_inputs else []
    pl_out_dir = out_dir / "playlists"
    used_names: set[str] = set()

    db_favs: list[str] = []
    sources: list[tuple[str, str, str, str, str | None]] = []  # (source, stem, text, encoding, base)
    for src in playlists:
        text, used_enc = read_text_with_bom(
            src, encoding=encoding, fallback_encoding=fallback_encoding
        )
        base = None
        if sd_root is not None and src.resolve().is_relative_to(sd_root.resolve()):
            base = src.resolve().parent.relative_to(sd_root.resolve()).as_posix()
            base = "" if base == "." else base
        sources.append((str(src), src.stem, text, used_enc, base))
    if song_db is not None:
        if not song_db.is_file():
            raise FileNotFoundError(f"song.db not found: {song_db}")
        db_favs, db_playlists, cue_skipped = read_song_db(song_db, fallback_encoding)
        report["cue_skipped"] = cue_skipped
        for name, text in db_playlists:
            sources.append((f"{song_db}: {name}", safe_stem(name), text, "sqlite", None))

    for source, stem, text, used_enc, base in sources:
        outcomes, extinf_kept, extinf_dropped = parse_m3u_content(
            text, strip_prefixes, sd_root, base
        )
        out_name = f"{stem}.m3u8"
        counter = 2
        while out_name.casefold() in used_names:
            out_name = f"{stem}_{counter}.m3u8"
            counter += 1
        used_names.add(out_name.casefold())
        dest = pl_out_dir / out_name

        pl_rep = PlaylistReport(
            source=source,
            output=str(dest),
            encoding_used=used_enc,
            total_entries=len(outcomes),
            extinf_kept=extinf_kept,
            extinf_dropped=extinf_dropped,
        )
        for item in outcomes:
            if item.status == "kept":
                pl_rep.kept_entries += 1
            elif item.status == "verified":
                pl_rep.kept_entries += 1
                pl_rep.verified_entries += 1
            elif item.status == "missing":
                pl_rep.kept_entries += 1
                pl_rep.missing_entries += 1
                pl_rep.issues.append(
                    {"status": "missing", "raw": item.raw, "normalized": item.normalized or "", "detail": item.detail}
                )
            elif item.status == "case_mismatch":
                pl_rep.kept_entries += 1
                pl_rep.case_mismatch_entries += 1
                pl_rep.issues.append(
                    {"status": "case_mismatch", "raw": item.raw, "normalized": item.normalized or "", "detail": item.detail}
                )
            elif item.status == "remote_skipped":
                pl_rep.remote_skipped += 1
                pl_rep.issues.append(
                    {"status": "remote_skipped", "raw": item.raw, "normalized": "", "detail": item.detail}
                )
            elif item.status == "traversal_rejected":
                pl_rep.traversal_rejected += 1
                pl_rep.issues.append(
                    {"status": "traversal_rejected", "raw": item.raw, "normalized": "", "detail": item.detail}
                )
            else:
                pl_rep.unmapped_entries += 1
                pl_rep.issues.append(
                    {"status": "unmapped", "raw": item.raw, "normalized": "", "detail": item.detail}
                )

        if apply:
            atomic_write_text(dest, render_m3u8(outcomes))
            report["files_written"].append(str(dest))

        report["playlists"].append(pl_rep.__dict__)
        t = report["totals"]
        t["playlists"] += 1
        t["playlist_entries"] += pl_rep.total_entries
        t["playlist_kept"] += pl_rep.kept_entries
        t["verified"] += pl_rep.verified_entries
        t["missing"] += pl_rep.missing_entries
        t["case_mismatch"] += pl_rep.case_mismatch_entries
        t["remote_skipped"] += pl_rep.remote_skipped
        t["traversal_rejected"] += pl_rep.traversal_rejected
        t["unmapped"] += pl_rep.unmapped_entries

    if favorites_path is not None or db_favs:
        raw_favs = list(db_favs)
        if favorites_path is not None:
            if not favorites_path.is_file():
                raise FileNotFoundError(f"Favorites input not found: {favorites_path}")
            raw_favs += parse_favorites_file(favorites_path, encoding, fallback_encoding)
        dest = out_dir / STATE_FILE
        fav_rep = FavoritesReport(
            source=" + ".join(str(p) for p in (song_db if db_favs else None, favorites_path) if p),
            output=str(dest),
            total_entries=len(raw_favs),
        )
        seen: set[str] = set()
        kept_uris: list[str] = []
        for raw in raw_favs:
            norm, status, detail = normalize_track_path(raw, strip_prefixes)
            if norm is None or status != "ok":
                if status == "remote_skipped":
                    fav_rep.remote_skipped += 1
                elif status == "traversal_rejected":
                    fav_rep.traversal_rejected += 1
                else:
                    fav_rep.unmapped_entries += 1
                fav_rep.issues.append(
                    {"status": status, "raw": raw, "normalized": "", "detail": detail}
                )
                continue
            if norm in seen:
                fav_rep.deduplicated += 1
                continue
            seen.add(norm)
            if len(norm.encode("utf-8")) >= MAX_URI_BYTES or len(kept_uris) >= MAX_FAV:
                fav_rep.unmapped_entries += 1
                fav_rep.issues.append(
                    {"status": "over_limit", "raw": raw, "normalized": norm,
                     "detail": f"the store holds {MAX_FAV} favorites with paths under {MAX_URI_BYTES} bytes"}
                )
                continue
            if sd_root is not None:
                v_status, v_detail = verify_against_sd_root(norm, sd_root)
                if v_status == "verified":
                    fav_rep.verified_entries += 1
                elif v_status == "case_mismatch":
                    fav_rep.case_mismatch_entries += 1
                    fav_rep.issues.append(
                        {"status": "case_mismatch", "raw": raw, "normalized": norm, "detail": v_detail}
                    )
                else:
                    fav_rep.missing_entries += 1
                    fav_rep.issues.append(
                        {"status": "missing", "raw": raw, "normalized": norm, "detail": v_detail}
                    )
            kept_uris.append(norm)

        fav_rep.kept_entries = len(kept_uris)
        if apply:
            atomic_write_text(dest, render_favorites_state(kept_uris))
            report["files_written"].append(str(dest))

        report["favorites"] = fav_rep.__dict__
        t = report["totals"]
        t["favorites_kept"] = fav_rep.kept_entries
        t["verified"] += fav_rep.verified_entries
        t["missing"] += fav_rep.missing_entries
        t["case_mismatch"] += fav_rep.case_mismatch_entries
        t["remote_skipped"] += fav_rep.remote_skipped
        t["traversal_rejected"] += fav_rep.traversal_rejected
        t["unmapped"] += fav_rep.unmapped_entries

    if eq_notes_path is not None:
        if not eq_notes_path.is_file():
            raise FileNotFoundError(f"EQ notes input not found: {eq_notes_path}")
        eq_text, eq_enc = read_text_with_bom(
            eq_notes_path, encoding=encoding, fallback_encoding=fallback_encoding
        )
        dest = out_dir / "eq-notes.txt"
        header = (
            "# Sorane Next EQ Reference Notes\n"
            "# Note: legacy stock 10-band USER EQ slots are not auto-converted\n"
            "# into discfw 20-band PEQ / AutoEQ presets.\n"
            f"# Source: {eq_notes_path.name} (decoded as {eq_enc})\n\n"
        )
        if apply:
            atomic_write_text(dest, header + eq_text.rstrip("\n") + "\n")
            report["files_written"].append(str(dest))
        report["eq_notes"] = {
            "source": str(eq_notes_path),
            "output": str(dest),
            "encoding_used": eq_enc,
            "lines": len(eq_text.split("\n")),
        }

    return report


def format_text_report(report: dict[str, Any]) -> str:
    lines: list[str] = []
    mode_label = "APPLY (files written)" if report["mode"] == "apply" else "DRY-RUN (no files written)"
    lines.append(f"Sorane Next migration report [{mode_label}]")
    lines.append(f"Output dir: {report['out_dir']}")
    if report["sd_root"]:
        lines.append(f"SD root check: {report['sd_root']}")
    lines.append("")

    for pl in report["playlists"]:
        lines.append(
            f"Playlist: {pl['source']} -> {pl['output']} "
            f"(enc={pl['encoding_used']}, kept={pl['kept_entries']}/{pl['total_entries']}, "
            f"extinf_kept={pl['extinf_kept']}, extinf_dropped={pl['extinf_dropped']})"
        )
        if pl["issues"]:
            for iss in pl["issues"]:
                lines.append(f"  [{iss['status']}] {iss['raw']} {iss['detail']}".rstrip())

    fav = report["favorites"]
    if fav:
        lines.append(
            f"Favorites: {fav['source']} -> {fav['output']} "
            f"(kept={fav['kept_entries']}/{fav['total_entries']}, dedup={fav['deduplicated']})"
        )
        for iss in fav["issues"]:
            lines.append(f"  [{iss['status']}] {iss['raw']} {iss['detail']}".rstrip())

    for raw in report.get("cue_skipped", []):
        lines.append(f"  [cue_skipped] {raw} (CUE/ISO track: add it again on the player)")

    eq = report["eq_notes"]
    if eq:
        lines.append(
            f"EQ notes: {eq['source']} -> {eq['output']} "
            f"(enc={eq['encoding_used']}, lines={eq['lines']})"
        )

    t = report["totals"]
    lines.append("")
    lines.append(
        "Totals: "
        f"playlists={t['playlists']}, kept={t['playlist_kept']}/{t['playlist_entries']}, "
        f"favorites={t['favorites_kept']}, verified={t['verified']}, missing={t['missing']}, "
        f"case_mismatch={t['case_mismatch']}, remote_skipped={t['remote_skipped']}, "
        f"traversal_rejected={t['traversal_rejected']}, unmapped={t['unmapped']}"
    )
    if report["files_written"]:
        lines.append(f"Files written: {len(report['files_written'])}")
    return "\n".join(lines) + "\n"


def _run_self_test() -> int:
    class MigrateSelfTest(unittest.TestCase):
        def test_normalize_prefixes_and_edge_cases(self) -> None:
            cases = [
                ("/media/sd/Artist/Album/01.flac", ("Artist/Album/01.flac", "ok")),
                ("/mnt/sd/Rock/Song.mp3", ("Rock/Song.mp3", "ok")),
                ("/mnt/ext_sd/Jazz\\Track.wav", ("Jazz/Track.wav", "ok")),
                ("D:\\Music\\久石譲\\01 - Summer.flac", ("Music/久石譲/01 - Summer.flac", "ok")),
                ("file:///media/sd/Pop/My%20Song.flac", ("Pop/My Song.flac", "ok")),
                ("/media/sd/A//B/./C.flac", ("A/B/C.flac", "ok")),
                ("http://example.com/stream.mp3", (None, "remote_skipped")),
                ("/media/sd/../../etc/passwd", (None, "traversal_rejected")),
                ("/other/mount/song.flac", (None, "unmapped")),
            ]
            for raw, (exp_norm, exp_status) in cases:
                norm, status, _ = normalize_track_path(raw)
                self.assertEqual((norm, status), (exp_norm, exp_status), f"raw={raw}")

        def test_state_escape_roundtrip(self) -> None:
            samples = [
                "Artist/Track.flac",
                "Tab\tHere%Pct\r\nEnd",
                "宇多田ヒカル/First Love/01.flac",
            ]
            for s in samples:
                esc = escape_state_value(s)
                self.assertNotIn("\t", esc)
                self.assertNotIn("\n", esc)
                self.assertNotIn("\r", esc)
                self.assertEqual(unescape_state_value(esc), s)
            self.assertEqual(escape_state_value("A\tB%C\x7f"), "A%09B%25C%7F")

        def test_full_dry_run_and_apply(self) -> None:
            with tempfile.TemporaryDirectory() as td:
                root = Path(td)
                sd = root / "sd"
                (sd / "Rock").mkdir(parents=True)
                (sd / "Rock" / "01.flac").write_bytes(b"stub")
                (sd / "Music" / "久石譲").mkdir(parents=True)
                (sd / "Music" / "久石譲" / "01.flac").write_bytes(b"stub")

                pl = root / "Legacy.m3u"
                pl_content = (
                    "\ufeff#EXTM3U\r\n"
                    "#EXTENC:UTF-8\r\n"
                    "#EXTINF:180,Track One\r\n"
                    "/mnt/ext_sd/Rock/01.flac\r\n"
                    "#EXTINF:240,Summer\r\n"
                    "E:\\Music\\久石譲\\01.flac\r\n"
                    "#EXTINF:120,Case Test\r\n"
                    "/media/sd/rock/01.flac\r\n"
                    "#EXTINF:99,Missing Track\r\n"
                    "/mnt/sd/Missing/nope.mp3\r\n"
                    "#EXTINF:60,Radio\r\n"
                    "http://radio.example/live\r\n"
                    "/media/sd/../../secret\r\n"
                )
                pl.write_bytes(pl_content.encode("utf-8"))

                fav = root / "favorites.txt"
                fav.write_bytes(
                    (
                        "\ufeff# Legacy favorites\r\n"
                        "/media/sd/Rock/01.flac\r\n"
                        "/mnt/ext_sd/Rock/01.flac\r\n"
                        "D:\\Music\\Tab\tName\\track.flac\r\n"
                    ).encode("utf-8")
                )

                eq = root / "eq.txt"
                eq.write_text("USER1: +2 0 -1 +1 +3\n", encoding="utf-8")

                out = root / "out"

                # Dry-run must not create any output files.
                dry = migrate(
                    playlist_inputs=[pl],
                    out_dir=out,
                    favorites_path=fav,
                    eq_notes_path=eq,
                    sd_root=sd,
                    strip_prefixes=DEFAULT_STRIP_PREFIXES,
                    encoding="utf-8-sig",
                    fallback_encoding=None,
                    apply=False,
                )
                self.assertFalse(out.exists())
                # Playlist: 2 exact + 1 case-variant ("rock/01.flac") + 1 missing + 1 remote + 1 traversal.
                # Favorites: 1 exact + 1 dedup + 1 missing ("Tab\tName").
                self.assertEqual(dry["totals"]["verified"] + dry["totals"]["case_mismatch"], 4)
                self.assertEqual(dry["totals"]["missing"], 2)
                self.assertEqual(dry["totals"]["remote_skipped"], 1)
                self.assertEqual(dry["totals"]["traversal_rejected"], 1)
                self.assertEqual(dry["totals"]["favorites_kept"], 2)
                pl_rep = dry["playlists"][0]
                self.assertEqual(pl_rep["kept_entries"], 4)
                self.assertEqual(pl_rep["extinf_kept"], 4)
                self.assertEqual(pl_rep["extinf_dropped"], 1)

                # Apply writes atomic UTF-8 LF files without BOM.
                applied = migrate(
                    playlist_inputs=[pl],
                    out_dir=out,
                    favorites_path=fav,
                    eq_notes_path=eq,
                    sd_root=sd,
                    strip_prefixes=DEFAULT_STRIP_PREFIXES,
                    encoding="utf-8-sig",
                    fallback_encoding=None,
                    apply=True,
                )
                self.assertEqual(len(applied["files_written"]), 3)

                out_pl = (out / "playlists" / "Legacy.m3u8").read_bytes()
                self.assertFalse(out_pl.startswith(b"\xef\xbb\xbf"))
                self.assertNotIn(b"\r", out_pl)
                out_pl_text = out_pl.decode("utf-8")
                self.assertIn("#EXTM3U\n", out_pl_text)
                self.assertIn("#EXTINF:180,Track One\n../Rock/01.flac\n", out_pl_text)
                self.assertIn("#EXTINF:240,Summer\n../Music/久石譲/01.flac\n", out_pl_text)
                self.assertNotIn("http://radio.example/live", out_pl_text)
                self.assertNotIn("secret", out_pl_text)

                out_fav = (out / STATE_FILE).read_text(encoding="utf-8")
                fav_lines = out_fav.strip().split("\n")
                self.assertEqual(fav_lines[0], "sorane_state 1")
                self.assertEqual(fav_lines[1], "fav\tRock/01.flac\t0")
                self.assertEqual(fav_lines[2], "fav\tMusic/Tab%09Name/track.flac\t0")

                out_eq = (out / "eq-notes.txt").read_text(encoding="utf-8")
                self.assertIn("USER1: +2 0 -1 +1 +3", out_eq)

    suite = unittest.defaultTestLoader.loadTestsFromTestCase(MigrateSelfTest)
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    return 0 if result.wasSuccessful() else 1


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        description="Migrate legacy diskOS / stock FiiO playlists, favorites, and EQ notes to Sorane Next format (dry-run by default)."
    )
    p.add_argument(
        "--playlists",
        nargs="*",
        default=[],
        help="Input .m3u/.m3u8 files or directories containing them.",
    )
    p.add_argument("--song-db", help="diskOS / stock FiiO song.db copied from /usr/data/fiio/db/ (favorites and playlists).")
    p.add_argument("--favorites", help="Legacy favorites list (.txt, .m3u/.m3u8, .json, or sorane_state TSV).")
    p.add_argument("--eq-notes", help="Optional legacy EQ notes file to copy with reference header.")
    p.add_argument("--out", default="./sorane-migrated", help="Output directory (used when --apply is set).")
    p.add_argument("--sd-root", help="Optional path to mounted SD card root to verify track existence.")
    p.add_argument(
        "--strip-prefix",
        action="append",
        default=[],
        help="Additional mount prefix to strip (repeatable).",
    )
    p.add_argument("--encoding", default="utf-8-sig", help="Input text encoding (default: utf-8-sig).")
    p.add_argument(
        "--fallback-encoding",
        default=None,
        help="Optional fallback encoding if primary decoding fails (e.g. gb18030, shift_jis, cp1252).",
    )
    mode = p.add_mutually_exclusive_group()
    mode.add_argument("--dry-run", action="store_true", help="Analyze and report without writing files (default).")
    mode.add_argument("--apply", action="store_true", help="Write migrated output files atomically.")
    p.add_argument("--format", choices=("text", "json"), default="text", help="Summary output format.")
    p.add_argument("--report", help="Optional path to write full JSON report.")
    p.add_argument("--self-test", action="store_true", help="Run embedded unit tests and exit.")
    return p


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)

    if args.self_test:
        return _run_self_test()

    if not (args.playlists or args.favorites or args.eq_notes or args.song_db):
        parser.error("Provide at least one of --song-db, --playlists, --favorites, or --eq-notes (or use --self-test).")

    strip_prefixes = tuple(args.strip_prefix) + DEFAULT_STRIP_PREFIXES
    try:
        report = migrate(
            playlist_inputs=[Path(x) for x in args.playlists],
            out_dir=Path(args.out),
            favorites_path=Path(args.favorites) if args.favorites else None,
            eq_notes_path=Path(args.eq_notes) if args.eq_notes else None,
            sd_root=Path(args.sd_root) if args.sd_root else None,
            strip_prefixes=strip_prefixes,
            encoding=args.encoding,
            fallback_encoding=args.fallback_encoding,
            apply=bool(args.apply),
            song_db=Path(args.song_db) if args.song_db else None,
        )
    except Exception as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    if args.report:
        atomic_write_text(Path(args.report), json.dumps(report, ensure_ascii=False, indent=2) + "\n")

    if args.format == "json":
        print(json.dumps(report, ensure_ascii=False, indent=2))
    else:
        print(format_text_report(report), end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
