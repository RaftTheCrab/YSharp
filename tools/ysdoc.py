#!/usr/bin/env python3
"""Y# (YSharp) doc-comment extractor, HTML/JSON renderer, and doc-test runner (Plan/21 §6)."""

from __future__ import annotations

import html
import json
import re
import subprocess
import tempfile
from dataclasses import asdict, dataclass, field
from pathlib import Path

_DECL_RE = re.compile(
    r"^(pub\s+)(?:copy\s+)?(?:const\s+)?"
    r"(struct|enum|interface|[\w<>,?!.]+(?:\s*!\s*[\w<>,?.]+)?)\s+"
    r"([A-Za-z_]\w*)\b"
)
_FENCE_RE = re.compile(r"```(?:ys|ysharp)?\s*\n(.*?)```", re.S)


@dataclass
class DocItem:
    file: str
    line: int
    kind: str
    name: str
    signature: str
    doc: str
    examples: list[str] = field(default_factory=list)


def _display_path(path: Path, root: Path) -> str:
    try:
        return path.resolve().relative_to(root.resolve()).as_posix()
    except ValueError:
        return path.as_posix()


def extract_docs_from_file(path: Path, root: Path) -> list[DocItem]:
    items: list[DocItem] = []
    doc_lines: list[str] = []
    rel = _display_path(path, root)
    for idx, line in enumerate(path.read_text(encoding="utf-8").splitlines(), start=1):
        stripped = line.strip()
        if stripped.startswith("///"):
            text = stripped[3:]
            if text.startswith(" "):
                text = text[1:]
            doc_lines.append(text)
            continue
        if not stripped:
            continue
        if line.startswith((" ", "\t")):
            doc_lines.clear()
            continue
        m = _DECL_RE.match(line)
        if m:
            doc_text = "\n".join(doc_lines).strip()
            examples = [ex.strip() + "\n" for ex in _FENCE_RE.findall(doc_text)]
            sig = line.strip().rstrip("{").strip()
            raw_kind = m.group(2)
            kind = raw_kind if raw_kind in {"struct", "enum", "interface"} else ("const" if "const " in line else "fn")
            items.append(
                DocItem(
                    file=rel,
                    line=idx,
                    kind=kind,
                    name=m.group(3),
                    signature=sig,
                    doc=doc_text,
                    examples=examples,
                )
            )
        doc_lines.clear()
    return items


def collect_docs(target: Path, root: Path) -> list[DocItem]:
    files = sorted(target.rglob("*.ys")) if target.is_dir() else [target]
    items: list[DocItem] = []
    for f in files:
        if f.exists():
            items.extend(extract_docs_from_file(f, root))
    return items


def render_html(items: list[DocItem], title: str = "Y# API Documentation") -> str:
    by_file: dict[str, list[DocItem]] = {}
    for it in items:
        by_file.setdefault(it.file, []).append(it)

    sections: list[str] = []
    for fname, file_items in by_file.items():
        cards: list[str] = []
        for it in file_items:
            doc_html = ""
            if it.doc:
                escaped = html.escape(it.doc).replace("\n", "<br>\n")
                doc_html = f'<p class="doc">{escaped}</p>'
            cards.append(
                f'<div class="item">'
                f'<div class="sig"><code>{html.escape(it.signature)}</code>'
                f'<span class="meta">{html.escape(it.kind)} &middot; line {it.line}</span></div>'
                f'{doc_html}</div>'
            )
        sections.append(f'<section><h2>{html.escape(fname)}</h2>\n' + "\n".join(cards) + "\n</section>")

    body = "\n".join(sections) if sections else "<p>No public declarations found.</p>"
    return (
        "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">"
        f"<title>{html.escape(title)}</title>"
        "<style>"
        "body{font-family:system-ui,sans-serif;max-width:900px;margin:2rem auto;padding:0 1rem;color:#1f2328}"
        "h1{border-bottom:2px solid #d0d7de;padding-bottom:.4rem}"
        "h2{margin-top:2rem;color:#0969da}"
        ".item{border:1px solid #d0d7de;border-radius:6px;padding:.75rem 1rem;margin:.75rem 0}"
        ".sig{display:flex;justify-content:space-between;gap:1rem;align-items:baseline}"
        ".sig code{font-weight:600;font-size:.95rem}"
        ".meta{color:#656d76;font-size:.8rem;white-space:nowrap}"
        ".doc{margin:.5rem 0 0;color:#24292f;line-height:1.45}"
        "</style></head><body>"
        f"<h1>{html.escape(title)}</h1>\n{body}\n</body></html>\n"
    )


def render_json(items: list[DocItem]) -> str:
    return json.dumps({"items": [asdict(it) for it in items]}, indent=2)


def run_doc_tests(items: list[DocItem], ysc: Path, root: Path) -> tuple[int, int]:
    passed = 0
    failed = 0
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        for it in items:
            for idx, code in enumerate(it.examples, start=1):
                src = tmp / f"{it.name}_{idx}.ys"
                out_c = tmp / f"{it.name}_{idx}.c"
                src.write_text(code, encoding="utf-8")
                r = subprocess.run(
                    [str(ysc), str(src), "-o", str(out_c)],
                    cwd=root,
                    capture_output=True,
                    text=True,
                )
                label = f"{it.file}:{it.line} ({it.name} #{idx})"
                if r.returncode == 0:
                    print(f"[PASS] {label}")
                    passed += 1
                else:
                    print(f"[FAIL] {label}\n{r.stderr or r.stdout}")
                    failed += 1
    return passed, failed
