# Changelog

All notable changes to this project will be documented in this file.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project uses [Semantic Versioning](https://semver.org/) (`0.x.y` before v1.0).

## [Unreleased]

### Added
- Complete Phase 0 planning documents (`Plan/00-README.md` through `Plan/23-v2-and-v3-roadmap.md`):
  - Language principles, v1 spec, and EBNF grammar
  - Ownership, copy-vs-move, generics, modules, and scoped accessors
  - Numbered safety rules (`S1`–`S12`) and escape-hatch audit
  - Bootstrap compiler (`ysc`) architecture (C++20 → C17)
  - AI agentic workflow (`--json` diagnostics, `inspect`, `explain`, `AI_GUIDE.md`, MCP, 30-task benchmark)
  - Example programs, `tests/fail/` safety cases, stdlib/runtime contract, C interop, concurrency, platforms, wrappers, and v2/v3 roadmaps
- Repository basics: `.gitignore`, dual `MIT` / `Apache-2.0` licenses, `README.md`, `CONTRIBUTING.md`, `CODE_OF_CONDUCT.md`, `SECURITY.md`, and GitHub issue/PR templates.
- v1–v3 repository folder layout (`compiler/`, `runtime/`, `stdlib/`, `libs/`, `tools/`, `errors/`, `tests/`, `bench/`, `examples/`, `docs/`, `scripts/`, `vendor/`).
- Bootstrap compiler `ysc` (`compiler/bootstrap/` — C++20 → C17 with `#line` directives and `--json` diagnostics):
  - Lexer, Pratt parser, AST, semantic checker (`sema`), and C17 codegen (`codegen_c`).
  - Core language: `int` (`int32`), `int8`–`int64`, `uint8`–`uint64`, `usize`, `float` (`float32`), `float64`, `bool`, `string`/`str` (move type, equality, escapes), `void`, `const`, explicit numeric casts (`float(x)`, `int64(x)`), built-in `print`/`println`/`eprint`, functions/calls, `if`/`else`, `while`, `for i in a..b`, `break`, `continue`, arithmetic/comparisons/logical ops, compound assignments.
  - Structs & `copy struct` with struct literals, field access, field assignment (`E0204` for non-copy fields in `copy struct`), and `impl Type` methods (`self`, `mut self`, `take self`).
  - Tagged `enum` / `copy enum` with payload and unit variants, and exhaustive `match` (`S10`, `E0401`).
  - Fixed arrays `T[N]`, array literals, static bounds checking (`S8`, `E0402`), and runtime bounds traps via `ys_bounds_check`.
  - Optionals `T?`, `none`, `expr else fallback`, `if opt |val|`, implicit `T` → `T?` wrapping, and unchecked optional rejection (`S9`, `E0202`).
  - Fallible results `T ! E` (including `void ! E`), `fail`, `try` propagation, `expr else [|e|] fallback` (lazy evaluation via pre-statement hoisting), and unchecked result rejection (`S9`, `E0202`).
  - Ownership & borrowing checks: move tracking with conservative branch merge (`S2`/`S4`, `E0301`), call-site `mut`/`take` symmetry (`S3`, `E0302`), call-site exclusivity (`S5`, `E0303`), definite initialization (`S1`, `E0304`), top-level `const` globals & no mutable globals (`S7`, `E0307`), and `const` reassignment checks (`E0308`).
  - Raw pointers and escape hatch: `ptr<T>` types (copy type), `&expr` address-of, `*p` deref read/write, unchecked pointer indexing, and `ptr<T>(addr)` / integer-pointer casts; all pointer operations require an enclosing `unsafe { ... }` block (`S12`, `E0501`).
  - Associated functions in `impl` blocks (`Type.name(...)`) for structs and enums; calling an instance method as `Type.method(...)` is rejected (`E0203`).
  - String methods (`len()` → `usize`, `is_empty()` → `bool`, `equals(string)` → `bool`) with runtime helpers `ys_string_len`, `ys_string_is_empty`, `ys_string_equals`.
  - Runtime foundations: `Arena` (`Arena.new(usize)`, `mut` methods `reset()` and `free()`) and generic `List<T>` (`List<T>.new()`, `List<T>.in(mut Arena)`, `push`, `pop() -> T?`, `get(usize) -> T?`, `set`, `len() -> usize`, `is_empty() -> bool`, `clear`, `free`), with move/copy rules and typed per-instantiation C wrappers (`E0302` for missing `mut`/`take`, `E0308` for mutating a `const` list, `E0203` for unknown methods).
  - `List<T>` indexing: `list[i]` reads and `list[i] = v` / `list[i] += v` writes with `usize` index checks (`E0201`), runtime bounds trap, and `const` list protection (`E0308`).
  - `for item in list` (read-only, const binding) and `for mut item in list` (mutable element pointer) iteration over `List<T>`, with `E0201` for non-list iterables and `mut` in range loops, `E0302` for non-variable `for mut` targets, `E0308` for `for mut` over a `const` list (and assigning the read-only loop variable), and `E0303` active-borrow tracking rejecting mutations (`push`/`pop`/`set`/`clear`/`free`, index assignment, reassignment, `mut`/`take` calls) and overlapping `for`/`for mut` loops over the iterated list while allowing nested read-only `for` loops (`S5`).
  - Automatic scope-exit cleanup for `Arena` and `List<T>` locals and `take` parameters in `codegen_c.cpp`: emits `ys_list_free` / `ys_arena_free` in reverse declaration order at block exit and before `return`, `fail`, `try` early-return, `break`, and `continue`; skips dropping a returned local and zeroes moved-from locals (`VarDecl` move and `take` call args) to prevent double-free. Manual `.free()` remains idempotent.
  - `Arena` / `List<T>` borrow-duration tracking (`arena_gen` / `backing_arena` in `sema.cpp`): rejects using an arena-backed list after `arena.reset()` or `arena.free()` (`E0303`) and rejects returning an arena-backed list referencing a local arena (`E0303`).
  - Float modulo `%` on `float`/`float32` (`fmodf`) and `float64` (`fmod`), including `<math.h>` in `runtime/include/ys_runtime.h`.
  - CLI `-h` / `--help` flag in `compiler/bootstrap/cli/main.cpp`.
  - Bootstrap C interop: `import c "header.h" [as alias];` and `import c <header.h> [as alias];`, subset C prototype parsing & type checking for local headers, `#include` + direct C call lowering (`Expr::Kind::CCall`), and `E0502` rejecting imported C calls outside `unsafe { ... }` (`S12`).
  - Enhanced `import c` header parsing in `sema.cpp`: supports inline C function definitions without forward declarations, simple `typedef old new;` aliases, numeric `#define` constants accessible as `alias.NAME` (`int`/`float`), and optional `cl /nologo /EP` (Windows) / `clang -E -P` (POSIX) preprocessing when a local header uses `#include` or `#if`.
  - User-defined generics with monomorphization: generic `struct`/`copy struct` (`struct Pair<T>`, `struct Tuple2<A, B>`) and generic functions (`T max_val<T>(T a, T b)`) with type argument inference from call arguments, AST cloning + substitution in `sema.cpp`, `E0204` enforcement for `copy struct` instantiations with non-copy fields, and `E0201` on conflicting inferred type arguments.
  - Y# module system: file-based `import mod[.sub] [as alias];`, `pub` visibility modifier on top-level declarations, recursive `ModuleLoader` with intra-module call prefixing, DAG cycle detection (`E0601`), private member access rejection (`E0602`), and missing module diagnostics (`E0603`).
  - Concurrency & remaining safety codes: `spawn fn(args...)` → `Task<T>` with `.wait()` (Win32 `CreateThread` / POSIX `pthread_create` runtime helpers in `ys_runtime.h`, with `#undef near`/`far`), `Send` type checks rejecting non-`Send` types (`ptr<T>`, `Arena`, `Handle<T>`) across `spawn` (`S11`, `E0305`), and escaping local address rejection on `return &local;` (`S6`, `E0306`).
  - Error catalog & CLI wrapper: added `errors/catalog.toml` covering all 25 emitted error codes (`E0101`–`E0104`, `E0106`–`E0107`, `E0201`–`E0204`, `E0301`–`E0308`, `E0401`–`E0402`, `E0501`–`E0502`, `E0601`–`E0603`), `tools/ysfmt.py` idempotent 4-space formatter, `tools/yslsp.py` Stages 1–5 stdio JSON-RPC LSP server (diagnostics via `ysc --json`, hover, go-to-definition, completion, find-references, rename, inlay hints), and `tools/ysharp.py` (`check`, `build`, `run`, `format`, `lsp`, `test`, `explain`, `catalog-check`).
  - `Channel<T>` thread-safe bounded FIFO queue (`Channel<T>.bounded(usize)`, `send`, `recv`, `try_recv`, `close`, `free`) backed by Win32 `SRWLOCK`/`CONDITION_VARIABLE` or POSIX `pthread` mutex/condvar in `ys_runtime.h`, with automatic scope-exit cleanup and `E0305` rejecting non-`Send` element types.
  - Generic `interface` declarations and constraints: `interface Ordered { bool less_than(Self other); }`, `impl Ordered for int { ... }` (implicit `self` supported), required-method checks (`E0203`), and type-parameter bound enforcement during monomorphization (`T largest<T: Ordered>(T a, T b)`, `E0203`).
  - Added `ysharp inspect <path> [--pub-only] [--json]` and `ysharp ai-guide [-o AI_GUIDE.md]` in `tools/ysharp.py`, plus generated [AI_GUIDE.md](AI_GUIDE.md) quick reference from `errors/catalog.toml`.
  - GitHub Actions CI workflow (`.github/workflows/ci.yml`): builds `ysc.exe` with MSVC `/std:c++20 /W4`, runs `catalog-check`, `format --check tests`, and the full pass/fail test suite.
  - VS Code extension skeleton in `tools/vscode-ysharp/` (`package.json`, `language-configuration.json`, TextMate grammar `syntaxes/ysharp.tmLanguage.json`, `README.md`).
  - Cross-module qualified types and `spawn mod.fn(...)`: `parser.cpp` now parses dotted type names (`mod.Type`, `List<mod.Type>`, `ptr<mod.Type>`, `mod.Type?`), `sema.cpp` resolves them via `mod_exports_` (enforcing `E0602` on private types and resolving `List<mod.Type>.new()`), and `spawn` now accepts module-qualified calls (`spawn mod.fn(args...)`).
  - `Pool<T>` and `Handle<T>` generational slot storage (`Pool<T>.new()`, `insert(take T) -> Handle<T>`, `get(Handle<T>) -> T?`, `remove(Handle<T>) -> bool`, `len() -> usize`, `free()`), preventing stale-handle aliasing across slot reuse, with automatic scope-exit cleanup and `E0305` rejecting `Handle<T>` across `spawn`.
  - `Map<K, V>` open-addressing hash table (`int`, `int64`, or `string` keys) with `Map<K, V>.new()`, `insert(K, take V)`, `get(K) -> V?`, `contains(K) -> bool`, `remove(K) -> bool`, `len() -> usize`, `clear()`, `free()`, and automatic scope-exit cleanup.
  - String helper methods: `concat(string) -> string`, `starts_with(string) -> bool`, `contains(string) -> bool`, `clone() -> string`, `ys_string_free`, and automatic scope-exit cleanup for owned strings in `codegen_c.cpp` (no-op for static literals with `cap == 0`).
  - Cross-module enums & signature sync: supports `mod.Enum.Unit` and `mod.Enum.Variant(payload)` with `E0602` privacy enforcement, syncs resolved parameter/return types into `fns_` in `check_fn`, marks `ys_panic` `_Noreturn`, and emits unreachable `default: ys_panic(...)` for exhaustive `match` switches (eliminating MSVC `C4715`).
  - Refactored `sema.cpp` by extracting C interop header parsing/preprocessing into `compiler/bootstrap/libysc/c_interop.{hpp,cpp}` and generic AST cloning/unification/mangling into `compiler/bootstrap/libysc/generics.{hpp,cpp}`.
- C17 runtime header `runtime/include/ys_runtime.h` (`ys_panic`, `ys_bounds_check`, checked `i32`/`i64` arithmetic helpers, `ys_string`, `ys_str_eq`, string helper methods, print helpers, `ys_arena_t`/`ys_list_t` allocators and operations, `ys_task_t` thread spawn/join, `ys_channel_t` bounded queue, `ys_pool_t`/`ys_handle_t`, `ys_map_t`).
- Build & test tooling: `scripts/build.bat` (auto-invokes MSVC `vcvars64.bat`) and `scripts/test.py` (88 passing tests: 35 `tests/pass/`, 53 `tests/fail/`).

### Fixed
- Synced plan documents: resolved license/versioning status in `Plan/11-risks-and-first-steps.md`, added `access`/`fail`/`test` to keywords in `Plan/13-v1-language-spec.md`, and aligned allocation wording in `Plan/01-goal-and-principles.md`.
- Updated project and plan docs (`README.md`, `CONTRIBUTING.md`, `SECURITY.md`, `Plan/00-README.md`, `Plan/09-roadmap-and-versions.md`, `Plan/11-risks-and-first-steps.md`, `Plan/14-compiler-architecture.md`, `Plan/22-safety-rules.md`) to reflect the active `ysc` bootstrap compiler, build/test commands, emitted error codes (`E0101`–`E0104`, `E0106`–`E0107`, `E0201`–`E0204`, `E0301`–`E0304`, `E0307`–`E0308`, `E0401`–`E0402`, `E0501`), and current known open items.
