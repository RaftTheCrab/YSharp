# Risks
- **Scope creep:** every feature must be needed by an example program.
- **Similar to Zig, Odin or Rust:** try them and write down what Y# does better.
- **Safety design:** hardest part; test it early.
- **AI does not know a new language:** ship the reference and examples.
- **Name:** search for existing "Y#" projects before publishing.

# Still to decide
Final review of the v1 spec (`12`, `13`, `14`) against real example programs.
(Resolved in drafts: generic `interface` constraints, file-based modules/imports, copy-vs-move rules, EBNF grammar, `ysc` pipeline, versioning rules (`0.x.y` SemVer), and dual-license MIT OR Apache-2.0 in `19`.)

# First two weeks (done — bootstrap running)
1. Write 10 small programs in Y#, tools as well as games. (21 pass + 30 fail tests in `tests/`.)
2. Write safety rules with passing and rejected examples. (`Plan/22-safety-rules.md`, `tests/fail/`.)
3. Learn variables, functions, if and loops. (Implemented in `ysc`.)
4. Build `1 + 2 * 3` to C and run it. (Implemented; `scripts\build.bat` + `python scripts\test.py`.)
