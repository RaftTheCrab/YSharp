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

# Current status (23 December 2026)
- **Phase 0 (Design):** Drafted (`Plan/00`–`Plan/23`).
- **Phase 1–2 (Core language in `ysc`):** Largely implemented in `compiler/bootstrap/` (C++20 → C17) with 57/57 tests passing (22 `tests/pass/`, 35 `tests/fail/`).
  - Done: core numeric/bool/string/void types, casts, `const` locals/globals, functions, control flow, `struct`/`enum`/`match`, fixed arrays, optionals, results (`! E`, `try`, `fail`, `else`), ownership move/borrow checks, `ptr<T>` + `unsafe` (`E0501`), `impl` methods & associated functions, string methods, `Arena`, `List<T>` with bounds-checked indexing, and `for x in list` / `for mut x in list` (with active-loop borrow/mutation rejection via `E0303`).
  - Remaining in Phase 2–3: user-defined generics, modules, `import c` / `E0502`, automatic scope cleanup (or formalizing manual `.free()`), `Arena`/list borrow-duration tracking, deciding `%` on floats, and CLI/tooling (`--help`, formatter, LSP, error catalog).

# Versions
- **v1:** main features on Windows and Android.
- **v2:** production quality, self-hosting, own machine code (x86-64 then ARM64), networking, system features, better editor support. Expect several years.
- **v3:** optimization, Linux and macOS, concurrency improvements, package manager.

# Not in v1
Borrow checker, async/await, macros, package manager, self-hosting, own machine code, own renderer/physics/UI toolkit, 3D physics, web, Linux, macOS, networking, no-standard-library builds, inline assembly.
