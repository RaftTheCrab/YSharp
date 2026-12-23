#!/usr/bin/env python3
"""Y# (YSharp) formatter: 4-space indent, same-line braces, idempotent."""

from __future__ import annotations

import sys
from pathlib import Path

INDENT = "    "


def count_braces_outside_strings(line: str) -> tuple[int, int]:
    opens = 0
    closes = 0
    in_str = False
    i = 0
    n = len(line)
    while i < n:
        ch = line[i]
        if in_str:
            if ch == "\\" and i + 1 < n:
                i += 2
                continue
            if ch == '"':
                in_str = False
        else:
            if ch == "/" and i + 1 < n and line[i + 1] == "/":
                break
            if ch == '"':
                in_str = True
            elif ch == "{":
                opens += 1
            elif ch == "}":
                closes += 1
        i += 1
    return opens, closes


def format_source(text: str) -> str:
    # Normalize line endings to LF internally, preserve trailing newline.
    raw_lines = text.replace("\r\n", "\n").replace("\r", "\n").split("\n")
    out: list[str] = []
    depth = 0
    prev_blank = False

    for raw in raw_lines:
        stripped = raw.strip()
        if not stripped:
            if out and not prev_blank:
                out.append("")
                prev_blank = True
            continue
        prev_blank = False

        # Dedent lines beginning with '}' (including '} else {').
        leading_closes = 0
        for ch in stripped:
            if ch == "}":
                leading_closes += 1
            else:
                break
        line_depth = max(0, depth - leading_closes)
        out.append(f"{INDENT * line_depth}{stripped}")

        opens, closes = count_braces_outside_strings(stripped)
        depth = max(0, depth + opens - closes)

    while out and out[-1] == "":
        out.pop()
    return "\n".join(out) + ("\n" if out else "")


def format_paths(paths: list[Path], check_only: bool) -> int:
    changed = 0
    for p in paths:
        src = p.read_text(encoding="utf-8")
        fmt = format_source(src)
        norm_src = src.replace("\r\n", "\n").replace("\r", "\n")
        if fmt != norm_src:
            changed += 1
            if check_only:
                print(f"would reformat: {p}")
            else:
                p.write_text(fmt, encoding="utf-8", newline="\n")
                print(f"formatted: {p}")
    if check_only and changed:
        return 1
    return 0


def main(argv: list[str]) -> int:
    check = "--check" in argv
    args = [a for a in argv if a != "--check"]
    if not args:
        print("usage: ysfmt.py [--check] <file.ys|dir>...", file=sys.stderr)
        return 1
    targets: list[Path] = []
    for a in args:
        p = Path(a)
        if p.is_dir():
            targets.extend(sorted(p.rglob("*.ys")))
        elif p.exists():
            targets.append(p)
        else:
            print(f"not found: {p}", file=sys.stderr)
            return 1
    return format_paths(targets, check)


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
