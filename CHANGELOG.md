# Changelog

All notable changes to this project will be documented in this file.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project uses [Semantic Versioning](https://semver.org/) (`0.x.y` before v1.0).

## [Unreleased]

### Added
- Complete Phase 0 planning documents (`Plan/00-README.md` through `Plan/23-v2-and-v3-roadmap.md`):
  - Language principles, v1 spec, and EBNF grammar
  - Ownership, copy-vs-move, generics, modules, and scoped accessors
  - Numbered safety rules (`S1`–`S12`) and escape-hatch audit
  - Bootstrap compiler (`ysc`) architecture (C++20 → C17)
  - AI agentic workflow (`--json` diagnostics, `inspect`, `explain`, `AI_GUIDE.md`, MCP, 30-task benchmark)
  - Example programs, `tests/fail/` safety cases, stdlib/runtime contract, C interop, concurrency, platforms, wrappers, and v2/v3 roadmaps
- Repository basics: `.gitignore`, dual `MIT` / `Apache-2.0` licenses, `README.md`, `CONTRIBUTING.md`, `CODE_OF_CONDUCT.md`, `SECURITY.md`, and GitHub issue/PR templates.
