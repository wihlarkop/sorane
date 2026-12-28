#!/usr/bin/env python3
"""Sorane Next repository safety & integrity verifier.

Runs offline, stdlib-only checks (PyYAML used automatically when installed for
strict workflow parsing) identically on Windows and Linux.

Exit codes:
  0  All critical checks passed (warnings may be present).
  1  One or more critical checks failed (or --self-test failed).
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any

try:
    import yaml  # type: ignore
except ImportError:  # pragma: no cover - optional dependency
    yaml = None

PASS = "PASS"
WARN = "WARN"
FAIL = "FAIL"

# Matches PEM private key headers without embedding a literal header in this file.
_PEM_BEGIN = "-----" + "BEGIN"
_PEM_END = "-----"
PRIVATE_KEY_RE = re.compile(
    re.escape(_PEM_BEGIN)
    + r"\s+(?:[A-Z0-9_-]+\s+)*PRIVATE\s+KEY"
    + re.escape(_PEM_END)
)

# Matches C/C++ #include of lvgl.h (with or without subdirectory prefix).
LVGL_INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"](?:[^>"]*/)?lvgl\.h[>"]', re.MULTILINE)

# Matches markdown inline links: [text](target) (excluding images ![...](...)).
MD_LINK_RE = re.compile(r"(?<!!)\[[^\]]*\]\(([^)]+)\)")

# Matches C comments and string literals for comment-safe scanning.
C_TOKEN_RE = re.compile(
    r"//[^\n]*|/\*[\s\S]*?\*/|\"(?:\\.|[^\"\\])*\"|'(?:\\.|[^'\\])*'"
)

# Matches `hello ui` inside a string literal (allowing optional whitespace/newline escapes).
HELLO_UI_RE = re.compile(r"\bhello\s+ui(?:\b|\\n|\\r|$)", re.IGNORECASE)

# Matches explicit non-protocol safety messages in soranectl/main.c.
SAFETY_MSG_ALLOW_RE = re.compile(
    r"refusing to send|never 'hello ui'", re.IGNORECASE
)

# Files/paths that may legitimately contain binary data or are non-text.
SKIP_SUFFIXES = {
    ".png",
    ".jpg",
    ".jpeg",
    ".gif",
    ".webp",
    ".ico",
    ".icns",
    ".ttf",
    ".otf",
    ".woff",
    ".woff2",
    ".bin",
    ".elf",
    ".so",
    ".a",
    ".o",
    ".pyc",
    ".zip",
    ".gz",
    ".xz",
    ".bz2",
    ".zst",
    ".squashfs",
    ".sqfs",
    ".pdf",
    ".flac",
    ".mp3",
    ".wav",
    ".ogg",
    ".opus",
    ".m4a",
}

MAX_SCAN_BYTES = 2 * 1024 * 1024

# Exact doc/test paths allowed to mention the PEM marker phrase as documentation/regex.
# Real PEM key blocks (multi-line base64 bodies) are still checked elsewhere; this
# only filters known synthetic test fixtures if explicitly allowlisted.
PRIVATE_KEY_ALLOWLIST: dict[str, set[str]] = {
    "tools/sorane-verify-repo.py": set(),  # does not contain literal header anyway
}


def make_result(
    check_id: int,
    name: str,
    status: str,
    summary: str,
    details: list[str] | None = None,
) -> dict[str, Any]:
    return {
        "id": check_id,
        "name": name,
        "status": status,
        "summary": summary,
        "details": details or [],
    }


def read_text(path: Path) -> str:
    return path.read_text(encoding="utf-8", errors="replace")


def strip_c_comments(source: str) -> str:
    """Replace C block and line comments with spaces, preserving newlines."""

    def _repl(match: re.Match[str]) -> str:
        tok = match.group(0)
        if tok.startswith("//") or tok.startswith("/*"):
            return "".join("\n" if ch == "\n" else " " for ch in tok)
        return tok

    return C_TOKEN_RE.sub(_repl, source)


def iter_repo_files(root: Path) -> list[Path]:
    """Return tracked files via git ls-files, falling back to a safe walk."""
    try:
        proc = subprocess.run(
            ["git", "-C", str(root), "ls-files", "-z"],
            capture_output=True,
            check=False,
        )
        if proc.returncode == 0 and proc.stdout:
            out: list[Path] = []
            for raw in proc.stdout.split(b"\0"):
                if not raw:
                    continue
                rel = raw.decode("utf-8", errors="surrogateescape")
                p = root / rel
                if p.is_file():
                    out.append(p)
            return out
    except OSError:
        pass

    files: list[Path] = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [
            d for d in dirnames if d not in {".git", "__pycache__", "node_modules", "target"}
        ]
        for fname in filenames:
            p = Path(dirpath) / fname
            if p.is_file():
                files.append(p)
    return sorted(files)


def check_no_lvgl_in_sorane(root: Path) -> dict[str, Any]:
    sorane_dir = root / "src" / "sorane"
    if not sorane_dir.is_dir():
        return make_result(1, "no_lvgl_in_sorane", FAIL, "src/sorane directory missing")

    hits: list[str] = []
    scanned = 0
    for path in sorted(sorane_dir.rglob("*")):
        if not path.is_file() or path.suffix.lower() not in {".c", ".h", ".cc", ".cpp", ".hpp"}:
            continue
        scanned += 1
        stripped = strip_c_comments(read_text(path))
        for m in LVGL_INCLUDE_RE.finditer(stripped):
            line_no = stripped.count("\n", 0, m.start()) + 1
            rel = path.relative_to(root).as_posix()
            hits.append(f"{rel}:{line_no}: {m.group(0).strip()}")

    if hits:
        return make_result(
            1,
            "no_lvgl_in_sorane",
            FAIL,
            f"Found {len(hits)} lvgl.h include(s) in src/sorane/",
            hits,
        )
    return make_result(
        1,
        "no_lvgl_in_sorane",
        PASS,
        f"Zero lvgl.h includes across {scanned} C/H files in src/sorane/",
    )


def check_ota_disabled(root: Path) -> dict[str, Any]:
    defconfig = root / "configs" / "disc_defconfig"
    if not defconfig.is_file():
        return make_result(2, "ota_disabled", FAIL, "configs/disc_defconfig missing")

    enabled: list[str] = []
    explicit_off = False
    for idx, raw in enumerate(read_text(defconfig).splitlines(), start=1):
        line = raw.strip()
        if re.match(r"^#\s*BR2_PACKAGE_DISCFW_OTA\s+is\s+not\s+set$", line):
            explicit_off = True
        if line.startswith("#") or not line:
            continue
        if re.match(r"^BR2_PACKAGE_DISCFW_OTA\s*=\s*y\b", line):
            enabled.append(f"configs/disc_defconfig:{idx}: {line}")

    if enabled:
        return make_result(
            2,
            "ota_disabled",
            FAIL,
            "BR2_PACKAGE_DISCFW_OTA is enabled in configs/disc_defconfig",
            enabled,
        )
    note = "explicitly '# ... is not set'" if explicit_off else "not enabled (=y absent)"
    return make_result(2, "ota_disabled", PASS, f"BR2_PACKAGE_DISCFW_OTA disabled ({note})")


def check_repo_rebrand(root: Path) -> dict[str, Any]:
    expected = "wihlarkop/sorane"
    issues: list[str] = []

    defconfig = root / "configs" / "disc_defconfig"
    if not defconfig.is_file():
        issues.append("configs/disc_defconfig missing")
    else:
        found = None
        for raw in read_text(defconfig).splitlines():
            line = raw.strip()
            if line.startswith("#"):
                continue
            m = re.match(r'^BR2_DISCFW_REPO\s*=\s*"([^"]*)"$', line)
            if m:
                found = m.group(1)
                break
        if found != expected:
            issues.append(
                f'configs/disc_defconfig: expected BR2_DISCFW_REPO="{expected}", found {found!r}'
            )

    config_in = root / "Config.in"
    if not config_in.is_file():
        issues.append("Config.in missing")
    else:
        in_block = False
        found_default = None
        for raw in read_text(config_in).splitlines():
            stripped = raw.strip()
            if re.match(r"^config\s+BR2_DISCFW_REPO\b", stripped):
                in_block = True
                continue
            if in_block:
                if re.match(r"^(config|menu|endmenu|source|if|endif|choice|endchoice)\b", stripped):
                    in_block = False
                    continue
                m = re.match(r'^default\s+"([^"]*)"$', stripped)
                if m:
                    found_default = m.group(1)
                    break
        if found_default != expected:
            issues.append(
                f'Config.in: expected BR2_DISCFW_REPO default "{expected}", found {found_default!r}'
            )

    if issues:
        return make_result(3, "repo_rebrand", FAIL, "BR2_DISCFW_REPO mismatch", issues)
    return make_result(
        3,
        "repo_rebrand",
        PASS,
        f'BR2_DISCFW_REPO="{expected}" in configs/disc_defconfig and Config.in',
    )


def check_net_mpd_default(root: Path) -> dict[str, Any]:
    schema = root / "src" / "common" / "settings_schema.c"
    if not schema.is_file():
        return make_result(4, "net_mpd_default_off", FAIL, "src/common/settings_schema.c missing")

    text = strip_c_comments(read_text(schema))
    m = re.search(r'\bB\s*\(\s*"net\.mpd"\s*,\s*"([^"]*)"', text)
    if not m:
        return make_result(
            4,
            "net_mpd_default_off",
            FAIL,
            'Could not find B("net.mpd", ...) definition in src/common/settings_schema.c',
        )
    val = m.group(1)
    if val != "0":
        line_no = text.count("\n", 0, m.start()) + 1
        return make_result(
            4,
            "net_mpd_default_off",
            FAIL,
            f'net.mpd default is "{val}", expected "0"',
            [f"src/common/settings_schema.c:{line_no}: {m.group(0)}"],
        )
    return make_result(
        4,
        "net_mpd_default_off",
        PASS,
        'net.mpd defaults to "0" in src/common/settings_schema.c',
    )


def check_ssh_import_optin(root: Path) -> dict[str, Any]:
    script = root / "board" / "disc" / "rootfs-overlay" / "usr" / "libexec" / "discfw" / "ssh-import"
    if not script.is_file():
        return make_result(
            5,
            "ssh_import_optin",
            FAIL,
            "board/disc/rootfs-overlay/usr/libexec/discfw/ssh-import missing",
        )

    lines = [
        ln.strip()
        for ln in read_text(script).splitlines()
        if ln.strip() and not ln.strip().startswith("#")
    ]
    code = "\n".join(lines)
    has_marker = "allow-sd-import" in code
    # Verify there is a file-existence gate checking either allow-sd-import directly or its variable.
    var_m = re.search(r'^([A-Za-z_][A-Za-z0-9_]*)=.*allow-sd-import', code, re.MULTILINE)
    gate_target = re.escape(var_m.group(1)) if var_m else "allow-sd-import"
    has_gate = bool(
        re.search(rf'\[\s*!\s*-[fe]\s+"?\${{?{gate_target}\b', code)
        or re.search(r'\[\s*!\s*-[fe]\s+.*allow-sd-import', code)
        or re.search(r'test\s+!\s*-[fe]\s+.*allow-sd-import', code)
    )
    has_exit_zero = bool(re.search(r"\bexit\s+0\b", code))

    if not (has_marker and has_gate and has_exit_zero):
        details = [
            f"has_marker={has_marker}",
            f"has_gate={has_gate}",
            f"has_exit_zero={has_exit_zero}",
        ]
        return make_result(
            5,
            "ssh_import_optin",
            FAIL,
            "ssh-import is missing mandatory allow-sd-import opt-in gate",
            details,
        )
    return make_result(
        5,
        "ssh_import_optin",
        PASS,
        "ssh-import gates SD key import behind allow-sd-import marker",
    )


def check_no_private_keys(root: Path) -> dict[str, Any]:
    files = iter_repo_files(root)
    hits: list[str] = []
    scanned = 0
    for path in files:
        if path.suffix.lower() in SKIP_SUFFIXES:
            continue
        try:
            if path.stat().st_size > MAX_SCAN_BYTES:
                continue
            raw = path.read_bytes()
        except OSError:
            continue
        if b"\x00" in raw[:4096]:
            continue
        scanned += 1
        text = raw.decode("utf-8", errors="replace")
        rel = path.relative_to(root).as_posix()
        allowed_lines = PRIVATE_KEY_ALLOWLIST.get(rel, set())
        for m in PRIVATE_KEY_RE.finditer(text):
            line_no = text.count("\n", 0, m.start()) + 1
            line_text = text.splitlines()[line_no - 1].strip()
            if line_text in allowed_lines:
                continue
            hits.append(f"{rel}:{line_no}: {line_text[:120]}")

    if hits:
        return make_result(
            6,
            "no_private_keys",
            FAIL,
            f"Found {len(hits)} private key marker(s) in repository files",
            hits,
        )
    return make_result(
        6,
        "no_private_keys",
        PASS,
        f"Zero committed private keys across {scanned} scanned text files",
    )


def check_dac_filter_fix(root: Path) -> dict[str, Any]:
    dac_file = root / "src" / "discd" / "dac_ioctl.c"
    if not dac_file.is_file():
        return make_result(7, "dac_filter_fix_1efa0e9", FAIL, "src/discd/dac_ioctl.c missing")

    text = strip_c_comments(read_text(dac_file))
    expected_map = {
        "CS43131_FILTER_FAST_LL": "0x00",
        "CS43131_FILTER_SLOW_LL": "0x80",
        "CS43131_FILTER_SLOW_PC": "0xc0",
        "CS43131_FILTER_FAST_PC": "0x40",
        "CS43131_FILTER_NOS": "0x20",
        "CS43131_FILTER_WIDEBAND_FF": "0x02",
    }
    required_vals = ["0x80", "0xc0", "0x40", "0x20", "0x02"]
    table_m = re.search(r"pcm_filt_opt\s*\[\s*\]\s*=\s*\{([^}]*)\}", text)
    if not table_m:
        return make_result(
            7,
            "dac_filter_fix_1efa0e9",
            FAIL,
            "pcm_filt_opt lookup table not found in src/discd/dac_ioctl.c",
        )
    body = table_m.group(1)
    missing: list[str] = []
    for sym, hex_val in expected_map.items():
        pat = rf"\[\s*{re.escape(sym)}\s*\]\s*=\s*{re.escape(hex_val)}\b"
        if not re.search(pat, body, re.IGNORECASE):
            missing.append(f"missing [{sym}] = {hex_val}")
    for hv in required_vals:
        if hv.lower() not in body.lower():
            entry = f"missing literal {hv}"
            if entry not in missing:
                missing.append(entry)

    if missing:
        return make_result(
            7,
            "dac_filter_fix_1efa0e9",
            FAIL,
            "DAC filter lookup table missing expected 1efa0e9 entries",
            missing,
        )
    return make_result(
        7,
        "dac_filter_fix_1efa0e9",
        PASS,
        "pcm_filt_opt contains all 6 filter mappings (0x00, 0x80, 0xc0, 0x40, 0x20, 0x02)",
    )


def _extract_c_func_body(text: str, func_name: str) -> tuple[int, int] | None:
    m = re.search(rf"\b{re.escape(func_name)}\s*\([^)]*\)\s*\{{", text)
    if not m:
        return None
    start = m.end() - 1
    depth = 0
    for idx in range(start, len(text)):
        ch = text[idx]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return (m.start(), idx + 1)
    return None


def check_soranectl_no_hello_ui(root: Path) -> dict[str, Any]:
    main_c = root / "src" / "soranectl" / "main.c"
    if not main_c.is_file():
        return make_result(8, "soranectl_no_hello_ui", FAIL, "src/soranectl/main.c missing")

    stripped = strip_c_comments(read_text(main_c))
    guard_span = _extract_c_func_body(stripped, "is_forbidden_hello_ui")

    hits: list[str] = []
    for m in re.finditer(r'"((?:\\.|[^"\\])*)"', stripped):
        pos = m.start()
        if guard_span and guard_span[0] <= pos < guard_span[1]:
            continue
        literal = m.group(1)
        if not HELLO_UI_RE.search(literal):
            continue
        line_no = stripped.count("\n", 0, pos) + 1
        line = stripped.splitlines()[line_no - 1].strip()
        # Allow explicit safety warning / usage strings (never socket send calls).
        if SAFETY_MSG_ALLOW_RE.search(literal) and not re.search(
            r"\b(send_all|send|write|dprintf|sendto)\s*\(", line
        ):
            continue
        hits.append(f"src/soranectl/main.c:{line_no}: {line[:140]}")

    has_guard = guard_span is not None
    if hits:
        return make_result(
            8,
            "soranectl_no_hello_ui",
            FAIL,
            f"Found {len(hits)} unexpected 'hello ui' string(s) in src/soranectl/main.c",
            hits,
        )
    if not has_guard:
        return make_result(
            8,
            "soranectl_no_hello_ui",
            WARN,
            "No 'hello ui' send found, but is_forbidden_hello_ui() guard function is absent",
        )
    return make_result(
        8,
        "soranectl_no_hello_ui",
        PASS,
        "No 'hello ui' sent outside comments/guard/safety text; guard function present",
    )


def _check_workflow_triggers_obj(rel: str, doc: Any) -> list[str]:
    issues: list[str] = []
    if not isinstance(doc, dict):
        return [f"{rel}: top-level YAML is not a mapping"]
    # PyYAML 1.1 parses bare `on:` as boolean True.
    triggers = doc.get("on") if "on" in doc else doc.get(True)
    if triggers is None:
        return []
    if isinstance(triggers, str):
        if triggers == "push":
            issues.append(f"{rel}: unguarded 'on: push' triggers on master")
        return issues
    if isinstance(triggers, list):
        if "push" in triggers:
            issues.append(f"{rel}: unguarded 'push' trigger in 'on:' list")
        return issues
    if not isinstance(triggers, dict) or "push" not in triggers:
        return issues

    push_cfg = triggers["push"]
    if push_cfg is None:
        issues.append(f"{rel}: unguarded 'on.push' (no branches filter; includes master)")
        return issues
    if not isinstance(push_cfg, dict):
        issues.append(f"{rel}: unexpected 'on.push' type {type(push_cfg).__name__}")
        return issues

    branches = push_cfg.get("branches")
    branches_ignore = push_cfg.get("branches-ignore")
    if branches is not None:
        if isinstance(branches, list):
            for b in branches:
                bs = str(b)
                if bs in {"master", "*", "**"}:
                    issues.append(f"{rel}: on.push.branches includes '{bs}'")
    elif branches_ignore is not None:
        if isinstance(branches_ignore, list):
            ignored = {str(b) for b in branches_ignore}
            if not ({"master", "*", "**"} & ignored):
                issues.append(f"{rel}: on.push.branches-ignore does not exclude 'master'")
    else:
        issues.append(f"{rel}: on.push has no branches filter (includes master)")
    return issues


def _check_workflow_triggers_fallback(rel: str, text: str) -> list[str]:
    """Minimal line-based check when PyYAML is unavailable."""
    issues: list[str] = []
    lines = text.splitlines()
    in_on = False
    in_push = False
    push_indent = 0
    saw_branches = False
    for idx, raw in enumerate(lines, start=1):
        stripped = raw.strip()
        if not stripped or stripped.startswith("#"):
            continue
        indent = len(raw) - len(raw.lstrip(" "))
        if indent == 0:
            if re.match(r"^on\s*:", stripped):
                in_on = True
                in_push = False
                rest = stripped.split(":", 1)[1].strip()
                if rest == "push":
                    issues.append(f"{rel}:{idx}: unguarded 'on: push'")
                continue
            in_on = False
            in_push = False
        elif in_on:
            if in_push and indent <= push_indent:
                if not saw_branches:
                    issues.append(f"{rel}: on.push has no branches filter")
                in_push = False
            if not in_push and re.match(r"^push\s*:", stripped):
                in_push = True
                push_indent = indent
                saw_branches = False
                continue
            if in_push and re.match(r"^branches\s*:", stripped):
                saw_branches = True
                if re.search(r"\bmaster\b", stripped):
                    issues.append(f"{rel}:{idx}: on.push.branches includes master")
            elif in_push and re.match(r"^-\s*['\"]?master['\"]?\s*$", stripped):
                issues.append(f"{rel}:{idx}: on.push.branches includes master")
    if in_push and not saw_branches:
        issues.append(f"{rel}: on.push has no branches filter")
    return issues


def check_workflows(root: Path) -> dict[str, Any]:
    wf_dir = root / ".github" / "workflows"
    if not wf_dir.is_dir():
        return make_result(9, "github_workflows", FAIL, ".github/workflows directory missing")

    wf_files = sorted(wf_dir.glob("*.yml")) + sorted(wf_dir.glob("*.yaml"))
    if not wf_files:
        return make_result(9, "github_workflows", WARN, "No workflow YAML files found")

    failures: list[str] = []
    warnings: list[str] = []
    if yaml is None:
        warnings.append("PyYAML not installed; used fallback trigger check (YAML syntax unverified)")

    for wf in wf_files:
        rel = wf.relative_to(root).as_posix()
        text = read_text(wf)
        if yaml is not None:
            try:
                doc = yaml.safe_load(text)
            except Exception as exc:  # pragma: no cover - depends on malformed input
                failures.append(f"{rel}: YAML parse error: {exc}")
                continue
            failures.extend(_check_workflow_triggers_obj(rel, doc))
        else:
            failures.extend(_check_workflow_triggers_fallback(rel, text))

    if failures:
        return make_result(
            9,
            "github_workflows",
            FAIL,
            f"{len(failures)} workflow issue(s) across {len(wf_files)} file(s)",
            failures + warnings,
        )
    if warnings:
        return make_result(
            9,
            "github_workflows",
            WARN,
            f"Checked {len(wf_files)} workflow(s) with fallback parser (no unguarded push to master)",
            warnings,
        )
    return make_result(
        9,
        "github_workflows",
        PASS,
        f"All {len(wf_files)} workflow file(s) parsed cleanly with PyYAML; no unguarded push to master",
    )


def check_sorane_readme_links(root: Path) -> dict[str, Any]:
    readme = root / "sorane" / "README.md"
    if not readme.is_file():
        return make_result(10, "sorane_readme_links", FAIL, "sorane/README.md missing")

    broken: list[str] = []
    checked = 0
    in_fence = False
    for line_no, line in enumerate(read_text(readme).splitlines(), start=1):
        if line.strip().startswith("```"):
            in_fence = not in_fence
            continue
        if in_fence:
            continue
        for m in MD_LINK_RE.finditer(line):
            raw_target = m.group(1).strip()
            # Drop optional markdown title: (path "title")
            target = raw_target.split()[0].strip("<>") if raw_target else ""
            if not target:
                continue
            if target.startswith(("http://", "https://", "mailto:", "ftp://", "#")):
                continue
            path_part = target.split("#", 1)[0].split("?", 1)[0]
            if not path_part:
                continue
            checked += 1
            resolved = (readme.parent / path_part).resolve()
            if not resolved.exists():
                broken.append(f"sorane/README.md:{line_no}: '{target}' -> missing")

    if broken:
        return make_result(
            10,
            "sorane_readme_links",
            FAIL,
            f"{len(broken)} broken relative link(s) in sorane/README.md",
            broken,
        )
    return make_result(
        10,
        "sorane_readme_links",
        PASS,
        f"All {checked} relative link(s) in sorane/README.md resolve to existing paths",
    )


def check_libfreeaptx_hash(root: Path) -> dict[str, Any]:
    hash_file = root / "package" / "libfreeaptx" / "libfreeaptx.hash"
    if not hash_file.is_file():
        return make_result(
            11,
            "libfreeaptx_hash",
            FAIL,
            "package/libfreeaptx/libfreeaptx.hash missing",
        )

    text = read_text(hash_file)
    active_hashes = [
        ln.strip()
        for ln in text.splitlines()
        if ln.strip()
        and not ln.strip().startswith("#")
        and re.match(r"^sha256\s+[0-9a-fA-F]{64}\s+\S+$", ln.strip())
    ]
    has_todo = "TODO" in text.upper()

    if has_todo and not active_hashes:
        return make_result(
            11,
            "libfreeaptx_hash",
            WARN,
            "libfreeaptx.hash contains TODO placeholders (verify SHA-256 on Linux/CI before enabling)",
            ["package/libfreeaptx/libfreeaptx.hash: active sha256 entries pending"],
        )
    if active_hashes and not has_todo:
        return make_result(
            11,
            "libfreeaptx_hash",
            PASS,
            f"libfreeaptx.hash has {len(active_hashes)} populated sha256 entry(ies)",
        )
    if active_hashes and has_todo:
        return make_result(
            11,
            "libfreeaptx_hash",
            WARN,
            "libfreeaptx.hash has sha256 entries but still contains TODO markers",
        )
    return make_result(
        11,
        "libfreeaptx_hash",
        FAIL,
        "libfreeaptx.hash has neither valid sha256 entries nor a TODO marker",
    )


def run_all_checks(root: Path) -> list[dict[str, Any]]:
    return [
        check_no_lvgl_in_sorane(root),
        check_ota_disabled(root),
        check_repo_rebrand(root),
        check_net_mpd_default(root),
        check_ssh_import_optin(root),
        check_no_private_keys(root),
        check_dac_filter_fix(root),
        check_soranectl_no_hello_ui(root),
        check_workflows(root),
        check_sorane_readme_links(root),
        check_libfreeaptx_hash(root),
    ]


def _write(path: Path, content: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content, encoding="utf-8")


def run_self_test() -> int:
    """Verify pass/warn/fail detection across synthetic temporary repos."""
    failures: list[str] = []

    def expect(label: str, res: dict[str, Any], want_status: str) -> None:
        if res["status"] != want_status:
            failures.append(f"{label}: got {res['status']}, expected {want_status} ({res['summary']})")

    with tempfile.TemporaryDirectory(prefix="sorane_verify_test_") as td:
        base = Path(td)
        # Valid baseline fixture
        _write(base / "src/sorane/ok.c", "/* #include <lvgl.h> */\nint x = 1;\n")
        _write(
            base / "configs/disc_defconfig",
            'BR2_DISCFW_REPO="wihlarkop/sorane"\n# BR2_PACKAGE_DISCFW_OTA is not set\n',
        )
        _write(
            base / "Config.in",
            'config BR2_DISCFW_REPO\n\tstring "repo"\n\tdefault "wihlarkop/sorane"\n',
        )
        _write(base / "src/common/settings_schema.c", 'B("net.mpd", "0", "wifi", "MPD"),\n')
        _write(
            base / "board/disc/rootfs-overlay/usr/libexec/discfw/ssh-import",
            'OPTIN=/usr/data/discfw/ssh/allow-sd-import\nif [ ! -f "$OPTIN" ]; then\n  exit 0\nfi\n',
        )
        _write(
            base / "src/discd/dac_ioctl.c",
            "static const uint8_t pcm_filt_opt[] = {\n"
            "  [CS43131_FILTER_FAST_LL] = 0x00, [CS43131_FILTER_SLOW_LL] = 0x80,\n"
            "  [CS43131_FILTER_SLOW_PC] = 0xc0, [CS43131_FILTER_FAST_PC] = 0x40,\n"
            "  [CS43131_FILTER_NOS] = 0x20, [CS43131_FILTER_WIDEBAND_FF] = 0x02 };\n",
        )
        _write(
            base / "src/soranectl/main.c",
            'static bool is_forbidden_hello_ui(const char *c) { return false; }\n'
            'void f(void) {\n'
            '  fprintf(stderr, "refusing to send \'hello ui\'");\n'
            '  send_all(fd, "hello\\n", 6, 100);\n'
            '}\n',
        )
        _write(
            base / ".github/workflows/ci.yml",
            "name: ci\non:\n  push:\n    branches: [next]\njobs: {}\n",
        )
        _write(base / "sorane/docs/a.md", "# ok\n")
        _write(base / "sorane/README.md", "- [a](docs/a.md)\n- [web](https://example.com)\n")
        _write(base / "package/libfreeaptx/libfreeaptx.hash", "# TODO: populate sha256\n")

        for r in run_all_checks(base):
            want = WARN if r["id"] == 11 else PASS
            expect(f"baseline/{r['name']}", r, want)

        # Negative cases
        _write(base / "src/sorane/bad.c", '#include <lvgl.h>\n')
        expect("neg/lvgl", check_no_lvgl_in_sorane(base), FAIL)

        _write(base / "configs/disc_defconfig", 'BR2_DISCFW_REPO="foo/bar"\nBR2_PACKAGE_DISCFW_OTA=y\n')
        expect("neg/ota", check_ota_disabled(base), FAIL)
        expect("neg/rebrand", check_repo_rebrand(base), FAIL)

        _write(base / "src/common/settings_schema.c", 'B("net.mpd", "1", "wifi", "MPD"),\n')
        expect("neg/net_mpd", check_net_mpd_default(base), FAIL)

        _write(
            base / "board/disc/rootfs-overlay/usr/libexec/discfw/ssh-import",
            "#!/bin/sh\necho importing\n",
        )
        expect("neg/ssh_import", check_ssh_import_optin(base), FAIL)

        fake_hdr = _PEM_BEGIN + " OPENSSH PRIVATE KEY" + _PEM_END
        _write(base / "leak.pem", fake_hdr + "\nabc\n")
        expect("neg/privkey", check_no_private_keys(base), FAIL)

        _write(base / "src/discd/dac_ioctl.c", "static const uint8_t pcm_filt_opt[] = { 0x00 };\n")
        expect("neg/dac", check_dac_filter_fix(base), FAIL)

        _write(
            base / "src/soranectl/main.c",
            'static bool is_forbidden_hello_ui(const char *c) { return false; }\n'
            'void f(void) { send_all(fd, "hello ui\\n", 9, 100); }\n',
        )
        expect("neg/hello_ui", check_soranectl_no_hello_ui(base), FAIL)

        _write(
            base / ".github/workflows/ci.yml",
            "name: ci\non:\n  push:\n    branches: [master]\njobs: {}\n",
        )
        expect("neg/wf_master", check_workflows(base), FAIL)

        _write(base / "sorane/README.md", "- [missing](docs/nope.md)\n")
        expect("neg/link", check_sorane_readme_links(base), FAIL)

        _write(
            base / "package/libfreeaptx/libfreeaptx.hash",
            f"sha256  {'0' * 64}  libfreeaptx-0.1.1.tar.gz\n",
        )
        expect("pos/libfreeaptx_hash", check_libfreeaptx_hash(base), PASS)

    if failures:
        print("SELF-TEST FAILED:")
        for item in failures:
            print(f"  - {item}")
        return 1
    print("SELF-TEST PASSED (baseline + 11 negative/positive cases)")
    return 0


def default_repo_root() -> Path:
    return Path(__file__).resolve().parent.parent


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Verify Sorane Next repository safety invariants."
    )
    parser.add_argument(
        "--root",
        type=Path,
        default=default_repo_root(),
        help="Repository root path (default: parent of tools/)",
    )
    parser.add_argument(
        "--json",
        action="store_true",
        help="Emit machine-readable JSON report",
    )
    parser.add_argument(
        "--self-test",
        action="store_true",
        help="Run built-in unit tests on temporary fixtures",
    )
    args = parser.parse_args(argv)

    if args.self_test:
        return run_self_test()

    root = args.root.resolve()
    results = run_all_checks(root)
    n_pass = sum(1 for r in results if r["status"] == PASS)
    n_warn = sum(1 for r in results if r["status"] == WARN)
    n_fail = sum(1 for r in results if r["status"] == FAIL)
    exit_code = 1 if n_fail > 0 else 0

    if args.json:
        payload = {
            "root": root.as_posix(),
            "pyyaml": yaml is not None,
            "summary": {
                "total": len(results),
                "pass": n_pass,
                "warn": n_warn,
                "fail": n_fail,
                "ok": exit_code == 0,
            },
            "checks": results,
        }
        print(json.dumps(payload, indent=2))
    else:
        print(f"sorane-verify-repo: root={root.as_posix()}")
        for r in results:
            print(f"[{r['status']:4s}] {r['id']:2d}. {r['name']}: {r['summary']}")
            for d in r["details"]:
                print(f"         - {d}")
        print(
            f"\nResult: {'OK' if exit_code == 0 else 'FAILED'} "
            f"(pass={n_pass}, warn={n_warn}, fail={n_fail})"
        )
    return exit_code


if __name__ == "__main__":
    sys.exit(main())
