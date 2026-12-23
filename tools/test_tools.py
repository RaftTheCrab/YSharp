#!/usr/bin/env python3
"""Smoke tests for Y# developer tooling (CLI, formatter, catalog, LSP, VS Code JSON)."""

import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
YSHARP = [sys.executable, str(ROOT / "tools" / "ysharp.py")]


def run(cmd: list[str], inp: bytes | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, cwd=ROOT, input=inp, capture_output=True)


def enc(obj: dict) -> bytes:
    body = json.dumps(obj).encode("utf-8")
    return f"Content-Length: {len(body)}\r\n\r\n".encode("ascii") + body


def test_catalog_and_explain() -> None:
    r = run(YSHARP + ["catalog-check"])
    assert r.returncode == 0, r.stderr.decode()
    assert b"Catalog OK" in r.stdout

    r = run(YSHARP + ["explain", "E0305"])
    assert r.returncode == 0
    assert b"S11" in r.stdout and b"spawn" in r.stdout


def test_format_check() -> None:
    r = run(YSHARP + ["format", "--check", "tests", "examples"])
    assert r.returncode == 0, r.stdout.decode()


def test_inspect() -> None:
    r = run(YSHARP + ["inspect", "examples/bench_app", "--pub-only", "--json"])
    assert r.returncode == 0, r.stderr.decode()
    data = json.loads(r.stdout.decode("utf-8"))
    names = {it["name"] for it in data["items"]}
    assert "compute_wave_checksum" in names


def test_lsp_stages_1_to_5() -> None:
    src = (
        "int bump(mut int x) {\n"
        "    x += 1;\n"
        "    return x;\n"
        "}\n"
        "int main() {\n"
        "    int v = 41;\n"
        "    return bump(mut v);\n"
        "}\n"
    )
    payload = (
        enc({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}})
        + enc({
            "jsonrpc": "2.0",
            "method": "textDocument/didOpen",
            "params": {"textDocument": {"uri": "file:///tmp/t.ys", "text": src}},
        })
        + enc({
            "jsonrpc": "2.0",
            "id": 2,
            "method": "textDocument/hover",
            "params": {"textDocument": {"uri": "file:///tmp/t.ys"}, "position": {"line": 6, "character": 12}},
        })
        + enc({
            "jsonrpc": "2.0",
            "id": 3,
            "method": "textDocument/definition",
            "params": {"textDocument": {"uri": "file:///tmp/t.ys"}, "position": {"line": 6, "character": 12}},
        })
        + enc({
            "jsonrpc": "2.0",
            "id": 4,
            "method": "textDocument/completion",
            "params": {"textDocument": {"uri": "file:///tmp/t.ys"}, "position": {"line": 6, "character": 14}},
        })
        + enc({
            "jsonrpc": "2.0",
            "id": 5,
            "method": "textDocument/references",
            "params": {"textDocument": {"uri": "file:///tmp/t.ys"}, "position": {"line": 6, "character": 12}},
        })
        + enc({
            "jsonrpc": "2.0",
            "id": 6,
            "method": "textDocument/rename",
            "params": {
                "textDocument": {"uri": "file:///tmp/t.ys"},
                "position": {"line": 6, "character": 12},
                "newName": "inc",
            },
        })
        + enc({
            "jsonrpc": "2.0",
            "id": 7,
            "method": "textDocument/inlayHint",
            "params": {"textDocument": {"uri": "file:///tmp/t.ys"}},
        })
        + enc({"jsonrpc": "2.0", "id": 8, "method": "shutdown", "params": None})
        + enc({"jsonrpc": "2.0", "method": "exit"})
    )
    r = run([sys.executable, str(ROOT / "tools" / "yslsp.py")], inp=payload)
    out = r.stdout.decode("utf-8", errors="replace")
    assert r.returncode == 0
    for needle in ("hoverProvider", "definitionProvider", "completionProvider",
                   "referencesProvider", "renameProvider", "inlayHintProvider",
                   "int bump(mut int x)", "inc", "borrow:"):
        assert needle in out, f"missing {needle!r} in LSP output"


def test_vscode_json() -> None:
    for rel in (
        "tools/vscode-ysharp/package.json",
        "tools/vscode-ysharp/language-configuration.json",
        "tools/vscode-ysharp/syntaxes/ysharp.tmLanguage.json",
    ):
        json.loads((ROOT / rel).read_text(encoding="utf-8"))


def main() -> int:
    tests = [
        test_catalog_and_explain,
        test_format_check,
        test_inspect,
        test_lsp_stages_1_to_5,
        test_vscode_json,
    ]
    for fn in tests:
        fn()
        print(f"[PASS] {fn.__name__}")
    print(f"\n{len(tests)} tooling checks passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
