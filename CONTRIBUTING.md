# Contributing to Y# (YSharp)

Thanks for your interest in Y#! The project is currently in the **design and early bootstrap** stage.

## Before you contribute
1. Read [`Plan/00-README.md`](Plan/00-README.md) and [`Plan/01-goal-and-principles.md`](Plan/01-goal-and-principles.md).
2. Keep scope focused: every new language feature should be justified by a real example program.
3. For larger design changes, open a GitHub issue first before writing a large PR.

## Workflow
- Fork the repository and create a branch from `main`.
- Keep pull requests small and focused on one change or spec section.
- When changing language rules or safety checks in `ysc`:
  - Build with `scripts\build.bat` (must succeed with `/std:c++20 /W4` and zero warnings).
  - Run `python scripts\test.py` and keep all pass/fail tests green.
  - Update the corresponding doc in `Plan/`.
  - Cite the relevant safety rule (`S1`–`S12` in [`Plan/22-safety-rules.md`](Plan/22-safety-rules.md)).
  - Add both passing (`tests/pass/NN_name.ys` with `// expect_exit: N`) and rejected (`tests/fail/NN_name.ys` with `// expect_error: E####`) test cases.
- Update [`CHANGELOG.md`](CHANGELOG.md) for notable changes.

## Licensing
By contributing, you agree that your contributions will be dual-licensed under the [MIT License](LICENSE-MIT) and the [Apache License, Version 2.0](LICENSE-APACHE).
