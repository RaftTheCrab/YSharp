# AI agentic workflow: full design and plan

Y# is designed from the ground up so AI coding agents can write, verify, and repair code in a fast, deterministic loop without guessing hidden rules or loading large amounts of source context.

---

## 1. Core design contract for AI agents
1. **Low-ambiguity grammar:** One error model (`T ! E` + `try` / `else`), one formatter, explicit `mut` and `take` at call sites, and no macros or implicit conversions.
2. **Closed-loop compiler feedback:** Every compiler command supports `--json` with stable error codes, multi-span context (e.g. error site + move site), and machine-applicable text edits.
3. **Minimal context footprint:** Agents read `AI_GUIDE.md` (<= 2,000 tokens) plus `ysharp inspect` signatures instead of reading full implementation files.
4. **Fast check-before-build:** `ysharp check --json` runs lexing, parsing, type checking, and safety analysis in-memory without invoking the C17 compiler or linker.

---

## 2. The agent write–check–fix loop

```
  [1. Orient]     Read AI_GUIDE.md + project.ysp + `ysharp inspect --json`
       │
       ▼
  [2. Edit]       Write or patch `.ys` source and `test` blocks
       │
       ▼
  [3. Check]      Run `ysharp check --json`
       │
       ├── status == "error" ──► Parse `diagnostics[]`, apply `applicable_edits`
       │                         or read `ysharp explain <code>`, loop to [2]
       ▼
  [4. Test]       Run `ysharp test --json`
       │
       ├── failed > 0 ─────────► Inspect `failure` (expected/actual/stdout), loop to [2]
       ▼
  [5. Format]     Run `ysharp format` (canonical style)
       │
       ▼
  [6. Build]      Run `ysharp build --target <platform> --json` (final verification)
```

### Agent loop guardrails
- **Max repair budget:** Cap autonomous fix loops at 5 iterations per task before surfacing a structured blocker to the user.
- **No silent `unsafe`:** Agents must never wrap failing ownership/bounds code in `unsafe { ... }` to silence safety errors unless the user explicitly requested unsafe code.
- **Check before build:** Always run `ysharp check --json` before `ysharp build` to avoid slow C17 compilation on invalid code.

---

## 3. CLI surface and JSON schemas

### 3.1 `ysharp check --json [--file <path>]`
Runs the full frontend + safety checker and outputs a single JSON object to stdout.

```json
{
  "schema_version": 1,
  "status": "error",
  "duration_ms": 14,
  "diagnostics": [
    {
      "code": "E0301",
      "severity": "error",
      "message": "use of moved value 'hero'",
      "span": {
        "file": "src/main.ys",
        "start_line": 14,
        "start_col": 10,
        "end_line": 14,
        "end_col": 14
      },
      "notes": [
        "'Player' is a move type; passing with 'take' transfers ownership."
      ],
      "related": [
        {
          "message": "value moved here",
          "span": {
            "file": "src/main.ys",
            "start_line": 12,
            "start_col": 16,
            "end_line": 12,
            "end_col": 20
          }
        }
      ],
      "suggested_fixes": [
        {
          "title": "Clone 'hero' before moving",
          "confidence": "high",
          "applicable_edits": [
            {
              "file": "src/main.ys",
              "start_line": 12,
              "start_col": 16,
              "end_line": 12,
              "end_col": 20,
              "replacement": "hero.clone()"
            }
          ]
        }
      ]
    }
  ]
}
```

### 3.2 `ysharp inspect <module_or_file> --json` (and `--compact`)
Extracts only public APIs (`pub` structs, enums, interfaces, functions, constants, and doc comments), stripping function bodies so agents can understand a module in ~100 tokens instead of ~1,500.

Compact text output (`ysharp inspect game.player --compact`):
```
module game.player

pub struct Player { string name; int score; }
pub enum PlayerError { NotFound, InvalidScore }

pub void heal(mut Player p, int amount)
pub Player ! PlayerError load_player(string path)
```

JSON output (`ysharp inspect game.player --json`):
```json
{
  "schema_version": 1,
  "module": "game.player",
  "types": [
    {
      "kind": "struct",
      "name": "Player",
      "copy": false,
      "fields": [
        { "name": "name", "type": "string" },
        { "name": "score", "type": "int" }
      ]
    }
  ],
  "functions": [
    {
      "name": "heal",
      "return_type": "void",
      "error_type": null,
      "params": [
        { "mode": "mut", "type": "Player", "name": "p" },
        { "mode": "borrow", "type": "int", "name": "amount" }
      ]
    }
  ]
}
```

### 3.3 `ysharp explain <error_code> --json`
Returns a self-contained explanation for any `E0xxx` code so an agent never needs external docs to understand a rule:
- `rule`: Short plain-English rule summary.
- `bad_example`: Minimal failing Y# snippet.
- `good_example`: Minimal fixed Y# snippet.

### 3.4 `ysharp test --json [--filter <pattern>]`
Discovers and runs built-in `test "description" { ... }` blocks across `src/` and `tests/`.

```json
{
  "schema_version": 1,
  "status": "failed",
  "summary": { "total": 4, "passed": 3, "failed": 1, "skipped": 0 },
  "duration_ms": 42,
  "tests": [
    {
      "name": "heal increases player score",
      "file": "tests/player_test.ys",
      "line": 8,
      "status": "passed",
      "duration_ms": 1
    },
    {
      "name": "pool get returns none after remove",
      "file": "tests/player_test.ys",
      "line": 15,
      "status": "failed",
      "duration_ms": 2,
      "failure": {
        "file": "tests/player_test.ys",
        "line": 19,
        "message": "assertion failed: expected none, got Player",
        "stdout": ""
      }
    }
  ]
}
```

### 3.5 `ysharp doc-index --json`
Lists all standard library and project modules with a one-line summary and exported symbol count, helping an agent pick which module to `inspect` next.

---

## 4. `AI_GUIDE.md` specification (<= 2,000 tokens)
Every `ysharp new <name>` project includes a generated `AI_GUIDE.md` at the repo root. It is strictly budgeted to fit in <= 2,000 tokens and contains:
1. **Project commands:** Exact `ysharp check --json`, `ysharp test --json`, `ysharp inspect`, and `ysharp format` invocations.
2. **Syntax quick-reference:** Types (`int`, `float`, `bool`, `string`/`str`, `T[N]`, `T?`, `T ! E`), `struct`, `enum`, `match`, `for i in 0..n`, `if opt |val|`.
3. **Ownership & borrowing rules:**
   - Default params borrow (read-only); `mut` borrows exclusively (must write `mut` at call site too); `take` moves ownership.
   - Primitives, `Handle<T>`, and `copy struct` copy; everything else moves unless `.clone()` is called.
   - Never return or store references; use `Pool<T>` + `Handle<T>` for graphs/entities.
4. **Top 8 compiler errors & fixes:** Quick lookup table for `E0201` (implicit conversion), `E0301` (use after move), `E0302` (missing `mut` at call site), `E0303` (overlapping `mut` borrow), `E0401` (non-exhaustive `match`), etc.

---

## 5. Agent tooling & MCP integration (`ysharp mcp`)
In addition to CLI `--json` flags, `ysharp` can run as a local stdio MCP server (`ysharp mcp`) for agentic IDEs (Antigravity, Claude Code, Cursor):
- **Tools exposed:**
  - `ys_check(file?)` -> wraps `ysharp check --json`
  - `ys_test(filter?)` -> wraps `ysharp test --json`
  - `ys_inspect(module)` -> wraps `ysharp inspect --json`
  - `ys_explain(code)` -> wraps `ysharp explain --json`
  - `ys_format(file?)` -> wraps `ysharp format`
- **Resources exposed:**
  - `ysharp://ai-guide` -> returns `AI_GUIDE.md`
  - `ysharp://doc-index` -> returns `ysharp doc-index --json`

---

## 6. 30-task AI benchmark suite (`bench/ai/`)
To measure objectively how well AI models write Y#, maintain a 30-task benchmark suite with automated grading:

| Category | Tasks | What it tests |
| --- | --- | --- |
| 1. Core syntax & control flow | 5 | Variables, `const`, `for 0..n`, `if`/`else`, explicit numeric casts |
| 2. Ownership & borrowing | 5 | `mut` call-site markers, `take` moves, `.clone()`, exclusivity errors |
| 3. Optionals & errors | 5 | `T?`, `if opt \|v\|`, `T ! E`, `try`, `else` fallbacks |
| 4. Enums, `match`, generics | 5 | Tagged unions, exhaustive `match`, `interface` + `impl`, `largest<T>` |
| 5. Collections, pools, arenas | 5 | `List<T>`, `Map<K, V>`, `Pool<T>`/`Handle<T>`, `Arena` |
| 6. Multi-file & mini-apps | 5 | `pub` imports, `test` blocks, small CLI parser, 2D entity loop |

### Benchmark runner & metrics
1. Give the model `AI_GUIDE.md` + task prompt + empty starter file.
2. Allow up to 3 iterations: `write -> ysharp check --json -> ysharp test --json -> fix`.
3. Record and track over time:
   - **Pass@1:** Passes `check` and `test` on first attempt.
   - **Pass@3:** Passes within 2 compiler-guided repair turns.
   - **Mean repair turns** and **total tokens used**.
   - **Top error codes:** Which `E0xxx` codes models hit most often—used to refine `AI_GUIDE.md`, syntax ergonomics, and `suggested_fixes`.

---

## 7. Implementation roadmap for AI workflow features
| Feature | Target phase | Done when |
| --- | --- | --- |
| `ysharp check --json` with `E0xxx` + spans | Phase 1–2 | Validated by `tests/fail/*.ys` runner |
| `related` spans + `applicable_edits` in JSON | Phase 3 | Ownership/borrow errors include machine-applicable fixes |
| `ysharp inspect --json` & `--compact` | Phase 2 | Prints public signatures for stdlib and user modules |
| `ysharp explain <code> --json` | Phase 3 | All `E01xx`–`E05xx` codes have examples |
| Built-in `test` blocks + `ysharp test --json` | Phase 3 | Test runner outputs per-test JSON results |
| `AI_GUIDE.md` template + `ysharp doc-index` | Phase 7 | Generated by `ysharp new`, verified <= 2,000 tokens |
| 30-task AI benchmark + `ysharp mcp` | Phase 7 | Baseline Pass@1 / Pass@3 scores recorded |
