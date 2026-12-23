# v2 and v3 roadmap (detailed plan)

Version 1 proves that Y# can build real tools and small 2D games safely on Windows and Android via C17. v2 makes Y# **self-hosted and production-ready**. v3 expands to **all major desktop platforms, optimization, and ecosystem scale**.

---

## Y# v2: Self-hosting, own backends, and production readiness

### Goals
- Remove the hard dependency on C++ for the compiler and on a C compiler for fast debug builds.
- Unlock systems programming (`no_std`, inline assembly), networking, and richer editor tooling.
- Keep the language easy to read and free of lifetime annotations.

### Planned workstreams
| Workstream | Concrete scope | Exit criteria |
| --- | --- | --- |
| **1. Self-hosting (`ysc` in Y#)** | Rewrite the compiler frontend, safety checker, IR, and C17 backend in Y# (`ysc2`). Keep `libysc` as a reusable library. | Stage 2 bootstrap matches Stage 1 output byte-for-byte; all v1 `tests/pass` and `tests/fail` pass. |
| **2. Own x86-64 backend (Windows)** | Emit x86-64 machine code directly from IR, write COFF `.obj` and link `.exe` (with Win32 system libs) for fast dev builds. | Zero C compiler needed for Windows debug builds; same test results as C17 backend; faster edit-compile-run loop. |
| **3. Own ARM64 backend (Android)** | Emit ARM64 ELF `.o` / `.so` from IR for `aarch64-linux-android`. | Sample 2D game builds without NDK `clang` and passes tests on a physical Android phone. |
| **4. System features** | `#![no_std]` / freestander builds (custom allocator/panic handler) and structured `asm { ... }` blocks inside `unsafe`. | Minimal bare-metal / kernel-style demo compiles and links without libc. |
| **5. Networking (`std.net`)** | TCP/UDP sockets, DNS, HTTP/1.1 client & server, and TLS wrapper (e.g., mbedTLS or OS native TLS). | Simple HTTP client and echo server pass cross-platform tests on Windows and Android. |
| **6. Move-only closures** | Optional `fn(int) -> int` closures that **move** (or `copy`) captured values—no borrowed captures, preserving `S6` (no lifetimes). | Works with `spawn`, `List` sorting/filtering, and UI callbacks without violating `S6`. |
| **7. Editor & LSP (stages 3–5)** | Completion for members/imports/variants, rename, find references, quick-fixes from `suggested_fixes`, and inlay hints. | Smooth daily editing in VS Code with < 100 ms incremental response. |
| **8. Debug info** | Direct CodeView/PDB (Windows) and DWARF (Android) emission from the own backends. | Breakpoints, locals, and Y# stack traces work natively in WinDbg/VS Code/LLDB. |
| **9. Additional interop** | Generated JNI glue for Kotlin/Java (Android system APIs) and helper tooling for Kotlin/Native and C++ wrappers. | Android app calls a Kotlin/Java platform API (e.g., notifications/permissions) through generated glue. |
| **10. Outside safety audit** | External compiler/Rust engineer reviews `S1`–`S12` + fuzzing results under ASan/UBSan. | Audit findings resolved before calling Y# "memory-safe" in production docs. |

### Not in v2
- Beating LLVM/MSVC optimization on release builds (keep C17 or optional LLVM backend for `-O2` releases).
- Central package registry (still local paths + git submodules + `project.lock`).
- Linux/macOS official packaging, `async`/`await`, or custom polished UI toolkit.

---

## Y# v3: Multi-platform, optimization, and ecosystem

### Goals
- Ship official, first-class targets for Linux and macOS alongside Windows and Android.
- Provide a real package manager, stronger concurrency tools, and higher-level app/game libraries.

### Planned workstreams
| Workstream | Concrete scope | Exit criteria |
| --- | --- | --- |
| **1. Linux & macOS targets** | ELF/AppImage packaging for Linux; Mach-O `.app` / `.dmg` bundling and notarization guide for macOS (x86-64 and Apple Silicon). | Official CI builds, tests, and ships installers for Windows, Android, Linux, and macOS. |
| **2. Release optimization backend** | IR-level optimizations (inlining, dead code elimination, bounds-check hoisting, escape-free stack promotion) paired with C17/LLVM release backend. | Competitive release benchmarks against C/Rust on a shared suite of compute and game workloads. |
| **3. Concurrency v2** | Optional `async`/`await` for high-concurrency I/O (servers), plus safe scoped locks (`Mutex<T>` owning its inner value, like Rust) where message passing is too costly. | HTTP server handles 10k+ concurrent connections with no data races under TSan. |
| **4. Package manager & registry** | `ysharp add <pkg>@<ver>`, central package index, SemVer resolution, checksums/signatures, and automated doc hosting. | Third-party packages can be published, installed, and built reproducibly. |
| **5. 3D physics & graphics** | Official `ysharp.physics3d` wrapper (Jolt Physics C API) and expanded `ysharp.gfx` 3D pipeline (shaders, meshes, PBR basics). | Demo 3D scene runs smoothly on Windows and Android. |
| **6. Native/custom app UI toolkit** | Retained-mode UI toolkit beyond Dear ImGui (layout, theming, text shaping, touch gestures, accessibility). | Same app UI looks polished on desktop and touch devices. |

### Not in v3
- Breaking v1/v2 core safety principles (`S1`–`S12` stay intact).
- Adding lifetime annotations or implicit conversions.
- Writing a full C++ direct FFI parser (keep C wrapper interop).
