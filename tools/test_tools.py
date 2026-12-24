#!/usr/bin/env python3
"""Smoke tests for Y# developer tooling (CLI, formatter, catalog, LSP, VS Code JSON)."""

import json
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import build_cache  # noqa: E402
YSHARP = [sys.executable, str(ROOT / "tools" / "ysharp.py")]


def run(cmd: list[str], inp: bytes | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, cwd=ROOT, input=inp, capture_output=True)


def enc(obj: dict) -> bytes:
    body = json.dumps(obj).encode("utf-8")
    return f"Content-Length: {len(body)}\r\n\r\n".encode("ascii") + body


def test_catalog_and_explain() -> None:
    r = run(YSHARP + ["catalog-check", "--verify-examples"])
    assert r.returncode == 0, r.stderr.decode()
    assert b"Catalog OK" in r.stdout

    r = run(YSHARP + ["explain", "E0305"])
    assert r.returncode == 0
    assert b"S11" in r.stdout and b"spawn" in r.stdout and b"Bad:" in r.stdout and b"Good:" in r.stdout


def test_format_check() -> None:
    r = run(YSHARP + ["format", "--check", "tests", "examples", "stdlib"])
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


def test_build_cache_and_gc() -> None:
    src_a = (
        "int helper(int x) { return x + 1; }\n"
        "pub int add(int a, int b) {\n"
        "    return helper(a) + b;\n"
        "}\n"
    )
    src_b = (
        "int helper(int x) { return x + 2; }\n"
        "pub int add(int a, int b) {\n"
        "    // body changed, pub signature unchanged\n"
        "    return a + b;\n"
        "}\n"
    )
    src_c = (
        "pub int add(int a, int b, int c) {\n"
        "    return a + b + c;\n"
        "}\n"
    )
    assert build_cache.extract_pub_interface(src_a) == build_cache.extract_pub_interface(src_b)
    assert build_cache.extract_pub_interface(src_a) != build_cache.extract_pub_interface(src_c)

    with build_cache.scratch_dir(ROOT / "build") as tmp:
        cache_dir = tmp / "cache"
        cache = build_cache.BuildCache(tmp, cache_dir=cache_dir)
        cfg = build_cache.CacheConfig(max_mb=0.001, max_age_days=14, auto_clean=True)

        # Atomic write leaves no .tmp file.
        live_src = tmp / "live.ys"
        live_src.write_text("int main() { return 0; }\n", encoding="utf-8")
        out_live = cache_dir / "live.c"
        build_cache.atomic_write_text(out_live, "int main(void){return 0;}")
        assert out_live.exists() and not out_live.with_name("live.c.tmp").exists()
        cache.mark_built("u:live", "h1", live_src, [out_live], "v1")
        assert cache.is_up_to_date("u:live", "h1")
        assert not cache.is_up_to_date("u:live", "h2")

        # Dead source, old version, expired, and orphan files.
        dead_src = tmp / "gone.ys"
        out_dead = cache_dir / "dead.c"
        build_cache.atomic_write_text(out_dead, "dead")
        cache.mark_built("u:dead", "h", dead_src, [out_dead], "v1")

        out_oldv = cache_dir / "oldv.c"
        build_cache.atomic_write_text(out_oldv, "oldv")
        cache.mark_built("u:oldv", "h", live_src, [out_oldv], "v0")

        out_exp = cache_dir / "exp.c"
        build_cache.atomic_write_text(out_exp, "exp")
        cache.mark_built("u:exp", "h", live_src, [out_exp], "v1")
        cache.data["entries"]["u:exp"]["last_used_at"] = time.time() - 30 * 86400

        orphan = cache_dir / "leftover.tmp"
        orphan.write_text("tmp", encoding="utf-8")

        # Failure-safe guard skips GC.
        cache.set_build_failed(True)
        gc_skip = cache.auto_gc("v1", cfg)
        assert gc_skip["skipped"] is True and orphan.exists() and out_dead.exists()

        # Successful build runs GC and sweeps all four categories.
        cache.set_build_failed(False)
        gc = cache.auto_gc("v1", cfg)
        assert gc["skipped"] is False
        assert gc["removed_dead"] == 1
        assert gc["removed_version"] == 1
        assert gc["removed_expired"] == 1
        assert gc["removed_orphans"] == 1
        assert not orphan.exists() and not out_dead.exists() and not out_oldv.exists() and not out_exp.exists()
        assert out_live.exists()

        # LRU eviction enforces size cap.
        big_a = cache_dir / "big_a.obj"
        big_b = cache_dir / "big_b.obj"
        build_cache.atomic_write_bytes(big_a, b"x" * 1500)
        build_cache.atomic_write_bytes(big_b, b"y" * 1500)
        cache.mark_built("u:big_a", "h", live_src, [big_a], "v1")
        cache.data["entries"]["u:big_a"]["last_used_at"] = 1000.0
        cache.mark_built("u:big_b", "h", live_src, [big_b], "v1")
        cache.data["entries"]["u:big_b"]["last_used_at"] = 2000.0
        gc_lru = cache.auto_gc("v1", cfg, now=2001.0)
        assert gc_lru["removed_lru"] >= 1
        assert not big_a.exists()

    # End-to-end incremental build test on examples/shapes_demo/main.ys.
    run(YSHARP + ["cache", "clean"])
    r1 = run(YSHARP + ["build", "examples/shapes_demo/main.ys", "--json"])
    assert r1.returncode == 0, r1.stdout.decode() + r1.stderr.decode()
    d1 = json.loads(r1.stdout.decode("utf-8"))
    assert d1["ok"] and len(d1["rebuilt_units"]) > 0 and d1["failed_unit"] is None

    r2 = run(YSHARP + ["build", "examples/shapes_demo/main.ys", "--json"])
    assert r2.returncode == 0, r2.stdout.decode() + r2.stderr.decode()
    d2 = json.loads(r2.stdout.decode("utf-8"))
    assert d2["ok"] and d2["rebuilt_units"] == [] and len(d2["reused_units"]) == len(d1["rebuilt_units"])

    rs = run(YSHARP + ["cache", "status", "--json"])
    assert rs.returncode == 0
    ds = json.loads(rs.stdout.decode("utf-8"))
    assert ds["unit_count"] == len(d1["rebuilt_units"]) and ds["last_build_failed"] is False


def test_doc_tool() -> None:
    with build_cache.scratch_dir(ROOT / "build") as tmp:
        sample = tmp / "sample.ys"
        sample.write_text(
            "/// Adds two ints.\n"
            "/// ```ys\n"
            "/// int main() { return 1 + 2; }\n"
            "/// ```\n"
            "pub int add(int a, int b) {\n"
            "    return a + b;\n"
            "}\n",
            encoding="utf-8",
        )
        rj = run(YSHARP + ["doc", str(sample), "--json"])
        assert rj.returncode == 0, rj.stderr.decode()
        data = json.loads(rj.stdout.decode("utf-8"))
        assert len(data["items"]) == 1
        assert data["items"][0]["name"] == "add"
        assert "Adds two ints." in data["items"][0]["doc"]
        assert len(data["items"][0]["examples"]) == 1

        rh = run(YSHARP + ["doc", str(sample)])
        assert rh.returncode == 0
        assert b"Adds two ints." in rh.stdout and b"pub int add" in rh.stdout

        rt = run(YSHARP + ["doc", str(sample), "--test"])
        assert rt.returncode == 0, rt.stdout.decode() + rt.stderr.decode()
        assert b"1 doc test(s) passed, 0 failed" in rt.stdout

    rs = run(YSHARP + ["doc", "stdlib", "--json"])
    assert rs.returncode == 0
    sdata = json.loads(rs.stdout.decode("utf-8"))
    assert any(it["name"] == "vec3_add" for it in sdata["items"])


def test_new_project() -> None:
    with build_cache.scratch_dir(ROOT / "build") as tmp:
        for template, expect in (("cli", b"Hello from demo_cli!"), ("window", b"1920"), ("game2d", b"1.5")):
            name = f"demo_{template}"
            r = run(YSHARP + ["new", name, "--template", template, "--dir", str(tmp)])
            assert r.returncode == 0, r.stderr.decode()
            proj = tmp / name
            assert (proj / "project.ysp").exists()
            assert (proj / "AI_GUIDE.md").exists()
            assert (proj / "src" / "main.ys").exists()
            rr = run(YSHARP + ["run", str(proj / "src" / "main.ys")])
            assert rr.returncode == 0, rr.stdout.decode() + rr.stderr.decode()
            assert expect in rr.stdout
        dup = run(YSHARP + ["new", "demo_cli", "--dir", str(tmp)])
        assert dup.returncode != 0


def test_mcp_server() -> None:
    proc = subprocess.Popen(YSHARP + ["mcp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    assert proc.stdin is not None and proc.stdout is not None

    def rpc(obj: dict) -> dict:
        proc.stdin.write(json.dumps(obj) + "\n")
        proc.stdin.flush()
        line = proc.stdout.readline()
        assert line, "MCP server closed stdout"
        return json.loads(line)

    try:
        init = rpc({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2024-11-05"}})
        assert init["result"]["serverInfo"]["name"] == "ysharp"
        tools = rpc({"jsonrpc": "2.0", "id": 2, "method": "tools/list"})
        names = {t["name"] for t in tools["result"]["tools"]}
        assert {"ys_check", "ys_test", "ys_inspect", "ys_explain", "ys_format"} <= names

        r = rpc({"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {"name": "ys_explain", "arguments": {"code": "E0301"}}})
        assert not r["result"]["isError"]
        assert json.loads(r["result"]["content"][0]["text"])["code"] == "E0301"

        with build_cache.scratch_dir(ROOT / "build") as tmp:
            ok = tmp / "ok.ys"
            ok.write_text("int main() {\n    return 0;\n}\n", encoding="utf-8")
            r = rpc({"jsonrpc": "2.0", "id": 4, "method": "tools/call", "params": {"name": "ys_check", "arguments": {"file": str(ok)}}})
            assert not r["result"]["isError"]
            assert json.loads(r["result"]["content"][0]["text"])["status"] == "ok"

        r = rpc({"jsonrpc": "2.0", "id": 5, "method": "tools/call", "params": {"name": "ys_test", "arguments": {"filter": "41_interface_self"}}})
        data = json.loads(r["result"]["content"][0]["text"])
        assert data["passed"] == 1 and data["failed"] == 0

        res = rpc({"jsonrpc": "2.0", "id": 6, "method": "resources/read", "params": {"uri": "ysharp://ai-guide"}})
        assert "Y# (YSharp) AI Quick Guide" in res["result"]["contents"][0]["text"]
        bad = rpc({"jsonrpc": "2.0", "id": 7, "method": "no/such/method"})
        assert bad["error"]["code"] == -32601
    finally:
        proc.stdin.close()
        proc.wait(timeout=20)


def main() -> int:
    tests = [
        test_catalog_and_explain,
        test_format_check,
        test_inspect,
        test_lsp_stages_1_to_5,
        test_vscode_json,
        test_build_cache_and_gc,
        test_doc_tool,
        test_new_project,
        test_mcp_server,
    ]
    for fn in tests:
        fn()
        print(f"[PASS] {fn.__name__}")
    print(f"\n{len(tests)} tooling checks passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
