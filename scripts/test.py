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


def run_pass_tests():
    passed = 0
    failed = 0
    pass_dir = ROOT / "tests" / "pass"
    for ys in sorted(pass_dir.glob("*.ys")):
        expected_exit, _ = parse_header(ys)
        if expected_exit is None:
            continue

        rel = ys.relative_to(ROOT)
        out_c = BUILD / f"{ys.stem}.c"
        out_obj = BUILD / f"{ys.stem}.obj"
        out_exe = BUILD / f"{ys.stem}.exe"

        r = subprocess.run([str(YSC), str(rel), "-o", str(out_c)], cwd=ROOT, capture_output=True, text=True)
        if r.returncode != 0:
            print(f"[FAIL] {rel}: ysc failed\n{r.stderr}")
            failed += 1
            continue

        cmd = f'call "{VCVARS}" >nul && cl /nologo /std:c17 /W4 /I "{ROOT / "runtime" / "include"}" /I "{pass_dir}" "{out_c}" /Fo:"{out_obj}" /Fe:"{out_exe}"'
        r = subprocess.run(cmd, shell=True, cwd=ROOT, capture_output=True, text=True)
        if r.returncode != 0:
            print(f"[FAIL] {rel}: cl failed\n{r.stdout}{r.stderr}")
            failed += 1
            continue

        r = subprocess.run([str(out_exe)], cwd=ROOT)
        if r.returncode == expected_exit:
            print(f"[PASS] {rel} (exit {r.returncode})")
            passed += 1
        else:
            print(f"[FAIL] {rel}: expected exit {expected_exit}, got {r.returncode}")
            failed += 1
    return passed, failed


def run_fail_tests():
    passed = 0
    failed = 0
    fail_dir = ROOT / "tests" / "fail"
    for ys in sorted(fail_dir.glob("*.ys")):
        _, expected_err = parse_header(ys)
        if expected_err is None:
            continue

        rel = ys.relative_to(ROOT)
        out_c = BUILD / f"{ys.stem}.fail.c"
        r = subprocess.run(
            [str(YSC), str(rel), "-o", str(out_c), "--json"],
            cwd=ROOT,
            capture_output=True,
            text=True,
        )
        if r.returncode == 0:
            print(f"[FAIL] {rel}: expected error {expected_err}, but compiled")
            failed += 1
            continue

        try:
            data = json.loads(r.stdout)
        except json.JSONDecodeError:
            print(f"[FAIL] {rel}: invalid json output:\n{r.stdout}")
            failed += 1
            continue

        codes = [d.get("code") for d in data.get("diagnostics", [])]
        if expected_err in codes:
            print(f"[PASS] {rel} (error {expected_err})")
            passed += 1
        else:
            print(f"[FAIL] {rel}: expected {expected_err}, got {codes}")
            failed += 1
    return passed, failed


def main():
    if not YSC.exists():
        print("build/ysc.exe not found; run scripts/build.bat first", file=sys.stderr)
        return 1
    p1, f1 = run_pass_tests()
    p2, f2 = run_fail_tests()
    total_p = p1 + p2
    total_f = f1 + f2
    print(f"\n{total_p} passed, {total_f} failed")
    return 0 if total_f == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
