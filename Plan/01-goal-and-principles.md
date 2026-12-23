# Goal and principles

Y# is for tools, applications, servers, games and system software. UI, graphics and physics are optional official libraries.

**Pitch:** C-style code, safety by default, and no lifetime annotations.

Version 1 succeeds if real tools and small games can be built with it on Windows and Android.

## Principles
- **One obvious way.** One way to handle errors, one official formatter. (`str` as a short form of `string` is a deliberate exception.)
- **Nothing hidden.** No implicit conversions, exceptions or syntax-rewriting macros; allocation is visible in the type.
- **Readable locally.** Signatures show types, mutation and possible errors.
- **Simple grammar** for tools, editors and AI.
- **Machine-readable compiler.** Every error has a code, location and suggested fix, also as JSON.
- **Familiar syntax.** People and AI already know C-like code.
