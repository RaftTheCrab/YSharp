# Y# (YSharp)

A general-purpose, compiled, low-level programming language with **C-style syntax, safety by default, no lifetime annotations, and AI-friendly tooling**.

> **Status:** Early bootstrap (`ysc` in C++20 → C17). Phase 0 design is drafted and the Phase 1–2 core is largely implemented (107/107 tests passing: 46 pass, 61 fail).

## Why Y#?
- **Familiar, simple syntax:** C-style code, braces required, no preprocessor, no macros, no implicit conversions.
- **Safety without lifetimes:** Single ownership, explicit `mut` and `take`, scoped accessors, checked `Pool<T>`/`Handle<T>`, exhaustive `match`, bounds/overflow checks, and explicit `unsafe` blocks.
- **Built for humans and AI:** Every compiler command is planned to emit structured `--json` diagnostics (`ysc` already supports `--json`), compact API inspection (`ysharp inspect`), and a token-budgeted `AI_GUIDE.md`.
- **Pragmatic compiler path:** Bootstrap compiler (`ysc`) in C++20 targeting standard C17 (Windows and Android in v1); self-hosted with own x86-64/ARM64 backends planned for v2.

## Building & testing (`ysc`)
On Windows (MSVC):
```bat
scripts\build.bat
python scripts\test.py
```
`scripts\build.bat` produces `build\ysc.exe` (`/std:c++20 /W4`). Use it directly with:
```bat
build\ysc.exe <input.ys> [-o <out.c>] [--json] [-h|--help]
python tools\ysharp.py {check,build,run,cache,doc,format,lsp,inspect,ai-guide,test,explain,catalog-check}
```

## Current implementation status
**Implemented in `ysc` (`compiler/bootstrap/`):**
- Core types & values: `int` (`int32`), `int8`–`int64`, `uint8`–`uint64`, `usize`, `float` (`float32`), `float64`, `bool`, `string`/`str`, `void`, `const` locals & globals, explicit casts, `print`/`println`/`eprint`, float `%` (`fmodf`/`fmod`).
- Control flow & functions: functions, calls, `if`/`else`, `while`, `for i in a..b`, `break`, `continue`, arithmetic/comparison/logical ops, compound assignments.
- Data & methods: `struct`/`copy struct`, tagged `enum`/`copy enum`, user-defined generic structs & functions with monomorphization (`Pair<T>`, `Tuple2<A, B>`, `max_val<T>`), `interface` declarations, generic bounds (`<T: Ordered>`, `impl Iface for Type`), and interface-typed values with closed-world by-value tagged-union dispatch (`Shape s = circle; s.area()`, `self`/`mut self` interface receivers, `Self` params/returns, `E0203` for non-implementing types and impl signature mismatches; interface-typed struct fields and enum payloads, which must be stored directly rather than optional, and types implementing an interface cannot themselves store interfaces), exhaustive `match`, `impl` methods (`self`, `mut self`, `take self`), associated functions (`Type.fn(...)`), string methods (`len`, `is_empty`, `equals`, `concat`, `starts_with`, `contains`, `clone`).
- Collections & memory: fixed arrays `T[N]` with static/runtime bounds checks, `Arena`, `List<T>` (`new`, `in`, `push`, `pop`, `get`, `set`, `len`, `is_empty`, `clear`, `free`), `List<T>` indexing with runtime bounds trap, `Pool<T>`/`Handle<T>` generational handles (`new`, `insert`, `get`, `remove`, `len`, `free`), `Map<K, V>` hash table (`int`/`int64`/`string` keys; `new`, `insert`, `get`, `contains`, `remove`, `len`, `clear`, `free`), `for x in list` / `for mut x in list` (with active-loop borrow/mutation rejection via `E0303`), `Arena`/list borrow-duration tracking (`E0303` after `reset`/`free` or returning a local arena-backed list), and automatic scope-exit cleanup for `Arena`/`List<T>`/`Channel<T>`/`Pool<T>`/`Map<K, V>`.
- Safety, errors, concurrency & interop: optionals `T?`, results `T ! E` (`fail`, `try`, `else`), definite initialization (`E0304`), move tracking (`E0301`), call-site `mut`/`take` (`E0302`), call-site exclusivity (`E0303`), escaping local address checks (`E0306`), `const` global & reassignment checks (`E0307`, `E0308`), `spawn`/`Task<T>` and `Channel<T>` with `Send` checking (`E0305`), `ptr<T>` + `unsafe` (`E0501`), bootstrap `import c` (`E0502` outside `unsafe`), and Y# modules (`import mod [as alias];`, `pub`, `E0601`–`E0603`).
- Runtime header: `runtime/include/ys_runtime.h` (C17: `ys_panic`, `ys_bounds_check`, checked `i32`/`i64` ops, `<math.h>`, `ys_string`, `ys_arena_t`, `ys_list_t`, `ys_task_t`, `ys_channel_t`).
- Emitted error codes: `E0101`–`E0104`, `E0106`–`E0107`, `E0201`–`E0204`, `E0301`–`E0308`, `E0401`–`E0402`, `E0501`–`E0502`, `E0601`–`E0603`.

**Bootstrap status:**
- All Phase 0–2 core language features, concurrency (`spawn`/`Task<T>`, `Channel<T>`), `import c` with optional `cl /EP` preprocessing, `errors/catalog.toml`, `tools/ysfmt.py`, `tools/yslsp.py` (Stages 1–5), the VS Code LSP client (`tools/vscode-ysharp/extension.js`), and `tools/ysharp.py` are in place. Next long-term work is in [`Plan/09-roadmap-and-versions.md`](Plan/09-roadmap-and-versions.md) (graphics/UI/physics/Android libraries, and v2 self-hosting).

## Quick look
```
struct Player { string name; int hp; }

void heal(mut Player p, int amount) {
    p.hp += amount;
}

int ! ParseError read_age(string text) {
    int age = try parse_int(text);
    return age;
}
```

## Planning & documentation
All design docs live in [`Plan/`](Plan/00-README.md):
- [Goal and principles](Plan/01-goal-and-principles.md)
- [v1 language spec & EBNF grammar](Plan/13-v1-language-spec.md)
- [Ownership, generics & modules](Plan/12-ownership-and-generics.md)
- [Safety rules (`S1`–`S12`)](Plan/22-safety-rules.md)
- [Bootstrap compiler (`ysc`) architecture](Plan/14-compiler-architecture.md)
- [AI agentic workflow](Plan/15-ai-agentic-workflow.md)
- [Roadmap (v1)](Plan/09-roadmap-and-versions.md) & [v2/v3 roadmap](Plan/23-v2-and-v3-roadmap.md)

## Contributing
See [CONTRIBUTING.md](CONTRIBUTING.md), [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md), and [SECURITY.md](SECURITY.md).

## License
Licensed under either of:
- [Apache License, Version 2.0](LICENSE-APACHE)
- [MIT License](LICENSE-MIT)

at your option.

Unless you explicitly state otherwise, any contribution intentionally submitted for inclusion in this repository by you shall be dual licensed as above, without any additional terms or conditions.
