import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
YSC = BUILD / "ysc.exe"
VCVARS = r"C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat"


def parse_header(path: Path):
    text = path.read_text(encoding="utf-8")
    exit_m = re.search(r"^//\s*expect_exit:\s*(\d+)", text, re.M)
    err_m = re.search(r"^//\s*expect_error:\s*(E\d+)", text, re.M)
    return (
        int(exit_m.group(1)) if exit_m else None,
        err_m.group(1) if err_m else None,
    )


def matches(rel: Path, pattern: str | None) -> bool:
    return not pattern or pattern.lower() in rel.as_posix().lower()


def run_pass_tests(pattern: str | None = None, results: list | None = None, log=print):
    passed = 0
    failed = 0
    pass_dir = ROOT / "tests" / "pass"
    for ys in sorted(pass_dir.glob("*.ys")):
        expected_exit, _ = parse_header(ys)
        if expected_exit is None:
            continue
        rel = ys.relative_to(ROOT)
        if not matches(rel, pattern):
            continue

        out_c = BUILD / f"{ys.stem}.c"
        out_obj = BUILD / f"{ys.stem}.obj"
        out_exe = BUILD / f"{ys.stem}.exe"

        r = subprocess.run([str(YSC), str(rel), "-o", str(out_c)], cwd=ROOT, capture_output=True, text=True)
        if r.returncode != 0:
            log(f"[FAIL] {rel}: ysc failed\n{r.stderr}")
            failed += 1
            if results is not None:
                results.append({"name": rel.as_posix(), "kind": "pass", "passed": False, "detail": "ysc failed"})
            continue

        cmd = f'call "{VCVARS}" >nul && cl /nologo /std:c17 /W4 /I "{ROOT / "runtime" / "include"}" /I "{pass_dir}" "{out_c}" /Fo:"{out_obj}" /Fe:"{out_exe}"'
        r = subprocess.run(cmd, shell=True, cwd=ROOT, capture_output=True, text=True)
        if r.returncode != 0:
            log(f"[FAIL] {rel}: cl failed\n{r.stdout}{r.stderr}")
            failed += 1
            if results is not None:
                results.append({"name": rel.as_posix(), "kind": "pass", "passed": False, "detail": "cl failed"})
            continue

        r = subprocess.run([str(out_exe)], cwd=ROOT)
        if r.returncode == expected_exit:
            log(f"[PASS] {rel} (exit {r.returncode})")
            passed += 1
            ok = True
        else:
            log(f"[FAIL] {rel}: expected exit {expected_exit}, got {r.returncode}")
            failed += 1
            ok = False
        if results is not None:
            results.append(
                {
                    "name": rel.as_posix(),
                    "kind": "pass",
                    "passed": ok,
                    "expected_exit": expected_exit,
                    "exit": r.returncode,
                }
            )
    return passed, failed


def run_fail_tests(pattern: str | None = None, results: list | None = None, log=print):
    passed = 0
    failed = 0
    fail_dir = ROOT / "tests" / "fail"
    for ys in sorted(fail_dir.glob("*.ys")):
        _, expected_err = parse_header(ys)
        if expected_err is None:
            continue
        rel = ys.relative_to(ROOT)
        if not matches(rel, pattern):
            continue

        out_c = BUILD / f"{ys.stem}.fail.c"
        r = subprocess.run(
            [str(YSC), str(rel), "-o", str(out_c), "--json"],
            cwd=ROOT,
            capture_output=True,
            text=True,
        )
        if r.returncode == 0:
            log(f"[FAIL] {rel}: expected error {expected_err}, but compiled")
            failed += 1
            if results is not None:
                results.append(
                    {
                        "name": rel.as_posix(),
                        "kind": "fail",
                        "passed": False,
                        "expected_error": expected_err,
                        "codes": [],
                    }
                )
            continue

        try:
            data = json.loads(r.stdout)
        except json.JSONDecodeError:
            log(f"[FAIL] {rel}: invalid json output:\n{r.stdout}")
            failed += 1
            if results is not None:
                results.append(
                    {
                        "name": rel.as_posix(),
                        "kind": "fail",
                        "passed": False,
                        "expected_error": expected_err,
                        "detail": "invalid json output",
                    }
                )
            continue

        codes = [d.get("code") for d in data.get("diagnostics", [])]
        if expected_err in codes:
            log(f"[PASS] {rel} (error {expected_err})")
            passed += 1
            ok = True
        else:
            log(f"[FAIL] {rel}: expected {expected_err}, got {codes}")
            failed += 1
            ok = False
        if results is not None:
            results.append(
                {
                    "name": rel.as_posix(),
                    "kind": "fail",
                    "passed": ok,
                    "expected_error": expected_err,
                    "codes": codes,
                }
            )
    return passed, failed


def main(argv=None):
    parser = argparse.ArgumentParser(description="Run the Y# pass/fail test suite")
    parser.add_argument("--json", action="store_true", help="Emit per-test JSON results on stdout")
    parser.add_argument("--filter", help="Only run tests whose path contains this text")
    args = parser.parse_args(argv)

    if not YSC.exists():
        print("build/ysc.exe not found; run scripts/build.bat first", file=sys.stderr)
        return 1
    log = (lambda msg: print(msg, file=sys.stderr)) if args.json else print
    results: list[dict] = []
    p1, f1 = run_pass_tests(args.filter, results, log)
    p2, f2 = run_fail_tests(args.filter, results, log)
    total_p = p1 + p2
    total_f = f1 + f2
    if args.json:
        print(json.dumps({"passed": total_p, "failed": total_f, "results": results}, indent=2))
    else:
        print(f"\n{total_p} passed, {total_f} failed")
    return 0 if total_f == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
