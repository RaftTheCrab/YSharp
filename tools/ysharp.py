#!/usr/bin/env python3
"""Y# (YSharp) developer CLI wrapper over build/ysc.exe and errors/catalog.toml."""

import argparse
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
