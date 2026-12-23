# Tooling: formatter, editor support, error catalog, debugging

---

## 1. Formatter (`ysharp format`)
- One style, no options (except `--check` for CI).
- 4-space indent, braces on the same line, max line length 100, trailing commas in multi-line enums and struct literals.
- Built on the parser: AST + comments → printer. Comments attach to the following node.
- Idempotent: formatting twice gives identical output. This is tested by running it on every file in `tests/`.
- Runs automatically before `ysharp build --release` is **not** done; only `ysharp format` and `ysharp format --check` change or check files.

## 2. Language server (`ysharp lsp`)
Reuses `ysc`'s frontend as a library (see "Compiler as a library" below).

| Stage | Capability | Version |
| --- | --- | --- |
| 1 | Diagnostics on save (from `check --json`) | v1 |
| 2 | Hover (type of expression), go to definition | v1 |
| 3 | Completion for members, imports and enum variants | v2 |
| 4 | Rename, find references, quick fixes from `suggested_fixes` | v2 |
| 5 | Inlay hints (inferred generics, borrow modes) | v2 |

**Compiler as a library:** the `ysc` source is split into `libysc` (lexer through IR) and thin front ends (`ysc` CLI, `ysharp lsp`, `ysharp mcp`). The library takes an in-memory file map, so editors can check unsaved buffers.

**VS Code extension:** TextMate grammar for highlighting (v1), then LSP client (v1 stage 1-2).

## 3. Error code catalog (single source of truth)
`errors/catalog.toml` lists every code. A build step generates three outputs: the `diag.cpp` table, `ysharp explain` text, and a docs page.

```toml
[E0301]
title = "use of moved value"
rule = "S4"                      # safety rule number from doc 12/20
message = "use of moved value '{name}'"
explain = "A value of a move type has a single owner. After it is moved, the old name cannot be used."
bad = """
Player a = {...};
add(take a);
io.print(a.name);
"""
good = """
add(take a.clone());
io.print(a.name);
"""
fix = "clone"
```
CI fails if a code is emitted by the compiler without a catalog entry, or if `bad` does not produce that code, or if `good` does not compile.

| Range | Area |
| --- | --- |
| E01xx | Lexing and parsing |
| E02xx | Types, generics, interfaces |
| E03xx | Ownership, moves, borrows, Send |
| E04xx | Control flow, match, bounds known at compile time |
| E05xx | `unsafe` and C interop |
| E06xx | Modules, imports, visibility |
| E07xx | Project file and build configuration |

Diagnostic style rules: state what is wrong, then where, then one fix. No jargon without a link to `ysharp explain`. Max one primary span and at most two related spans.

## 4. Debugging
- `ysc` emits `#line` so MSVC and clang debuggers step through `.ys` source.
- Debug builds pass `/Zi` (MSVC) or `-g` (clang). PDB files go to `build/<target>/debug/`.
- Runtime panics print a Y# stack trace: runtime keeps a small shadow call stack in debug builds (function name + file:line per frame), off in release.
- Name mangling is readable: `game__player__heal`, so debuggers and crash reports stay legible.
- v2: DWARF/CodeView emission from the own backend; `ysharp debug` wrapper that launches the right debugger.

## 5. Resumable incremental builds and automatic cache cleanup

### 5.1 Gradle-style resumable build graph (never rebuild from zero after an error)
Every build runs as a content-addressed task graph (DAG) stored in `.ysharp/cache/`:
- Per-module frontend: `parse` → `check` (types + safety) → `ir` → `codegen_c`
- Per-module native compile: `compile_c` (one `.c` and `.obj`/`.o` per module, built in parallel with `cl /MP` or parallel workers)
- Assets/resources: shader, audio, and Android `aapt2` steps
- Final step: `link` / `package`

Each unit's cache key is:
`hash(source_bytes, imported_pub_interface_hashes, ysc_version, target_triple, build_flags)`

- **Atomic writes:** Outputs are written to `.tmp` and renamed only when a unit succeeds, so a failed or interrupted build never corrupts good cached artifacts.
- **Resume after error:** If modules A, B, and C succeed and module D fails, A, B, and C stay marked `UP-TO-DATE` in the cache. After fixing D and re-running `ysharp build`, only D (and downstream steps like `link`) run—nothing already green is rebuilt from zero.
- **Interface-only invalidation:** If D's body changes but its `pub` interface hash is unchanged, modules importing D are **not** re-typechecked or recompiled.
- **`--keep-going`:** Optionally compiles all independent modules in one pass to report every error at once while caching every unit that succeeded.
- **Build status output:** Prints `[UP-TO-DATE]`, `[BUILT]`, `[FAILED]` per unit (and reports `reused_units`, `rebuilt_units`, `failed_unit` in `--json` mode for AI agents).
- **Profiles:** Debug builds use `/Od` and no whole-program optimization. Release builds use `/O2` (and `/GL` + LTCG when enabled).
- **Performance target:** Check of a 10,000-line project under 200 ms; incremental rebuild after a single-file fix under 1 s; full debug build under 5 s.

### 5.2 Automatic cache cleanup (auto-GC)
The build cache maintains a manifest (`.ysharp/cache/manifest.json`) tracking `input_hash`, `output_paths`, `size_bytes`, `last_used_at`, and `ysc_version` for every entry.

Auto-GC runs automatically **at the end of a successful build** with low overhead:
1. **Dead-module & version sweep:** Immediately deletes entries for removed source files or older `ysc` versions.
2. **Orphan sweep:** Deletes leftover `.tmp`, `.c`, or `.obj` files not referenced by the manifest.
3. **Age eviction:** Removes entries for unused targets/profiles older than `cache_max_age_days` (default: `14`).
4. **LRU size cap:** If `.ysharp/cache/` exceeds `cache_max_mb` (default: `1024`), evicts least-recently-used entries until usage drops below 80% of the cap.
5. **Failure-safe guard:** While the most recent build is failing, auto-GC **skips** evicting that build's good units so fixing the error always resumes cleanly.

Configurable in `project.ysp` (`cache_max_mb`, `cache_max_age_days`, `cache_auto_clean: true`), with manual commands `ysharp cache status` and `ysharp cache clean`.

## 6. Documentation tool
- `///` doc comments on `pub` items, Markdown inside.
- `ysharp doc` renders HTML and also feeds `ysharp inspect`.
- Code blocks in doc comments are compiled and run as tests (`ysharp test --doc`), so examples never rot.

## 7. Package and dependency story (before the v3 package manager)
- v1: dependencies are local paths or git submodules: `deps: ../mylib` in `project.ysp`.
- v1 lock file `project.lock` records the resolved path and hash.
- v3: central registry, semantic versions, signature checks. Not designed until the module system has real users.

## 8. Continuous integration
- GitHub Actions matrix: Windows (MSVC), Linux (clang, gcc), Android build smoke test.
- Jobs: build `ysc`, run `tests/pass` and `tests/fail`, run `ysharp format --check` on examples, run AI benchmark nightly (non-blocking), run sanitizer job on generated C.
- Release artifacts: `ysharp-<version>-windows-x64.zip` containing `ysharp.exe`, runtime headers, std library, and prebuilt SDL3/Box2D/cimgui/miniaudio.
