#!/usr/bin/env python3
"""Read-only, bounded queries against an operator-selected installed compiler."""

from __future__ import annotations

import argparse
import json
import shutil
import subprocess
from pathlib import Path
from typing import Any


TIMEOUT_SECONDS = 4
MAX_DISPLAY_CHARS = 1024


def bounded(value: str, limit: int = MAX_DISPLAY_CHARS) -> str:
    value = value.strip()
    if len(value) > limit:
        return value[:limit] + "…[truncated]"
    return value


def query(executable: str, arguments: list[str], *, single_line: bool) -> dict[str, Any]:
    try:
        result = subprocess.run(
            [executable, *arguments],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=TIMEOUT_SECONDS,
            check=False,
            shell=False,
        )
    except subprocess.TimeoutExpired:
        return {"probe_status": "TIMEOUT", "value": None, "exit_code": None}
    except OSError as exc:
        return {
            "probe_status": "UNSUPPORTED",
            "value": bounded(str(exc), 256),
            "exit_code": None,
        }

    output = result.stdout if result.stdout.strip() else result.stderr
    value = bounded(output)
    if single_line and value:
        value = value.splitlines()[0].strip()
    return {
        "probe_status": "PASS" if result.returncode == 0 else "UNSUPPORTED",
        "value": value or None,
        "exit_code": result.returncode,
    }


def report(compiler: str) -> dict[str, Any]:
    resolved = shutil.which(compiler)
    if resolved is None:
        return {
            "schema_version": 1,
            "scope": "Local compiler self-report only; not DISC ABI verification.",
            "compiler": Path(compiler).name,
            "compiler_available": False,
            "observations": {
                "version": {"probe_status": "NOT_RUN", "value": None, "exit_code": None},
                "target_triple": {"probe_status": "NOT_RUN", "value": None, "exit_code": None},
                "sysroot": {"probe_status": "NOT_RUN", "value": None, "exit_code": None},
            },
            "target_compatibility": {
                "status": "UNKNOWN",
                "reason": "The explicitly selected compiler was not found; no target evidence was collected.",
            },
        }

    return {
        "schema_version": 1,
        "scope": "Local compiler self-report only; not DISC ABI verification.",
        "compiler": Path(compiler).name,
        "compiler_available": True,
        "observations": {
            "version": query(resolved, ["--version"], single_line=False),
            "target_triple": query(resolved, ["-dumpmachine"], single_line=True),
            "sysroot": query(resolved, ["-print-sysroot"], single_line=True),
        },
        "target_compatibility": {
            "status": "UNKNOWN",
            "reason": "Compiler output describes this local tool, not the installed DISC firmware ABI or licensed sysroot.",
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--compiler",
        required=True,
        help="explicit installed compiler executable or command found on PATH",
    )
    args = parser.parse_args()
    result = report(args.compiler)
    print(json.dumps(result, indent=2, ensure_ascii=False))
    return 0 if result["compiler_available"] else 2


if __name__ == "__main__":
    raise SystemExit(main())
