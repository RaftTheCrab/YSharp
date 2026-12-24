#!/usr/bin/env python3
"""Y# stdio MCP server (Plan/15 §5): check/test/inspect/explain/format tools and resources."""

from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import ysharp  # noqa: E402

YSHARP = [sys.executable, str(ROOT / "tools" / "ysharp.py")]
SERVER_INFO = {"name": "ysharp", "version": "0.1.0"}
DEFAULT_PROTOCOL = "2024-11-05"

TOOLS = [
    {
        "name": "ys_check",
        "description": "Type- and safety-check a Y# source file. Returns diagnostics JSON.",
        "inputSchema": {
            "type": "object",
            "properties": {"file": {"type": "string", "description": "Path to a .ys file"}},
            "required": ["file"],
        },
    },
    {
        "name": "ys_test",
        "description": "Run the Y# pass/fail test suite (optionally filtered by path substring) and return JSON results.",
        "inputSchema": {
            "type": "object",
            "properties": {"filter": {"type": "string", "description": "Only run tests whose path contains this text"}},
        },
    },
    {
        "name": "ys_inspect",
        "description": "List top-level declarations with signatures and line numbers for a Y# file or directory.",
        "inputSchema": {
            "type": "object",
            "properties": {"module": {"type": "string", "description": "Path to a .ys file or directory"}},
            "required": ["module"],
        },
    },
    {
        "name": "ys_explain",
        "description": "Explain a Y# error code from errors/catalog.toml.",
        "inputSchema": {
            "type": "object",
            "properties": {"code": {"type": "string", "description": "Error code such as E0301"}},
            "required": ["code"],
        },
    },
    {
        "name": "ys_format",
        "description": "Format a Y# file or directory (default: current directory) with the canonical style.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "file": {"type": "string", "description": "Path to a .ys file or directory (default: current directory)"}
            },
        },
    },
]
TOOL_NAMES = {t["name"] for t in TOOLS}

RESOURCES = [
    {
        "uri": "ysharp://ai-guide",
        "name": "Y# AI Quick Guide",
        "description": "Compact language and error reference for AI agents",
        "mimeType": "text/markdown",
    },
    {
        "uri": "ysharp://doc-index",
        "name": "Y# Doc Index",
        "description": "JSON index of /// doc comments in stdlib/",
        "mimeType": "application/json",
    },
]


class RpcError(Exception):
    def __init__(self, code: int, message: str):
        super().__init__(message)
        self.code = code
        self.message = message


def _text_result(text: str, is_error: bool = False) -> dict:
    return {"content": [{"type": "text", "text": text}], "isError": is_error}


def _run_ysharp(args: list[str]) -> subprocess.CompletedProcess:
    return subprocess.run(YSHARP + args, cwd=ROOT, capture_output=True, text=True)


def _resolve(raw: str) -> Path:
    return Path(raw).expanduser().resolve()


def _require(args: dict, key: str) -> str:
    value = args.get(key)
    if not isinstance(value, str) or not value.strip():
        raise ValueError(f"missing required argument: {key}")
    return value


def _combined(r: subprocess.CompletedProcess) -> str:
    text = (r.stdout or "").strip()
    err = (r.stderr or "").strip()
    if text and err:
        return text + "\n" + err
    return text or err


def call_tool(name: str, args: dict) -> dict:
    if name == "ys_check":
        path = _resolve(_require(args, "file"))
        if not path.exists():
            return _text_result(f"file not found: {path}", True)
        r = _run_ysharp(["check", str(path), "--json"])
        return _text_result(_combined(r), r.returncode != 0)

    if name == "ys_test":
        cmd = ["test", "--json"]
        filt = args.get("filter")
        if isinstance(filt, str) and filt.strip():
            cmd.extend(["--filter", filt])
        r = _run_ysharp(cmd)
        text = (r.stdout or "").strip() or (r.stderr or "").strip()
        return _text_result(text, r.returncode != 0)

    if name == "ys_inspect":
        path = _resolve(_require(args, "module"))
        if not path.exists():
            return _text_result(f"path not found: {path}", True)
        r = _run_ysharp(["inspect", str(path), "--json"])
        return _text_result(_combined(r), r.returncode != 0)

    if name == "ys_explain":
        code = _require(args, "code").strip().upper()
        r = _run_ysharp(["explain", code, "--json"])
        return _text_result(_combined(r), r.returncode != 0)

    if name == "ys_format":
        raw = args.get("file")
        target = _resolve(raw) if isinstance(raw, str) and raw.strip() else Path.cwd()
        if not target.exists():
            return _text_result(f"path not found: {target}", True)
        r = _run_ysharp(["format", str(target)])
        return _text_result(_combined(r) or "no files changed", r.returncode != 0)

    raise RpcError(-32602, f"unknown tool: {name}")


def read_resource(uri: str) -> dict:
    if uri == "ysharp://ai-guide":
        text = ysharp.ai_guide_text()
        mime = "text/markdown"
    elif uri == "ysharp://doc-index":
        text = ysharp.doc_index_json([str(ROOT / "stdlib")])
        mime = "application/json"
    else:
        raise RpcError(-32602, f"unknown resource: {uri}")
    return {"contents": [{"uri": uri, "mimeType": mime, "text": text}]}


def handle_request(msg: dict) -> dict:
    method = msg.get("method")
    params = msg.get("params") or {}

    if method == "initialize":
        return {
            "protocolVersion": params.get("protocolVersion") or DEFAULT_PROTOCOL,
            "capabilities": {"tools": {"listChanged": False}, "resources": {}},
            "serverInfo": SERVER_INFO,
        }
    if method == "ping":
        return {}
    if method == "tools/list":
        return {"tools": TOOLS}
    if method == "tools/call":
        name = params.get("name")
        if name not in TOOL_NAMES:
            raise RpcError(-32602, f"unknown tool: {name}")
        arguments = params.get("arguments") or {}
        if not isinstance(arguments, dict):
            raise RpcError(-32602, "arguments must be an object")
        try:
            return call_tool(name, arguments)
        except ValueError as exc:
            return _text_result(str(exc), True)
    if method == "resources/list":
        return {"resources": RESOURCES}
    if method == "resources/read":
        uri = params.get("uri")
        if not isinstance(uri, str) or not uri:
            raise RpcError(-32602, "missing required argument: uri")
        return read_resource(uri)
    raise RpcError(-32601, f"method not found: {method}")


def read_message(stream):
    while True:
        line = stream.readline()
        if not line:
            return None, False
        stripped = line.strip()
        if not stripped:
            continue
        if stripped.lower().startswith(b"content-length:"):
            try:
                length = int(stripped.split(b":", 1)[1].strip())
            except ValueError as exc:
                raise json.JSONDecodeError("invalid Content-Length", "", 0) from exc
            while True:
                header = stream.readline()
                if header in (b"\r\n", b"\n", b""):
                    break
            body = stream.read(length)
            if len(body) < length:
                return None, True
            return json.loads(body.decode("utf-8")), True
        return json.loads(stripped.decode("utf-8")), False


def send_message(stream, obj: dict, framed: bool) -> None:
    raw = json.dumps(obj, ensure_ascii=False)
    if framed:
        data = raw.encode("utf-8")
        stream.write(f"Content-Length: {len(data)}\r\n\r\n".encode("ascii") + data)
    else:
        stream.write((raw + "\n").encode("utf-8"))
    stream.flush()


def main() -> int:
    inp = sys.stdin.buffer
    out = sys.stdout.buffer
    while True:
        try:
            msg, framed = read_message(inp)
        except json.JSONDecodeError as exc:
            send_message(out, {"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": f"parse error: {exc}"}}, False)
            continue
        if msg is None:
            break
        if not isinstance(msg, dict) or "id" not in msg:
            continue
        rid = msg.get("id")
        try:
            result = handle_request(msg)
            send_message(out, {"jsonrpc": "2.0", "id": rid, "result": result}, framed)
        except RpcError as exc:
            send_message(out, {"jsonrpc": "2.0", "id": rid, "error": {"code": exc.code, "message": exc.message}}, framed)
        except Exception as exc:  # keep the server alive on unexpected failures
            send_message(out, {"jsonrpc": "2.0", "id": rid, "error": {"code": -32603, "message": str(exc)}}, framed)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
