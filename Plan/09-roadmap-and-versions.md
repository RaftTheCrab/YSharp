# Roadmap
Rough estimates for one person, part-time, with AI help.

| Phase | Time | Done when |
| --- | --- | --- |
| 0. Design | 1-2 months | Spec, safety rules, 20 examples |
| 1. First compiler | 1-2 months | Integers, functions, if, loops |
| 2. Core language | 3-4 months | Structs, enums, generics, arrays, strings, errors, modules |
| 3. Safety, tasks, C interop | 3-5 months | Safety tests pass |
| 4. Graphics, input, sound | 2-3 months | Small 2D game on Windows |
| 5. UI and physics | 2-3 months | Menus and collisions |
| 6. Android | 2-4 months | Game runs on a phone |
| 7. Tooling and alpha | 2-3 months | Commands, formatter, errors, docs, installer |

Total: about 16-26 months to a usable alpha.

# Current status (24 December 2026)
- **Phase 0 (Design):** Drafted (`Plan/00`–`Plan/23`).
- **Phase 1–2 (Core language in `ysc`):** Largely implemented in `compiler/bootstrap/` (C++20 → C17) with 107/107 tests passing (46 `tests/pass/`, 61 `tests/fail/`).
  - Done: core numeric/bool/string/void types, float `%` (`fmodf`/`fmod`), casts, `const` locals/globals, functions, control flow, `struct`/`enum`/`match`, user-defined generic structs & functions (monomorphization + inference) with `interface` constraints (`<T: Ordered>`), fixed arrays, optionals, results (`! E`, `try`, `fail`, `else`), ownership move/borrow checks, escaping local address check (`E0306`), `spawn`/`Task<T>` and `Channel<T>` with `Send` check (`E0305`), `ptr<T>` + `unsafe` (`E0501`), `import c` (`E0502`, inline fns, `typedef`, numeric `#define`, optional `cl /EP` / `clang -E -P` preprocessing), Y# modules (`import`, `pub`, `E0601`–`E0603`), `impl` methods & associated functions, string methods, `Arena`, `List<T>` with bounds-checked indexing, `for x in list` / `for mut x in list` (with active-loop borrow/mutation rejection via `E0303`), `Arena`/list borrow-duration tracking (`E0303`), automatic scope-exit cleanup, CLI `--help`, `errors/catalog.toml` (all 25 emitted codes), `tools/ysfmt.py`, `tools/yslsp.py` (Stages 1–5: diagnostics, hover, go-to-definition, completion, find-references, rename, inlay hints), `tools/ysharp.py` wrapper, interface-typed values with dynamic dispatch (`self`/`mut self` receivers, `Self` params/returns), `stdlib/core/vec3.ys`, `stdlib/core/color.ys`, `stdlib/io/console.ys`, `examples/shapes_demo/`, and the dependency-free VS Code LSP client (`tools/vscode-ysharp/extension.js`).
  - Remaining (Phase 4–7 & v2): graphics/input/audio/UI/physics wrappers, Android builds, and v2 self-hosting/backends.

# Versions
- **v1:** main features on Windows and Android.
- **v2:** production quality, self-hosting, own machine code (x86-64 then ARM64), networking, system features, better editor support. Expect several years.
- **v3:** optimization, Linux and macOS, concurrency improvements, package manager.

# Not in v1
Borrow checker, async/await, macros, package manager, self-hosting, own machine code, own renderer/physics/UI toolkit, 3D physics, web, Linux, macOS, networking, no-standard-library builds, inline assembly.
