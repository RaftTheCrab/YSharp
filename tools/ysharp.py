#!/usr/bin/env python3
"""Y# (YSharp) developer CLI wrapper over build/ysc.exe and errors/catalog.toml."""

import argparse
import json
import re
import shutil
import subprocess
import sys
import tomllib
from pathlib import Path

from build_cache import (
    BuildCache,
    combined_hash,
    discover_module_graph,
    load_config,
    run_atomic,
    scratch_dir,
    sha256_file,
    target_triple,
    unit_filename,
)
from ysdoc import collect_docs, render_html, render_json, run_doc_tests

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
YSC = BUILD / "ysc.exe"
CATALOG = ROOT / "errors" / "catalog.toml"
TEMPLATES = ROOT / "tools" / "templates"
TEMPLATE_NAMES = ("cli", "game2d", "window")
VCVARS = r"C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat"


def ensure_ysc() -> bool:
    if not YSC.exists():
        print("build/ysc.exe not found; run scripts/build.bat first.", file=sys.stderr)
        return False
    return True


def compile_c(
    src_ys: Path,
    out_c: Path,
    out_exe: Path,
    *,
    release: bool = False,
    out_obj: Path | None = None,
    quiet: bool = False,
) -> int:
    inc_rt = ROOT / "runtime" / "include"
    inc_src = src_ys.resolve().parent
    obj_path = out_obj if out_obj is not None else out_exe.with_suffix(".obj")
    opt_flags = "/O2" if release else "/Od"
    cl_cmd = (
        f'cl /nologo /std:c17 /W4 {opt_flags} /I "{inc_rt}" /I "{inc_src}" '
        f'"{out_c}" /Fo:"{obj_path}" /Fe:"{out_exe}"'
    )
    if shutil.which("cl") is None and Path(VCVARS).exists():
        cl_cmd = f'call "{VCVARS}" >nul && {cl_cmd}'
    return subprocess.run(cl_cmd, shell=True, cwd=ROOT, capture_output=quiet, text=quiet).returncode


def cmd_check(args: argparse.Namespace) -> int:
    if not ensure_ysc():
        return 1
    BUILD.mkdir(exist_ok=True)
    tmp_c = BUILD / (Path(args.file).stem + ".check.c")
    cmd = [str(YSC), args.file, "-o", str(tmp_c)]
    if args.json:
        cmd.append("--json")
    return subprocess.run(cmd, cwd=ROOT).returncode


def build_with_cache(
    src: Path,
    out_exe: Path,
    *,
    emit_c: Path | None = None,
    release: bool = False,
    json_out: bool = False,
) -> int:
    src = src.resolve()
    out_exe = out_exe.resolve()
    profile = "release" if release else "debug"
    cfg = load_config(ROOT)
    cache = BuildCache(ROOT)
    ysc_ver = sha256_file(YSC)
    triple = target_triple()
    rt_hash = sha256_file(ROOT / "runtime" / "include" / "ys_runtime.h")

    reused: list[str] = []
    rebuilt: list[str] = []
    failed_unit: str | None = None

    def emit_status(tag: str, unit_id: str) -> None:
        if not json_out:
            print(f"[{tag}] {unit_id}")

    def finish(rc: int, gc_stats: dict | None = None) -> int:
        if json_out:
            print(
                json.dumps(
                    {
                        "ok": rc == 0,
                        "profile": profile,
                        "reused_units": reused,
                        "rebuilt_units": rebuilt,
                        "failed_unit": failed_unit,
                        "output": str(out_exe) if rc == 0 else None,
                        "gc": gc_stats,
                    },
                    indent=2,
                )
            )
        return rc

    if not src.exists():
        failed_unit = f"source:{src}"
        emit_status("FAILED", failed_unit)
        return finish(1)

    graph = discover_module_graph(src, ROOT)
    nodes_by_path = {n.path: n for n in graph}
    entry_node = nodes_by_path[src]

    # 1. Per-module check units (interface-only invalidation for dependents).
    for node in graph:
        if node.path == src:
            continue
        unit_id = f"check:{node.rel_key}"
        dep_pub_hashes = [
            f"{nodes_by_path[d].rel_key}:{nodes_by_path[d].pub_hash}"
            for d in node.ys_deps
            if d in nodes_by_path
        ]
        c_hashes = [f"{c.name}:{sha256_file(c)}" for c in node.c_deps]
        key = combined_hash(
            [unit_id, node.source_hash, *dep_pub_hashes, *c_hashes, ysc_ver, triple, profile]
        )
        stamp_path = cache.cache_dir / unit_filename(unit_id, ".stamp")
        if cache.is_up_to_date(unit_id, key):
            reused.append(unit_id)
            emit_status("UP-TO-DATE", unit_id)
            continue

        def _check_mod(tmp: Path, mod_path: Path = node.path, ukey: str = key) -> int:
            tmp_c = tmp.with_suffix(".check.c")
            r = subprocess.run(
                [str(YSC), str(mod_path), "-o", str(tmp_c)],
                cwd=ROOT,
                capture_output=json_out,
                text=True,
            )
            if tmp_c.exists():
                tmp_c.unlink()
            if r.returncode == 0:
                tmp.write_text(ukey + "\n", encoding="utf-8")
            return r.returncode

        rc = run_atomic(stamp_path, _check_mod)
        if rc != 0:
            failed_unit = unit_id
            cache.set_build_failed(True)
            cache.save()
            emit_status("FAILED", unit_id)
            return finish(rc)
        cache.mark_built(unit_id, key, node.path, [stamp_path], ysc_ver)
        rebuilt.append(unit_id)
        emit_status("BUILT", unit_id)

    # 2. Entry codegen_c unit (depends on all transitive module sources so emitted C is sound).
    codegen_id = f"codegen_c:{entry_node.rel_key}"
    all_src_hashes = [f"{n.rel_key}:{n.source_hash}" for n in graph]
    all_c_hashes = [
        f"{c.as_posix()}:{sha256_file(c)}"
        for n in graph
        for c in n.c_deps
    ]
    codegen_key = combined_hash(
        [codegen_id, *all_src_hashes, *all_c_hashes, ysc_ver, triple, profile]
    )
    cached_c = cache.cache_dir / unit_filename(codegen_id, ".c")
    if cache.is_up_to_date(codegen_id, codegen_key):
        reused.append(codegen_id)
        emit_status("UP-TO-DATE", codegen_id)
    else:
        def _run_ysc(tmp: Path) -> int:
            return subprocess.run(
                [str(YSC), str(src), "-o", str(tmp)],
                cwd=ROOT,
                capture_output=json_out,
                text=True,
            ).returncode

        rc = run_atomic(cached_c, _run_ysc)
        if rc != 0:
            failed_unit = codegen_id
            cache.set_build_failed(True)
            cache.save()
            emit_status("FAILED", codegen_id)
            return finish(rc)
        cache.mark_built(codegen_id, codegen_key, src, [cached_c], ysc_ver)
        rebuilt.append(codegen_id)
        emit_status("BUILT", codegen_id)

    if emit_c is not None:
        emit_c.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(cached_c, emit_c)

    # 3. Native compile + link unit.
    compile_id = f"compile_c:{entry_node.rel_key}"
    c_hash = sha256_file(cached_c)
    compile_key = combined_hash(
        [compile_id, c_hash, rt_hash, *all_c_hashes, ysc_ver, triple, profile]
    )
    cached_obj = cache.cache_dir / unit_filename(compile_id, ".obj")
    cached_exe = cache.cache_dir / unit_filename(compile_id, ".exe")
    if cache.is_up_to_date(compile_id, compile_key):
        reused.append(compile_id)
        emit_status("UP-TO-DATE", compile_id)
    else:
        def _run_cl(tmp_exe: Path) -> int:
            return compile_c(
                src, cached_c, tmp_exe, release=release, out_obj=cached_obj, quiet=json_out
            )

        rc = run_atomic(cached_exe, _run_cl)
        if rc != 0:
            failed_unit = compile_id
            cache.set_build_failed(True)
            cache.save()
            emit_status("FAILED", compile_id)
            return finish(rc)
        cache.mark_built(compile_id, compile_key, src, [cached_obj, cached_exe], ysc_ver)
        rebuilt.append(compile_id)
        emit_status("BUILT", compile_id)

    out_exe.parent.mkdir(parents=True, exist_ok=True)
    if cached_exe.resolve() != out_exe.resolve():
        shutil.copy2(cached_exe, out_exe)

    cache.set_build_failed(False)
    gc_stats = cache.auto_gc(ysc_ver, cfg)
    return finish(0, gc_stats=gc_stats)


def cmd_build(args: argparse.Namespace) -> int:
    if not ensure_ysc():
        return 1
    BUILD.mkdir(exist_ok=True)
    src = Path(args.file)
    out_c = Path(args.emit_c) if args.emit_c else None
    out_exe = Path(args.output) if args.output else (BUILD / f"{src.stem}.exe")
    if args.no_cache:
        emit_path = out_c if out_c is not None else (BUILD / f"{src.stem}.c")
        r = subprocess.run([str(YSC), str(src), "-o", str(emit_path)], cwd=ROOT)
        if r.returncode != 0:
            return r.returncode
        return compile_c(src, emit_path, out_exe, release=args.release)
    return build_with_cache(
        src,
        out_exe,
        emit_c=out_c,
        release=args.release,
        json_out=args.json,
    )


def cmd_run(args: argparse.Namespace) -> int:
    if not ensure_ysc():
        return 1
    BUILD.mkdir(exist_ok=True)
    src = Path(args.file)
    out_exe = BUILD / f"{src.stem}.run.exe"
    rc = build_with_cache(src, out_exe, release=args.release)
    if rc != 0:
        return rc
    return subprocess.run([str(out_exe)], cwd=ROOT).returncode


def cmd_cache(args: argparse.Namespace) -> int:
    cache = BuildCache(ROOT)
    if args.action == "status":
        st = cache.status()
        if args.json:
            print(json.dumps(st, indent=2))
        else:
            mb = st["total_bytes"] / (1024 * 1024)
            print(f"Cache dir: {st['cache_dir']}")
            print(f"Units: {st['unit_count']} ({mb:.2f} MB)")
            print(f"Last build failed: {st['last_build_failed']}")
        return 0
    freed = cache.clean()
    print(f"Cleaned cache ({freed / (1024 * 1024):.2f} MB freed).")
    return 0


def cmd_format(args: argparse.Namespace) -> int:
    cmd = [sys.executable, str(ROOT / "tools" / "ysfmt.py")]
    if args.check:
        cmd.append("--check")
    cmd.extend(args.paths)
    return subprocess.run(cmd, cwd=ROOT).returncode


def cmd_lsp(_: argparse.Namespace) -> int:
    return subprocess.run([sys.executable, str(ROOT / "tools" / "yslsp.py")], cwd=ROOT).returncode


def doc_index_json(targets: list[str] | None = None) -> str:
    items = []
    for raw in targets or ["stdlib"]:
        items.extend(collect_docs(Path(raw), ROOT))
    return render_json(items)


def cmd_doc_index(args: argparse.Namespace) -> int:
    sys.stdout.write(doc_index_json(args.paths))
    return 0


def cmd_mcp(_: argparse.Namespace) -> int:
    return subprocess.run([sys.executable, str(ROOT / "tools" / "ysmcp.py")]).returncode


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


def ai_guide_text() -> str:
    data = tomllib.loads(CATALOG.read_text(encoding="utf-8"))
    lines = [
        "# Y# (YSharp) AI Quick Guide",
        "",
        "Compact reference generated from `errors/catalog.toml`.",
        "",
        "## Commands",
        "- New project: `python tools\\ysharp.py new <name> [--template cli|window|game2d]`",
        "- MCP server: `python tools\\ysharp.py mcp` (stdio JSON-RPC; tools ys_check, ys_test, ys_inspect, ys_explain, ys_format)",
        "- Doc index: `python tools\\ysharp.py doc-index [paths...]`",
        "- Build compiler: `scripts\\build.bat` -> `build\\ysc.exe`",
        "- Check file: `python tools\\ysharp.py check <file.ys> --json`",
        "- Build & run: `python tools\\ysharp.py build|run <file.ys> [--release] [--json]`",
        "- Cache: `python tools\\ysharp.py cache status|clean [--json]`",
        "- Docs & doc-tests: `python tools\\ysharp.py doc <file.ys|dir> [-o out.html] [--json] [--test]`",
        "- Format: `python tools\\ysharp.py format [--check] <file.ys|dir>`",
        "- Inspect API: `python tools\\ysharp.py inspect <file.ys|dir> [--pub-only] [--json]`",
        "- Explain error: `python tools\\ysharp.py explain <E####>`",
        "- Verify catalog: `python tools\\ysharp.py catalog-check --verify-examples`",
        "- LSP server: `python tools\\ysharp.py lsp`",
        "- Test suite: `python scripts\\test.py` (or `python tools\\ysharp.py test --doc [path]`)",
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
    return "\n".join(lines) + "\n"


def cmd_ai_guide(args: argparse.Namespace) -> int:
    out_text = ai_guide_text()
    if args.output:
        Path(args.output).write_text(out_text, encoding="utf-8", newline="\n")
        print(f"wrote {args.output}")
    else:
        print(out_text, end="")
    return 0


def cmd_new(args: argparse.Namespace) -> int:
    name = args.name
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_.-]*", name):
        print(f"invalid project name: {name!r}", file=sys.stderr)
        return 1
    tdir = TEMPLATES / args.template
    if not tdir.is_dir():
        print(f"unknown template: {args.template}", file=sys.stderr)
        return 1
    parent = Path(args.dir) if args.dir else Path.cwd()
    target = parent / name
    if target.exists():
        print(f"refusing to overwrite existing path: {target}", file=sys.stderr)
        return 1
    files: dict[str, str] = {}
    for src in sorted(tdir.rglob("*")):
        if src.is_file():
            rel = src.relative_to(tdir).as_posix()
            text = src.read_text(encoding="utf-8")
            files[rel] = text.replace("{{name}}", name).replace("{{template}}", args.template)
    files["project.ysp"] = (
        f"name: {name}\n"
        "version: 0.1.0\n"
        f"template: {args.template}\n"
        "entry: src/main.ys\n"
    )
    files[".gitignore"] = "build/\nout/\n.ysharp/\n"
    files["AI_GUIDE.md"] = ai_guide_text()
    for rel, text in files.items():
        dst = target / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_text(text, encoding="utf-8", newline="\n")
    print(f"Created {target} ({args.template} template)")
    for rel in sorted(files):
        print(f"  {rel}")
    try:
        shown = target.relative_to(Path.cwd()).as_posix()
    except ValueError:
        shown = target.as_posix()
    print(f"Next: python tools/ysharp.py run {shown}/src/main.ys")
    return 0


def cmd_doc(args: argparse.Namespace) -> int:
    target = Path(args.path)
    items = collect_docs(target, ROOT)
    if args.test:
        if not ensure_ysc():
            return 1
        passed, failed = run_doc_tests(items, YSC, ROOT)
        print(f"\n{passed} doc test(s) passed, {failed} failed")
        return 0 if failed == 0 else 1
    if args.json:
        text = render_json(items)
    else:
        text = render_html(items, title=f"Y# Docs: {args.path}")
    if args.output:
        Path(args.output).write_text(text, encoding="utf-8", newline="\n")
        print(f"wrote {args.output}")
    else:
        print(text, end="")
    return 0


def cmd_test(args: argparse.Namespace) -> int:
    if args.doc:
        if not ensure_ysc():
            return 1
        target = Path(args.doc_path)
        items = collect_docs(target, ROOT)
        passed, failed = run_doc_tests(items, YSC, ROOT)
        print(f"\n{passed} doc test(s) passed, {failed} failed")
        return 0 if failed == 0 else 1
    cmd = [sys.executable, str(ROOT / "scripts" / "test.py")]
    if args.json:
        cmd.append("--json")
    if args.filter:
        cmd.extend(["--filter", args.filter])
    return subprocess.run(cmd, cwd=ROOT).returncode


def cmd_explain(args: argparse.Namespace) -> int:
    code = args.code.upper()
    data = tomllib.loads(CATALOG.read_text(encoding="utf-8"))
    if code not in data:
        print(f"Unknown error code: {code}", file=sys.stderr)
        return 1
    entry = data[code]
    if args.json:
        print(json.dumps({"code": code, **entry}, indent=2))
        return 0
    print(f"{code}: {entry['title']}")
    if "rule" in entry:
        print(f"Rule: {entry['rule']}")
    print(f"Category: {entry['category']}")
    print(f"\n{entry['message']}")
    print(f"\nFix: {entry['fix']}")
    if "bad" in entry:
        print(f"\nBad:\n{entry['bad'].rstrip()}")
    if "good" in entry:
        print(f"\nGood:\n{entry['good'].rstrip()}")
    return 0


def _check_catalog_snippet(path: Path) -> tuple[int, list[str]]:
    out_c = BUILD / f"_cat_{path.stem}.c"
    r = subprocess.run(
        [str(YSC), str(path), "-o", str(out_c), "--json"],
        cwd=ROOT,
        capture_output=True,
        text=True,
    )
    if out_c.exists():
        out_c.unlink()
    codes: list[str] = []
    if r.stdout.strip():
        try:
            codes = [d.get("code", "") for d in json.loads(r.stdout).get("diagnostics", [])]
        except json.JSONDecodeError:
            pass
    return r.returncode, codes


def cmd_catalog_check(args: argparse.Namespace) -> int:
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

    if args.verify_examples:
        if not ensure_ysc():
            return 1
        BUILD.mkdir(exist_ok=True)
        failures: list[str] = []
        with scratch_dir(BUILD) as tmp:
            for code in sorted(catalog_codes):
                entry = data[code]
                if "bad_file" in entry:
                    bad_path = ROOT / entry["bad_file"]
                elif "bad" in entry:
                    bad_path = tmp / f"{code}_bad.ys"
                    bad_path.write_text(entry["bad"], encoding="utf-8")
                else:
                    failures.append(f"{code}: missing bad/bad_file example")
                    continue
                rc, got = _check_catalog_snippet(bad_path)
                if rc == 0 or code not in got:
                    failures.append(f"{code}: bad example expected {code}, got rc={rc} codes={got}")

                if "good_file" in entry:
                    good_path = ROOT / entry["good_file"]
                elif "good" in entry:
                    good_path = tmp / f"{code}_good.ys"
                    good_path.write_text(entry["good"], encoding="utf-8")
                else:
                    failures.append(f"{code}: missing good/good_file example")
                    continue
                rc, got = _check_catalog_snippet(good_path)
                if rc != 0:
                    failures.append(f"{code}: good example failed with rc={rc} codes={got}")
        if failures:
            for msg in failures:
                print(f"[FAIL] {msg}", file=sys.stderr)
            return 1
        print(f"Catalog OK: {len(emitted_codes)} emitted error codes documented and verified.")
        return 0

    print(f"Catalog OK: {len(emitted_codes)} emitted error codes documented.")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(prog="ysharp", description="Y# developer CLI wrapper")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_check = sub.add_parser("check", help="Type- and safety-check a .ys file")
    p_check.add_argument("file")
    p_check.add_argument("--json", action="store_true")
    p_check.set_defaults(func=cmd_check)

    p_build = sub.add_parser("build", help="Compile a .ys file to a native executable (incremental cache)")
    p_build.add_argument("file")
    p_build.add_argument("-o", "--output")
    p_build.add_argument("--emit-c")
    p_build.add_argument("--release", action="store_true", help="Compile with /O2 instead of /Od")
    p_build.add_argument("--json", action="store_true", help="Emit JSON build unit summary")
    p_build.add_argument("--no-cache", action="store_true", help="Bypass .ysharp/cache/")
    p_build.set_defaults(func=cmd_build)

    p_new = sub.add_parser("new", help="Create a runnable Y# project from a template")
    p_new.add_argument("name")
    p_new.add_argument("--template", choices=TEMPLATE_NAMES, default="cli")
    p_new.add_argument("--dir", help="Parent directory (default: current directory)")
    p_new.set_defaults(func=cmd_new)

    p_run = sub.add_parser("run", help="Compile and run a .ys file (incremental cache)")
    p_run.add_argument("file")
    p_run.add_argument("--release", action="store_true", help="Compile with /O2 instead of /Od")
    p_run.set_defaults(func=cmd_run)

    p_cache = sub.add_parser("cache", help="Inspect or clean .ysharp/cache/")
    p_cache.add_argument("action", choices=["status", "clean"])
    p_cache.add_argument("--json", action="store_true")
    p_cache.set_defaults(func=cmd_cache)

    p_fmt = sub.add_parser("format", help="Format .ys files (4-space indent, --check for CI)")
    p_fmt.add_argument("--check", action="store_true")
    p_fmt.add_argument("paths", nargs="+")
    p_fmt.set_defaults(func=cmd_format)

    p_lsp = sub.add_parser("lsp", help="Run the Y# stdio LSP server (Stages 1-5)")
    p_lsp.set_defaults(func=cmd_lsp)

    p_insp = sub.add_parser("inspect", help="List top-level declarations in a .ys file or directory")
    p_insp.add_argument("path")
    p_insp.add_argument("--pub-only", action="store_true")
    p_insp.add_argument("--json", action="store_true")
    p_insp.set_defaults(func=cmd_inspect)

    p_guide = sub.add_parser("ai-guide", help="Generate a compact AI_GUIDE.md quick reference")
    p_guide.add_argument("-o", "--output")
    p_guide.set_defaults(func=cmd_ai_guide)

    p_doc = sub.add_parser("doc", help="Extract /// doc comments as HTML/JSON or run doc tests")
    p_doc.add_argument("path")
    p_doc.add_argument("-o", "--output")
    p_doc.add_argument("--json", action="store_true")
    p_doc.add_argument("--test", action="store_true", help="Compile fenced code blocks in /// doc comments")
    p_doc.set_defaults(func=cmd_doc)

    p_test = sub.add_parser("test", help="Run the full Y# pass/fail test suite (or --doc)")
    p_test.add_argument("--json", action="store_true", help="Emit JSON results on stdout")
    p_test.add_argument("--filter", help="Only run tests whose path contains this text")
    p_test.add_argument("--doc", action="store_true", help="Run fenced code blocks in /// doc comments")
    p_test.add_argument("doc_path", nargs="?", default="stdlib")
    p_test.set_defaults(func=cmd_test)

    p_explain = sub.add_parser("explain", help="Explain a Y# error code (e.g. E0301)")
    p_explain.add_argument("code")
    p_explain.add_argument("--json", action="store_true")

    p_docidx = sub.add_parser("doc-index", help="Emit the /// doc-comment index as JSON")
    p_docidx.add_argument("paths", nargs="*", help="Files or directories (default: stdlib)")
    p_docidx.set_defaults(func=cmd_doc_index)

    p_mcp = sub.add_parser("mcp", help="Run the stdio MCP server for AI IDEs")
    p_mcp.set_defaults(func=cmd_mcp)
    p_explain.set_defaults(func=cmd_explain)

    p_cat = sub.add_parser("catalog-check", help="Verify all emitted error codes are in errors/catalog.toml")
    p_cat.add_argument("--verify-examples", action="store_true", help="Compile all catalog bad/good examples with ysc")
    p_cat.set_defaults(func=cmd_catalog_check)

    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
