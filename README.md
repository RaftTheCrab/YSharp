# Y# (YSharp)

A general-purpose, compiled, low-level programming language with **C-style syntax, safety by default, no lifetime annotations, and AI-friendly tooling**.

> **Status:** Planning stage (Phase 0 complete — no compiler yet).

## Why Y#?
- **Familiar, simple syntax:** C-style code, braces required, no preprocessor, no macros, no implicit conversions.
- **Safety without lifetimes:** Single ownership, explicit `mut` and `take`, scoped accessors, checked `Pool<T>`/`Handle<T>`, exhaustive `match`, bounds/overflow checks, and explicit `unsafe` blocks.
- **Built for humans and AI:** Every compiler command is planned to emit structured `--json` diagnostics, compact API inspection (`ysharp inspect`), and a token-budgeted `AI_GUIDE.md`.
- **Pragmatic compiler path:** Bootstrap compiler (`ysc`) in C++20 targeting standard C17 (Windows and Android in v1); self-hosted with own x86-64/ARM64 backends planned for v2.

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
