#!/usr/bin/env python3
"""Y# (YSharp) developer CLI wrapper over build/ysc.exe and errors/catalog.toml."""

import argparse
import json
import re
import subprocess
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
YSC = BUILD / "ysc.exe"
CATALOG = ROOT / "errors" / "catalog.toml"
VCVARS = r"C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat"


def ensure_ysc() -> bool:
    if not YSC.exists():
        print("build/ysc.exe not found; run scripts/build.bat first.", file=sys.stderr)
        return False
    return True


def compile_c(src_ys: Path, out_c: Path, out_exe: Path) -> int:
    inc_rt = ROOT / "runtime" / "include"
    inc_src = src_ys.resolve().parent
    out_obj = out_exe.with_suffix(".obj")
    cmd = (
        f'call "{VCVARS}" >nul && '
        f'cl /nologo /std:c17 /W4 /I "{inc_rt}" /I "{inc_src}" '
        f'"{out_c}" /Fo:"{out_obj}" /Fe:"{out_exe}"'
    )
    return subprocess.run(cmd, shell=True, cwd=ROOT).returncode


def cmd_check(args: argparse.Namespace) -> int:
    if not ensure_ysc():
        return 1
    BUILD.mkdir(exist_ok=True)
    tmp_c = BUILD / (Path(args.file).stem + ".check.c")
    cmd = [str(YSC), args.file, "-o", str(tmp_c)]
    if args.json:
        cmd.append("--json")
    return subprocess.run(cmd, cwd=ROOT).returncode


def cmd_build(args: argparse.Namespace) -> int:
    if not ensure_ysc():
        return 1
    BUILD.mkdir(exist_ok=True)
    src = Path(args.file)
    out_c = Path(args.emit_c) if args.emit_c else (BUILD / f"{src.stem}.c")
    out_exe = Path(args.output) if args.output else (BUILD / f"{src.stem}.exe")
    r = subprocess.run([str(YSC), str(src), "-o", str(out_c)], cwd=ROOT)
    if r.returncode != 0:
        return r.returncode
    return compile_c(src, out_c, out_exe)


def cmd_run(args: argparse.Namespace) -> int:
    if not ensure_ysc():
        return 1
    BUILD.mkdir(exist_ok=True)
    src = Path(args.file)
    out_c = BUILD / f"{src.stem}.run.c"
    out_exe = BUILD / f"{src.stem}.run.exe"
    r = subprocess.run([str(YSC), str(src), "-o", str(out_c)], cwd=ROOT)
    if r.returncode != 0:
        return r.returncode
    if compile_c(src, out_c, out_exe) != 0:
        return 1
    return subprocess.run([str(out_exe)], cwd=ROOT).returncode


def cmd_format(args: argparse.Namespace) -> int:
    cmd = [sys.executable, str(ROOT / "tools" / "ysfmt.py")]
    if args.check:
        cmd.append("--check")
    cmd.extend(args.paths)
    return subprocess.run(cmd, cwd=ROOT).returncode


def cmd_lsp(_: argparse.Namespace) -> int:
    return subprocess.run([sys.executable, str(ROOT / "tools" / "yslsp.py")], cwd=ROOT).returncode


def cmd_inspect(args: argparse.Namespace) -> int:
    target = Path(args.path)
    files = sorted(target.rglob("*.ys")) if target.is_dir() else [target]
    decl_re = re.compile(
        r"^(pub\s+)?(?:copy\s+)?(?:const\s+)?"
        r"(struct|enum|interface|[\w<>,?!.]+(?:\s*!\s*[\w<>,?.]+)?)\s+"
        r"([A-Za-z_]\w*)\b"
    )
    items: list[dict] = []
    for f in files:
        if not f.exists():
            continue
        for idx, line in enumerate(f.read_text(encoding="utf-8").splitlines(), start=1):
            if line.startswith((" ", "\t", "//")):
                continue
            m = decl_re.match(line)
            if not m:
                continue
            is_pub = bool(m.group(1))
            if args.pub_only and not is_pub:
                continue
            items.append(
                {
                    "file": str(f.relative_to(ROOT)) if f.is_absolute() and ROOT in f.parents else str(f),
                    "line": idx,
                    "pub": is_pub,
                    "name": m.group(3),
                    "signature": line.strip(),
                }
            )
    if args.json:
        print(json.dumps({"items": items}, indent=2))
    else:
        for it in items:
            print(f"{it['file']}:{it['line']}: {it['signature']}")
    return 0


def cmd_ai_guide(args: argparse.Namespace) -> int:
    data = tomllib.loads(CATALOG.read_text(encoding="utf-8"))
    lines = [
        "# Y# (YSharp) AI Quick Guide",
        "",
        "Compact reference generated from `errors/catalog.toml`.",
        "",
        "## Commands",
        "- Build compiler: `scripts\\build.bat` -> `build\\ysc.exe`",
        "- Check file: `python tools\\ysharp.py check <file.ys> --json`",
        "- Build & run: `python tools\\ysharp.py run <file.ys>`",
        "- Format: `python tools\\ysharp.py format [--check] <file.ys|dir>`",
        "- Inspect API: `python tools\\ysharp.py inspect <file.ys|dir> [--pub-only] [--json]`",
        "- Explain error: `python tools\\ysharp.py explain <E####>`",
        "- LSP server: `python tools\\ysharp.py lsp`",
        "- Test suite: `python scripts\\test.py`",
        "",
        "## Core Syntax Reminders",
        "- Braces required on `if`/`else`/`while`/`for`/`match`; no semicolons omitted.",
        "- Types: `int` (i32), `int8`–`int64`, `uint8`–`uint64`, `usize`, `float` (f32), `float64`, `bool`, `string`, `void`.",
        "- Ownership: default borrow; call sites require `mut` / `take` for matching params.",
        "- Errors: `T?` (`none`, `else`, `if opt |v|`), `T ! E` (`fail`, `try`, `else`).",
        "- Modules: `import mod[.sub] [as alias];`, export with `pub`, qualified types `mod.Type`, `spawn mod.fn(...)`.",
        "- Collections: `Arena`, `List<T>`, `Pool<T>`/`Handle<T>`, `Map<K, V>` (`int`/`int64`/`string` keys).",
        "- Concurrency: `spawn fn(args...)` -> `Task<T>` (`.wait()`), `Channel<T>.bounded(cap)`.",
        "- C interop: `import c \"header.h\" [as alias];` (calls require `unsafe { ... }`).",
        "",
        "## Error Codes",
    ]
    for code in sorted(data.keys()):
        e = data[code]
        rule = f" ({e['rule']})" if "rule" in e else ""
        lines.append(f"- `{code}`{rule}: {e['title']} — {e['fix']}")
    out_text = "\n".join(lines) + "\n"
    if args.output:
        Path(args.output).write_text(out_text, encoding="utf-8", newline="\n")
        print(f"wrote {args.output}")
    else:
        print(out_text, end="")
    return 0


def cmd_test(_: argparse.Namespace) -> int:
    return subprocess.run([sys.executable, str(ROOT / "scripts" / "test.py")], cwd=ROOT).returncode


def cmd_explain(args: argparse.Namespace) -> int:
    code = args.code.upper()
    data = tomllib.loads(CATALOG.read_text(encoding="utf-8"))
    if code not in data:
        print(f"Unknown error code: {code}", file=sys.stderr)
        return 1
    entry = data[code]
    print(f"{code}: {entry['title']}")
    if "rule" in entry:
        print(f"Rule: {entry['rule']}")
    print(f"Category: {entry['category']}")
    print(f"\n{entry['message']}")
    print(f"\nFix: {entry['fix']}")
    return 0


def cmd_catalog_check(_: argparse.Namespace) -> int:
    data = tomllib.loads(CATALOG.read_text(encoding="utf-8"))
    catalog_codes = set(data.keys())
    emitted_codes: set[str] = set()
    for path in (ROOT / "compiler" / "bootstrap").rglob("*"):
        if path.suffix in {".cpp", ".hpp"}:
            text = path.read_text(encoding="utf-8")
            emitted_codes.update(re.findall(r"E0\d{3}", text))
    missing = sorted(emitted_codes - catalog_codes)
    extra = sorted(catalog_codes - emitted_codes)
    if missing:
        print(f"Missing catalog entries: {', '.join(missing)}", file=sys.stderr)
        return 1
    if extra:
        print(f"Unused catalog entries: {', '.join(extra)}")
    print(f"Catalog OK: {len(emitted_codes)} emitted error codes documented.")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(prog="ysharp", description="Y# developer CLI wrapper")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_check = sub.add_parser("check", help="Type- and safety-check a .ys file")
    p_check.add_argument("file")
    p_check.add_argument("--json", action="store_true")
    p_check.set_defaults(func=cmd_check)

    p_build = sub.add_parser("build", help="Compile a .ys file to a native executable")
    p_build.add_argument("file")
    p_build.add_argument("-o", "--output")
    p_build.add_argument("--emit-c")
    p_build.set_defaults(func=cmd_build)

    p_run = sub.add_parser("run", help="Compile and run a .ys file")
    p_run.add_argument("file")
    p_run.set_defaults(func=cmd_run)

    p_fmt = sub.add_parser("format", help="Format .ys files (4-space indent, --check for CI)")
    p_fmt.add_argument("--check", action="store_true")
    p_fmt.add_argument("paths", nargs="+")
    p_fmt.set_defaults(func=cmd_format)

    p_lsp = sub.add_parser("lsp", help="Run the minimal Y# stdio LSP server (diagnostics)")
    p_lsp.set_defaults(func=cmd_lsp)

    p_insp = sub.add_parser("inspect", help="List top-level declarations in a .ys file or directory")
    p_insp.add_argument("path")
    p_insp.add_argument("--pub-only", action="store_true")
    p_insp.add_argument("--json", action="store_true")
    p_insp.set_defaults(func=cmd_inspect)

    p_guide = sub.add_parser("ai-guide", help="Generate a compact AI_GUIDE.md quick reference")
    p_guide.add_argument("-o", "--output")
    p_guide.set_defaults(func=cmd_ai_guide)

    p_test = sub.add_parser("test", help="Run the full Y# pass/fail test suite")
    p_test.set_defaults(func=cmd_test)

    p_explain = sub.add_parser("explain", help="Explain a Y# error code (e.g. E0301)")
    p_explain.add_argument("code")
    p_explain.set_defaults(func=cmd_explain)

    p_cat = sub.add_parser("catalog-check", help="Verify all emitted error codes are in errors/catalog.toml")
    p_cat.set_defaults(func=cmd_catalog_check)

    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
