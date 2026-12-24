# Y# (YSharp): Project Plan

A general-purpose, compiled, low-level language like C, C++ and Rust: C-style code, Rust-level memory safety as the goal, easier than Rust, readable by people and AI. Early bootstrap stage, 23 December 2026: `ysc` (C++20 → C17) is in `compiler/bootstrap/` with 106/106 tests passing (see `README.md` and `Plan/09-roadmap-and-versions.md`).

| File | Contents |
| --- | --- |
| 01-goal-and-principles.md | What Y# is and the rules it follows |
| 02-syntax-and-types.md | How code looks |
| 03-memory-and-safety.md | Safety rules with examples |
| 04-concurrency-and-system.md | Tasks and system programming |
| 05-compiler-and-machine-code.md | Building the compiler and becoming independent |
| 06-libraries.md | Standard and optional libraries |
| 07-platforms-and-interop.md | App outputs and other languages |
| 08-developer-tools-and-ai.md | Commands, project files, AI and beginner support |
| 09-roadmap-and-versions.md | Phases, versions, what waits |
| 10-testing-and-project.md | How to check the work |
| 11-risks-and-first-steps.md | Risks and what to do first |
| 12-ownership-and-generics.md | Ownership, copy vs. move, generics, and modules |
| 13-v1-language-spec.md | v1 language specification and EBNF grammar |
| 14-compiler-architecture.md | Bootstrap compiler (`ysc`), IR, diagnostics, and test harness |
| 15-ai-agentic-workflow.md | AI agent loop, JSON schemas, `AI_GUIDE.md`, MCP, and benchmark |
| 16-examples-and-safety-tests.md | Passing example programs and rejected safety test cases |
| 17-stdlib-and-runtime.md | Standard library APIs (`std.*`) and C17 runtime (`ys_runtime.h`) |
| 18-c-interop-and-concurrency.md | `import c`, `Task<T>`/`Channel<T>`, `Send` rules, and C17 ABI |
| 19-platforms-wrappers-and-governance.md | `project.ysp`, Windows/Android builds, safe wrappers, and license |
| 20-design-review-and-language-gaps.md | Contradictions found, scoped accessors, methods, patterns, errors, soundness plan |
| 21-tooling-formatter-editor-and-errors.md | Formatter, LSP, error catalog, debugging, resumable builds & auto cache GC, CI |
| 22-safety-rules.md | Numbered safety rules (`S1`–`S12`), escape-hatch audit, branch merge |
| 23-v2-and-v3-roadmap.md | Detailed v2 (self-hosting, own backends, `no_std`, net) and v3 (Linux/macOS, async, packages) plans |
