# Y# (YSharp) AI Quick Guide

Compact reference generated from `errors/catalog.toml`.

## Commands
- New project: `python tools\ysharp.py new <name> [--template cli|window|game2d]`
- MCP server: `python tools\ysharp.py mcp` (stdio JSON-RPC; tools ys_check, ys_test, ys_inspect, ys_explain, ys_format)
- Doc index: `python tools\ysharp.py doc-index [paths...]`
- Build compiler: `scripts\build.bat` -> `build\ysc.exe`
- Check file: `python tools\ysharp.py check <file.ys> --json`
- Build & run: `python tools\ysharp.py build|run <file.ys> [--release] [--json]`
- Cache: `python tools\ysharp.py cache status|clean [--json]`
- Docs & doc-tests: `python tools\ysharp.py doc <file.ys|dir> [-o out.html] [--json] [--test]`
- Format: `python tools\ysharp.py format [--check] <file.ys|dir>`
- Inspect API: `python tools\ysharp.py inspect <file.ys|dir> [--pub-only] [--json]`
- Explain error: `python tools\ysharp.py explain <E####>`
- Verify catalog: `python tools\ysharp.py catalog-check --verify-examples`
- LSP server: `python tools\ysharp.py lsp`
- Test suite: `python scripts\test.py` (or `python tools\ysharp.py test --doc [path]`)

## Core Syntax Reminders
- Braces required on `if`/`else`/`while`/`for`/`match`; no semicolons omitted.
- Types: `int` (i32), `int8`–`int64`, `uint8`–`uint64`, `usize`, `float` (f32), `float64`, `bool`, `string`, `void`.
- Ownership: default borrow; call sites require `mut` / `take` for matching params.
- Errors: `T?` (`none`, `else`, `if opt |v|`), `T ! E` (`fail`, `try`, `else`).
- Modules: `import mod[.sub] [as alias];`, export with `pub`, qualified types `mod.Type`, `spawn mod.fn(...)`.
- Collections: `Arena`, `List<T>`, `Pool<T>`/`Handle<T>`, `Map<K, V>` (`int`/`int64`/`string` keys).
- Concurrency: `spawn fn(args...)` -> `Task<T>` (`.wait()`), `Channel<T>.bounded(cap)`.
- C interop: `import c "header.h" [as alias];` (calls require `unsafe { ... }`).

## Error Codes
- `E0101`: unterminated string literal or block comment — Close the string literal with '"' or the block comment with '*/'.
- `E0102`: unexpected character or unknown escape — Remove or replace the invalid character or escape sequence.
- `E0103`: missing expected token — Insert the missing token at the reported location.
- `E0104`: unexpected declaration or import syntax — Check that top-level items are struct, enum, impl, const, import, or function declarations.
- `E0106`: expected expression — Provide a valid expression (literal, variable, call, or parenthesized expression).
- `E0107`: invalid literal or numeric syntax — Fix the literal format or value range.
- `E0201`: type mismatch — Cast explicitly (for example, `float(x)` or `int64(x)`), or adjust the declared type.
- `E0202` (S9): unchecked optional or fallible result — Handle it with `expr else fallback`, `if opt |val|`, or `try expr` inside a fallible function.
- `E0203`: unknown symbol, member, or wrong arity — Check spelling, imports, and argument count.
- `E0204`: non-copy field in copy struct — Remove `copy` from the struct declaration, or use only copy-type fields.
- `E0301` (S2/S4): use of moved value — Borrow the value instead of passing `take`, or avoid using the old binding after moving it.
- `E0302` (S3): call-site transfer mode mismatch — Write `mut` or `take` at the call site to match the function signature.
- `E0303` (S5): overlapping borrow or invalidated reference — Separate conflicting borrows, finish iterating before mutating, or stop using the list after resetting its arena.
- `E0304` (S1): use of uninitialized variable — Assign a value before reading it (or use `T?`, which defaults to `none`).
- `E0305` (S11): non-Send type passed across spawn — Pass owned `Send` data (primitives, `string`, `List<Send>`, or `Send` structs/enums).
- `E0306` (S6): escaping borrow or local address — Return the value by ownership instead of returning `&local`.
- `E0307` (S7): mutable global variable — Declare the top-level binding as `const`, or move mutable state into a local variable.
- `E0308`: cannot mutate const binding — Remove `const` if mutation is intended, or use a read-only operation.
- `E0401` (S10): non-exhaustive match — Add arms for the missing variants or add a wildcard `_` arm.
- `E0402` (S8): static array index out of bounds — Use an index in `0..len-1`.
- `E0501` (S12): pointer operation outside unsafe — Wrap the raw pointer operation inside `unsafe { ... }`.
- `E0502` (S12): C function call outside unsafe — Wrap the C call inside `unsafe { ... }`.
- `E0601`: circular module import — Break the import cycle by moving shared declarations into a third module.
- `E0602`: private module member — Prefix the declaration with `pub` in the defining module.
- `E0603`: module not found — Verify the module path spelling and ensure the `.ys` file exists.
