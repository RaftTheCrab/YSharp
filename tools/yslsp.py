#!/usr/bin/env python3
"""Minimal Y# (YSharp) Language Server (Stage 1: diagnostics over stdio JSON-RPC)."""

from __future__ import annotations

import json
import subprocess
import sys
import tempfile
from pathlib import Path
from urllib.parse import unquote, urlparse

ROOT = Path(__file__).resolve().parent.parent
YSC = ROOT / "build" / "ysc.exe"


def uri_to_path(uri: str) -> Path:
    parsed = urlparse(uri)
    raw = unquote(parsed.path)
    if sys.platform == "win32" and raw.startswith("/") and len(raw) > 2 and raw[2] == ":":
        raw = raw[1:]
    return Path(raw)


def read_message() -> dict | None:
    headers: dict[str, str] = {}
    while True:
        line = sys.stdin.buffer.readline()
        if not line:
            return None
        text = line.decode("ascii", errors="replace").strip()
        if not text:
            break
        if ":" in text:
            k, v = text.split(":", 1)
            headers[k.strip().lower()] = v.strip()
    length = int(headers.get("content-length", "0"))
    if length <= 0:
        return None
    body = sys.stdin.buffer.read(length)
    return json.loads(body.decode("utf-8"))


def send_message(payload: dict) -> None:
    raw = json.dumps(payload).encode("utf-8")
    sys.stdout.buffer.write(f"Content-Length: {len(raw)}\r\n\r\n".encode("ascii"))
    sys.stdout.buffer.write(raw)
    sys.stdout.buffer.flush()


def check_document(uri: str, text: str) -> list[dict]:
    if not YSC.exists():
        return []
    path = uri_to_path(uri)
    with tempfile.TemporaryDirectory() as td:
        tmp_ys = Path(td) / (path.name or "buffer.ys")
        tmp_c = Path(td) / "out.c"
        tmp_ys.write_text(text, encoding="utf-8")
        r = subprocess.run(
            [str(YSC), str(tmp_ys), "-o", str(tmp_c), "--json"],
            cwd=ROOT,
            capture_output=True,
            text=True,
        )
    if not r.stdout.strip():
        return []
    try:
        data = json.loads(r.stdout)
    except json.JSONDecodeError:
        return []
    diags: list[dict] = []
    for d in data.get("diagnostics", []):
        line = max(0, int(d.get("line", 1)) - 1)
        col = max(0, int(d.get("column", 1)) - 1)
        diags.append(
            {
                "range": {
                    "start": {"line": line, "character": col},
                    "end": {"line": line, "character": col + 1},
                },
                "severity": 1,
                "code": d.get("code", ""),
                "source": "ysc",
                "message": d.get("message", ""),
            }
        )
    return diags


def publish_diagnostics(uri: str, text: str) -> None:
    send_message(
        {
            "jsonrpc": "2.0",
            "method": "textDocument/publishDiagnostics",
            "params": {"uri": uri, "diagnostics": check_document(uri, text)},
        }
    )


def main() -> int:
    buffers: dict[str, str] = {}
    while True:
        msg = read_message()
        if msg is None:
            return 0
        method = msg.get("method")
        msg_id = msg.get("id")
        params = msg.get("params") or {}

        if method == "initialize":
            send_message(
                {
                    "jsonrpc": "2.0",
                    "id": msg_id,
                    "result": {
                        "capabilities": {
                            "textDocumentSync": 1,
                        },
                        "serverInfo": {"name": "yslsp", "version": "0.1.0"},
                    },
                }
            )
        elif method == "textDocument/didOpen":
            td = params.get("textDocument", {})
            uri = td.get("uri", "")
            text = td.get("text", "")
            buffers[uri] = text
            publish_diagnostics(uri, text)
        elif method == "textDocument/didChange":
            td = params.get("textDocument", {})
            uri = td.get("uri", "")
            changes = params.get("contentChanges", [])
            if changes:
                buffers[uri] = changes[-1].get("text", "")
                publish_diagnostics(uri, buffers[uri])
        elif method == "textDocument/didSave":
            td = params.get("textDocument", {})
            uri = td.get("uri", "")
            if uri in buffers:
                publish_diagnostics(uri, buffers[uri])
        elif method == "textDocument/didClose":
            td = params.get("textDocument", {})
            uri = td.get("uri", "")
            buffers.pop(uri, None)
            send_message(
                {
                    "jsonrpc": "2.0",
                    "method": "textDocument/publishDiagnostics",
                    "params": {"uri": uri, "diagnostics": []},
                }
            )
        elif method == "shutdown":
            send_message({"jsonrpc": "2.0", "id": msg_id, "result": None})
        elif method == "exit":
            return 0


if __name__ == "__main__":
    raise SystemExit(main())
