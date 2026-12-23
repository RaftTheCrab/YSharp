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

# Versions
- **v1:** main features on Windows and Android.
- **v2:** production quality, self-hosting, own machine code (x86-64 then ARM64), networking, system features, better editor support. Expect several years.
- **v3:** optimization, Linux and macOS, concurrency improvements, package manager.

# Not in v1
Borrow checker, async/await, macros, package manager, self-hosting, own machine code, own renderer/physics/UI toolkit, 3D physics, web, Linux, macOS, networking, no-standard-library builds, inline assembly.
