#!/usr/bin/env python3
"""Minimal Y# (YSharp) Language Server (Stage 1: diagnostics over stdio JSON-RPC)."""

from __future__ import annotations

import json
import re
import subprocess
import sys
from pathlib import Path
from urllib.parse import unquote, urlparse

from build_cache import scratch_dir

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
    with scratch_dir(ROOT / "build") as tmp:
        tmp_ys = tmp / (path.name or "buffer.ys")
        tmp_c = tmp / "out.c"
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


def word_at(text: str, line_idx: int, col_idx: int) -> str:
    lines = text.splitlines()
    if line_idx < 0 or line_idx >= len(lines):
        return ""
    line = lines[line_idx]
    if not line:
        return ""
    col = max(0, min(col_idx, len(line) - 1))
    if not (line[col].isalnum() or line[col] == "_"):
        if col > 0 and (line[col - 1].isalnum() or line[col - 1] == "_"):
            col -= 1
        else:
            return ""
    start = col
    while start > 0 and (line[start - 1].isalnum() or line[start - 1] == "_"):
        start -= 1
    end = col + 1
    while end < len(line) and (line[end].isalnum() or line[end] == "_"):
        end += 1
    return line[start:end]


DECL_RE = re.compile(
    r"^\s*(?:pub\s+)?(?:copy\s+)?(?:const\s+)?"
    r"(?:struct|enum|interface|[\w<>,?!]+(?:\s*!\s*[\w<>,?]+)?)\s+"
    r"([A-Za-z_]\w*)\b"
)


def index_symbols(text: str) -> dict[str, tuple[int, int, str]]:
    """Map identifier -> (0-based line, 0-based col, declaration line text)."""
    syms: dict[str, tuple[int, int, str]] = {}
    for idx, line in enumerate(text.splitlines()):
        m = DECL_RE.match(line)
        if m:
            name = m.group(1)
            if name not in syms:
                syms[name] = (idx, m.start(1), line.strip())
    return syms


KEYWORDS = [
    "const", "copy", "struct", "enum", "interface", "impl", "for", "in",
    "while", "if", "else", "match", "return", "fail", "try", "break",
    "continue", "mut", "take", "unsafe", "ptr", "pub", "import", "spawn",
    "true", "false", "none", "int", "int8", "int16", "int32", "int64",
    "uint8", "uint16", "uint32", "uint64", "usize", "float", "float32",
    "float64", "bool", "string", "void", "Arena", "List", "Task", "Channel",
]


def find_references(uri: str, text: str, sym: str) -> list[dict]:
    if not sym:
        return []
    pat = re.compile(rf"\b{re.escape(sym)}\b")
    refs: list[dict] = []
    for line_idx, line in enumerate(text.splitlines()):
        for m in pat.finditer(line):
            refs.append(
                {
                    "uri": uri,
                    "range": {
                        "start": {"line": line_idx, "character": m.start()},
                        "end": {"line": line_idx, "character": m.end()},
                    },
                }
            )
    return refs


def compute_inlay_hints(text: str) -> list[dict]:
    """Emit simple parameter-mode hints for `mut`/`take` call arguments."""
    hints: list[dict] = []
    for line_idx, line in enumerate(text.splitlines()):
        for m in re.finditer(r"\b(mut|take)\s+([A-Za-z_]\w*)", line):
            hints.append(
                {
                    "position": {"line": line_idx, "character": m.start(1)},
                    "label": "borrow:" if m.group(1) == "mut" else "move:",
                    "kind": 2,
                    "paddingRight": True,
                }
            )
    return hints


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
                            "hoverProvider": True,
                            "definitionProvider": True,
                            "completionProvider": {"triggerCharacters": ["."]},
                            "referencesProvider": True,
                            "renameProvider": True,
                            "inlayHintProvider": True,
                        },
                        "serverInfo": {"name": "yslsp", "version": "0.4.0"},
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
        elif method == "textDocument/hover":
            td = params.get("textDocument", {})
            uri = td.get("uri", "")
            pos = params.get("position", {})
            text = buffers.get(uri, "")
            sym = word_at(text, int(pos.get("line", 0)), int(pos.get("character", 0)))
            info = index_symbols(text).get(sym)
            if info:
                send_message(
                    {
                        "jsonrpc": "2.0",
                        "id": msg_id,
                        "result": {"contents": {"kind": "markdown", "value": f"```ysharp\n{info[2]}\n```"}},
                    }
                )
            else:
                send_message({"jsonrpc": "2.0", "id": msg_id, "result": None})
        elif method == "textDocument/definition":
            td = params.get("textDocument", {})
            uri = td.get("uri", "")
            pos = params.get("position", {})
            text = buffers.get(uri, "")
            sym = word_at(text, int(pos.get("line", 0)), int(pos.get("character", 0)))
            info = index_symbols(text).get(sym)
            if info:
                send_message(
                    {
                        "jsonrpc": "2.0",
                        "id": msg_id,
                        "result": {
                            "uri": uri,
                            "range": {
                                "start": {"line": info[0], "character": info[1]},
                                "end": {"line": info[0], "character": info[1] + len(sym)},
                            },
                        },
                    }
                )
            else:
                send_message({"jsonrpc": "2.0", "id": msg_id, "result": None})
        elif method == "textDocument/completion":
            td = params.get("textDocument", {})
            uri = td.get("uri", "")
            pos = params.get("position", {})
            text = buffers.get(uri, "")
            prefix = word_at(text, int(pos.get("line", 0)), max(0, int(pos.get("character", 0)) - 1))
            items: list[dict] = []
            seen: set[str] = set()
            for name, (_, _, decl) in index_symbols(text).items():
                if not prefix or name.startswith(prefix):
                    items.append({"label": name, "kind": 6, "detail": decl})
                    seen.add(name)
            for kw in KEYWORDS:
                if kw not in seen and (not prefix or kw.startswith(prefix)):
                    items.append({"label": kw, "kind": 14})
            send_message({"jsonrpc": "2.0", "id": msg_id, "result": items})
        elif method == "textDocument/references":
            td = params.get("textDocument", {})
            uri = td.get("uri", "")
            pos = params.get("position", {})
            text = buffers.get(uri, "")
            sym = word_at(text, int(pos.get("line", 0)), int(pos.get("character", 0)))
            send_message({"jsonrpc": "2.0", "id": msg_id, "result": find_references(uri, text, sym)})
        elif method == "textDocument/rename":
            td = params.get("textDocument", {})
            uri = td.get("uri", "")
            pos = params.get("position", {})
            new_name = params.get("newName", "")
            text = buffers.get(uri, "")
            sym = word_at(text, int(pos.get("line", 0)), int(pos.get("character", 0)))
            refs = find_references(uri, text, sym)
            edits = [{"range": r["range"], "newText": new_name} for r in refs]
            send_message({"jsonrpc": "2.0", "id": msg_id, "result": {"changes": {uri: edits}}})
        elif method == "textDocument/inlayHint":
            td = params.get("textDocument", {})
            uri = td.get("uri", "")
            text = buffers.get(uri, "")
            send_message({"jsonrpc": "2.0", "id": msg_id, "result": compute_inlay_hints(text)})
        elif method == "shutdown":
            send_message({"jsonrpc": "2.0", "id": msg_id, "result": None})
        elif method == "exit":
            return 0


if __name__ == "__main__":
    raise SystemExit(main())
