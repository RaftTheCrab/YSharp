#!/usr/bin/env python3
"""Content-addressed incremental build cache and auto-GC for Y# (Plan/21 §5)."""

from __future__ import annotations

import hashlib
import json
import os
import platform
import re
import shutil
import sys
import time
from contextlib import contextmanager
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Iterator

CACHE_SCHEMA = 1
DEFAULT_MAX_MB = 1024
DEFAULT_MAX_AGE_DAYS = 14
DEFAULT_AUTO_CLEAN = True

_IMPORT_YS_RE = re.compile(r"^\s*import\s+([A-Za-z_][A-Za-z0-9_.]*)(?:\s+as\s+[A-Za-z_]\w*)?\s*;", re.M)
_IMPORT_C_RE = re.compile(r'^\s*import\s+c\s+"([^"]+)"(?:\s+as\s+[A-Za-z_]\w*)?\s*;', re.M)
_CACHE_ARTIFACTS = {".tmp", ".c", ".obj", ".o", ".exe", ".stamp"}


@dataclass
class CacheConfig:
    max_mb: float = DEFAULT_MAX_MB
    max_age_days: float = DEFAULT_MAX_AGE_DAYS
    auto_clean: bool = DEFAULT_AUTO_CLEAN


@dataclass
class ModuleNode:
    path: Path
    rel_key: str
    source_hash: str
    pub_hash: str
    ys_deps: list[Path]
    c_deps: list[Path]


@contextmanager
def scratch_dir(root: Path) -> Iterator[Path]:
    """Writable per-run scratch directory under root, removed on exit.

    Avoids tempfile.mkdtemp, whose 0o700 mode can make the directory unreadable
    on Windows setups that enforce the mode as an ACL.
    """
    root.mkdir(parents=True, exist_ok=True)
    path = root / f"tmp-{os.getpid()}-{time.time_ns()}"
    path.mkdir()
    try:
        yield path
    finally:
        shutil.rmtree(path, ignore_errors=True)


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_text(text: str) -> str:
    return sha256_bytes(text.encode("utf-8"))


def sha256_file(path: Path) -> str:
    if not path.exists():
        return ""
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def target_triple() -> str:
    return f"{sys.platform}-{platform.machine()}"


def load_config(root: Path) -> CacheConfig:
    """Read optional cache settings from project.ysp."""
    cfg = CacheConfig()
    proj = root / "project.ysp"
    if not proj.exists():
        return cfg
    for raw in proj.read_text(encoding="utf-8", errors="replace").splitlines():
        line = raw.split("//", 1)[0].strip()
        if not line or ":" not in line:
            continue
        key, val = (p.strip() for p in line.split(":", 1))
        if key == "cache_max_mb":
            try:
                cfg.max_mb = max(0.0, float(val))
            except ValueError:
                pass
        elif key == "cache_max_age_days":
            try:
                cfg.max_age_days = max(0.0, float(val))
            except ValueError:
                pass
        elif key == "cache_auto_clean":
            if val.lower() in {"true", "1", "yes"}:
                cfg.auto_clean = True
            elif val.lower() in {"false", "0", "no"}:
                cfg.auto_clean = False
    return cfg


def _strip_comments(src: str) -> str:
    """Remove // and /* */ comments while preserving string literals."""
    out: list[str] = []
    i = 0
    n = len(src)
    while i < n:
        ch = src[i]
        if ch == '"':
            j = i + 1
            while j < n:
                if src[j] == "\\" and j + 1 < n:
                    j += 2
                    continue
                if src[j] == '"':
                    j += 1
                    break
                j += 1
            out.append(src[i:j])
            i = j
        elif ch == "/" and i + 1 < n and src[i + 1] == "/":
            nl = src.find("\n", i + 2)
            i = n if nl == -1 else nl
            out.append("\n")
        elif ch == "/" and i + 1 < n and src[i + 1] == "*":
            end = src.find("*/", i + 2)
            i = n if end == -1 else end + 2
        else:
            out.append(ch)
            i += 1
    return "".join(out)


def extract_pub_interface(src: str) -> str:
    """Extract normalized public API surface (omitting function bodies).

    Changing a private helper or the body of a `pub` function does not change
    the returned signature text, enabling interface-only invalidation.
    """
    cleaned = _strip_comments(src)
    parts: list[str] = []
    i = 0
    n = len(cleaned)
    depth = 0
    while i < n:
        if cleaned[i] == "{":
            depth += 1
            i += 1
            continue
        if cleaned[i] == "}":
            depth = max(0, depth - 1)
            i += 1
            continue
        if depth == 0 and cleaned.startswith("pub", i):
            prev_ok = i == 0 or not (cleaned[i - 1].isalnum() or cleaned[i - 1] == "_")
            next_ok = i + 3 < n and cleaned[i + 3].isspace()
            if prev_ok and next_ok:
                j = i
                head: list[str] = []
                while j < n and cleaned[j] not in "{;":
                    head.append(cleaned[j])
                    j += 1
                header = " ".join("".join(head).split())
                if j < n and cleaned[j] == ";":
                    parts.append(header + ";")
                    i = j + 1
                    continue
                if j < n and cleaned[j] == "{":
                    # Keep type definition bodies (struct/enum/interface) since fields
                    # and method signatures are part of the public ABI; drop fn bodies.
                    brace_start = j
                    d = 1
                    j += 1
                    while j < n and d > 0:
                        if cleaned[j] == "{":
                            d += 1
                        elif cleaned[j] == "}":
                            d -= 1
                        j += 1
                    is_type_decl = any(
                        kw in header.split()
                        for kw in ("struct", "enum", "interface")
                    )
                    if is_type_decl:
                        body = " ".join(cleaned[brace_start:j].split())
                        parts.append(f"{header} {body}")
                    else:
                        parts.append(f"{header} {{ ... }}")
                    i = j
                    continue
        i += 1
    return "\n".join(parts)


def _resolve_ys_import(mod_name: str, from_dir: Path, root: Path) -> Path | None:
    rel = Path(*mod_name.split(".")).with_suffix(".ys")
    for base in (from_dir, root / "stdlib"):
        candidate = (base / rel).resolve()
        if candidate.exists():
            return candidate
    return None


def _rel_key(path: Path, root: Path) -> str:
    resolved = path.resolve()
    try:
        return resolved.relative_to(root.resolve()).as_posix()
    except ValueError:
        return resolved.as_posix()


def discover_module_graph(entry: Path, root: Path) -> list[ModuleNode]:
    """Return transitive Y# modules in dependency-first (post-order) order."""
    visited: set[Path] = set()
    order: list[ModuleNode] = []

    def visit(path: Path) -> None:
        rp = path.resolve()
        if rp in visited or not rp.exists():
            return
        visited.add(rp)
        text = rp.read_text(encoding="utf-8", errors="replace")
        cleaned = _strip_comments(text)

        ys_deps: list[Path] = []
        for m in _IMPORT_YS_RE.finditer(cleaned):
            name = m.group(1)
            if name == "c":
                continue
            dep = _resolve_ys_import(name, rp.parent, root)
            if dep is not None:
                ys_deps.append(dep)
                visit(dep)

        c_deps: list[Path] = []
        for m in _IMPORT_C_RE.finditer(cleaned):
            hdr = (rp.parent / m.group(1)).resolve()
            if hdr.exists():
                c_deps.append(hdr)

        order.append(
            ModuleNode(
                path=rp,
                rel_key=_rel_key(rp, root),
                source_hash=sha256_text(text),
                pub_hash=sha256_text(extract_pub_interface(text)),
                ys_deps=ys_deps,
                c_deps=c_deps,
            )
        )

    visit(entry)
    return order


def combined_hash(parts: list[str]) -> str:
    h = hashlib.sha256()
    for p in parts:
        h.update(p.encode("utf-8"))
        h.update(b"\x00")
    return h.hexdigest()


def unit_filename(unit_id: str, suffix: str) -> str:
    digest = sha256_text(unit_id)[:16]
    safe = re.sub(r"[^A-Za-z0-9._-]+", "_", unit_id).strip("_")[:48]
    return f"{safe}_{digest}{suffix}"


def atomic_write_bytes(target: Path, data: bytes) -> None:
    target.parent.mkdir(parents=True, exist_ok=True)
    tmp = target.with_name(target.name + ".tmp")
    tmp.write_bytes(data)
    os.replace(tmp, target)


def atomic_write_text(target: Path, text: str) -> None:
    atomic_write_bytes(target, text.encode("utf-8"))


def run_atomic(target: Path, fn: Callable[[Path], int]) -> int:
    """Invoke `fn(tmp_path)`; atomically replace `target` on exit code 0."""
    target.parent.mkdir(parents=True, exist_ok=True)
    tmp = target.with_name(target.name + ".tmp")
    if tmp.exists():
        tmp.unlink()
    rc = fn(tmp)
    if rc == 0 and tmp.exists():
        os.replace(tmp, target)
    elif tmp.exists():
        tmp.unlink()
    return rc


def _entry_size(output_paths: list[str]) -> int:
    total = 0
    for p in output_paths:
        fp = Path(p)
        if fp.exists():
            try:
                total += fp.stat().st_size
            except OSError:
                pass
    return total


class BuildCache:
    def __init__(self, root: Path, cache_dir: Path | None = None) -> None:
        self.root = root.resolve()
        self.cache_dir = (cache_dir or (self.root / ".ysharp" / "cache")).resolve()
        self.manifest_path = self.cache_dir / "manifest.json"
        self.data = self._load()

    def _load(self) -> dict:
        if self.manifest_path.exists():
            try:
                raw = json.loads(self.manifest_path.read_text(encoding="utf-8"))
                if isinstance(raw, dict) and raw.get("schema") == CACHE_SCHEMA:
                    raw.setdefault("entries", {})
                    raw.setdefault("last_build_failed", False)
                    return raw
            except (json.JSONDecodeError, OSError):
                pass
        return {
            "schema": CACHE_SCHEMA,
            "last_build_failed": False,
            "ysc_version": "",
            "entries": {},
        }

    def save(self) -> None:
        atomic_write_text(self.manifest_path, json.dumps(self.data, indent=2) + "\n")

    def is_up_to_date(self, unit_id: str, input_hash: str) -> bool:
        entry = self.data["entries"].get(unit_id)
        if not entry or entry.get("input_hash") != input_hash:
            return False
        outputs = entry.get("output_paths", [])
        if not outputs:
            return False
        for p in outputs:
            if not Path(p).exists():
                return False
        entry["last_used_at"] = time.time()
        return True

    def mark_built(
        self,
        unit_id: str,
        input_hash: str,
        source_path: Path,
        output_paths: list[Path],
        ysc_version: str,
    ) -> None:
        out_strs = [str(p.resolve()) for p in output_paths]
        self.data["ysc_version"] = ysc_version
        self.data["entries"][unit_id] = {
            "input_hash": input_hash,
            "source_path": str(source_path.resolve()),
            "output_paths": out_strs,
            "size_bytes": _entry_size(out_strs),
            "last_used_at": time.time(),
            "ysc_version": ysc_version,
        }

    def set_build_failed(self, failed: bool) -> None:
        self.data["last_build_failed"] = failed

    def _delete_entry_files(self, entry: dict) -> int:
        freed = 0
        for p in entry.get("output_paths", []):
            fp = Path(p)
            if fp.exists() and self.cache_dir in fp.resolve().parents:
                try:
                    freed += fp.stat().st_size
                    fp.unlink()
                except OSError:
                    pass
        return freed

    def auto_gc(
        self,
        ysc_version: str,
        cfg: CacheConfig,
        *,
        now: float | None = None,
        force: bool = False,
    ) -> dict:
        """Run automatic cache cleanup per Plan/21 §5.2.

        Skipped when `last_build_failed` is true (unless `force=True`) so a
        failing build never evicts good units needed to resume.
        """
        stats = {
            "skipped": False,
            "removed_dead": 0,
            "removed_version": 0,
            "removed_orphans": 0,
            "removed_expired": 0,
            "removed_lru": 0,
            "freed_bytes": 0,
        }
        if not force and (not cfg.auto_clean or self.data.get("last_build_failed", False)):
            stats["skipped"] = True
            return stats

        ts = time.time() if now is None else now
        entries: dict = self.data["entries"]

        # 1. Dead-module & version sweep
        for uid in list(entries.keys()):
            e = entries[uid]
            src = e.get("source_path", "")
            if src and not Path(src).exists():
                stats["freed_bytes"] += self._delete_entry_files(e)
                del entries[uid]
                stats["removed_dead"] += 1
            elif e.get("ysc_version") != ysc_version:
                stats["freed_bytes"] += self._delete_entry_files(e)
                del entries[uid]
                stats["removed_version"] += 1

        # 2. Age eviction
        max_age_sec = cfg.max_age_days * 86400.0
        for uid in list(entries.keys()):
            e = entries[uid]
            if ts - float(e.get("last_used_at", ts)) > max_age_sec:
                stats["freed_bytes"] += self._delete_entry_files(e)
                del entries[uid]
                stats["removed_expired"] += 1

        # 3. Orphan sweep in cache_dir
        referenced: set[Path] = set()
        for e in entries.values():
            for p in e.get("output_paths", []):
                referenced.add(Path(p).resolve())
        if self.cache_dir.exists():
            for fp in list(self.cache_dir.iterdir()):
                if fp == self.manifest_path or not fp.is_file():
                    continue
                if fp.suffix in _CACHE_ARTIFACTS and fp.resolve() not in referenced:
                    try:
                        stats["freed_bytes"] += fp.stat().st_size
                        fp.unlink()
                        stats["removed_orphans"] += 1
                    except OSError:
                        pass

        # 4. LRU size cap (evict until usage < 80% of cap)
        cap_bytes = int(cfg.max_mb * 1024 * 1024)
        total_bytes = sum(int(e.get("size_bytes", 0)) for e in entries.values())
        if total_bytes > cap_bytes:
            target_bytes = int(cap_bytes * 0.8)
            by_age = sorted(entries.items(), key=lambda kv: float(kv[1].get("last_used_at", 0.0)))
            for uid, e in by_age:
                if total_bytes <= target_bytes:
                    break
                sz = int(e.get("size_bytes", 0))
                stats["freed_bytes"] += self._delete_entry_files(e)
                del entries[uid]
                total_bytes -= sz
                stats["removed_lru"] += 1

        self.save()
        return stats

    def status(self) -> dict:
        entries = self.data["entries"]
        total_bytes = sum(int(e.get("size_bytes", 0)) for e in entries.values())
        return {
            "cache_dir": str(self.cache_dir),
            "unit_count": len(entries),
            "total_bytes": total_bytes,
            "last_build_failed": bool(self.data.get("last_build_failed", False)),
            "ysc_version": self.data.get("ysc_version", ""),
        }

    def clean(self) -> int:
        freed = 0
        if self.cache_dir.exists():
            for fp in self.cache_dir.rglob("*"):
                if fp.is_file():
                    try:
                        freed += fp.stat().st_size
                    except OSError:
                        pass
            shutil.rmtree(self.cache_dir, ignore_errors=True)
        self.data = {
            "schema": CACHE_SCHEMA,
            "last_build_failed": False,
            "ysc_version": "",
            "entries": {},
        }
        return freed
