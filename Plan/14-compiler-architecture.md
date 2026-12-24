# Bootstrap compiler (`ysc`) architecture and test harness

`ysc` is written in C++20 (MSVC `/std:c++20 /EHsc /W4`) and compiles Y# to standard C17 (`/std:c17 /W4`).

## 1. Repository layout
```
ysharp/
  CMakeLists.txt          # or build.bat for cl.exe
  src/
    main.cpp              # CLI entry: check, build, run, test, --json
    diag.hpp / .cpp       # Error codes, spans, human + JSON formatting
    lexer.hpp / .cpp      # UTF-8 tokenizer with SourceSpan
    ast.hpp               # Arena-allocated AST nodes
    parser.hpp / .cpp     # Recursive-descent + Pratt expression parser
    sema.hpp / .cpp       # Name resolution, type checking, monomorphization
    safety.hpp / .cpp     # Move tracking, mut exclusivity, match exhaustiveness, unsafe
    ir.hpp / .cpp         # Lowered typed IR (explicit drops, checks, Result/Optional)
    codegen_c.hpp / .cpp  # C17 emitter with #line directives
  runtime/
    ys_runtime.h          # Checked arithmetic, bounds trap, Arena, String, List, Pool
  tests/
    pass/                 # Programs that must compile and match expected exit/stdout
    fail/                 # Programs that must be rejected with a specific error code
```

## 2. Compiler pipeline
1. **Lexer:** Produces tokens with `(file_id, line, col, offset, length)`. Never allocates strings per identifier; uses `std::string_view` into the loaded source buffer.
2. **Parser:** Recursive-descent for declarations/statements and Pratt parsing for expressions. Recovers at `;` and `}` so multiple syntax errors can be reported in one pass.
3. **Name & Module Resolution:** Builds the module DAG, checks `pub` visibility, and resolves `import c "..."` headers.
4. **Type Checker & Monomorphizer:**
   - Infers generic type arguments and checks `interface` constraints.
   - Emits concrete specializations (e.g., `Pair_int`, `largest_float`).
   - Enforces no implicit conversions.
5. **Safety & Ownership Checker:**
   - **Definite initialization:** Every variable (except `T?`, which defaults to `none`) must be initialized before read.
   - **Move tracking:** Tracks variable state (`Uninitialized`, `Initialized`, `Moved`) per control-flow path; merges branches conservatively.
   - **Exclusivity:** Rejects overlapping `mut` borrows or `mut` + read borrows in the same call or `|...|` block.
   - **Exhaustiveness:** Verifies `match` covers all `enum` variants.
   - **`unsafe` boundary:** Rejects `ptr<T>` dereference or C calls outside `unsafe { ... }`.
6. **Middle Form (IR):**
   - Control-flow graph (CFG) of basic blocks with typed temporaries.
   - Explicitly lowers:
     - Scope-exit `drop` calls (in reverse declaration order, skipping moved values).
     - Bounds checks (`ys_bounds_check(idx, len, file, line)`).
     - Overflow-checked integer ops (`ys_add_i32`, etc.).
     - `T?` to `{ bool has_value; T value; }` and `T ! E` to `{ bool is_ok; union { T ok; E err; }; }`.
7. **C17 Codegen:**
   - Emits `#line <ys_line> "<ys_file>"` before statements so C compiler errors and debuggers map back to `.ys` lines.
   - Mangles Y# symbols deterministically (`ys_mod__fn_name`) to avoid collisions with C keywords or libc symbols.

## 3. Machine-readable diagnostics (`--json`)
Every compiler error has a stable code (`E0001`–`E0999`), span, message, and optional suggested fix:
- `E01xx`: Lexer / syntax errors
- `E02xx`: Type & generic constraint errors
- `E03xx`: Ownership, move, and `mut` exclusivity errors
- `E04xx`: Control flow (`match` exhaustiveness, missing `return`)
- `E05xx`: `unsafe` and C interop errors

```json
{
  "code": "E0301",
  "severity": "error",
  "file": "src/main.ys",
  "line": 12,
  "column": 14,
  "message": "use of moved value 'hero'",
  "fix": "pass 'hero' by borrow instead of 'take', or call 'hero.clone()'"
}
```

## 4. Test harness
Every test file carries header comments specifying expected behavior:
- **Pass test (`tests/pass/01_arith.ys`):**
  ```
  // expect_exit: 7
  int main() { return 1 + 2 * 3; }
  ```
- **Fail test (`tests/fail/01_use_after_move.ys`):**
  ```
  // expect_error: E0301
  ...
  ```
- **Runner:** A single script builds `ysc`, runs all `tests/fail/*.ys` (verifying `ysc --json` reports the expected error code), compiles all `tests/pass/*.ys` to C17 + `.exe` with `cl`, executes them, and checks exit codes and stdout.

## 5. First implementation milestone (completed)
1. `diag`, `lexer`, `parser`, `codegen_c` supporting `int main() { return 1 + 2 * 3; }`.
2. `cl /std:c++20 /EHsc /W4` builds `ysc.exe`.
3. `ysc.exe` emits `out.c`, `cl /std:c17 /W4 out.c` builds `out.exe`, and `out.exe` exits with code `7`.

## 6. Current bootstrap layout (`compiler/bootstrap/`)
The planned layout in section 1 is the long-term target. Today, the working bootstrap compiler lives in:
- `compiler/bootstrap/libysc/`: `ast.hpp`, `diag.{hpp,cpp}`, `lexer.{hpp,cpp}`, `parser.{hpp,cpp}`, `c_interop.{hpp,cpp}`, `generics.{hpp,cpp}`, `sema.hpp`, `sema_types.hpp` (shared type-string helpers), `sema.cpp`, `codegen_internal.hpp` (shared codegen context), `codegen_types.cpp` (type helpers), `codegen_iface.cpp` (interface typedefs and dynamic dispatch), `codegen_c.{hpp,cpp}` (core C17 emitter).
- `compiler/bootstrap/cli/main.cpp`: CLI accepting `ysc <input.ys> [-o <out.c>] [--json] [-h|--help]`.
- `runtime/include/ys_runtime.h`: C17 runtime (`ys_panic`, `ys_bounds_check`, checked `i32`/`i64` ops, `<math.h>`, `ys_string`, `ys_arena_t`, `ys_list_t`).
- `scripts/build.bat` (builds `build/ysc.exe`, `/std:c++20 /W4`) and `scripts/test.py` (45 pass + 61 fail = 106 passing tests).
- **Emitted error codes:** `E0101`–`E0104`, `E0106`–`E0107`, `E0201`–`E0204`, `E0301`–`E0308`, `E0401`–`E0402`, `E0501`–`E0502`, `E0601`–`E0603`.
- **Note:** `errors/catalog.toml`, `tools/ysfmt.py`, `tools/yslsp.py` (Stages 1–5), `tools/ysharp.py`, `Task<T>`, `Channel<T>`, generic `interface` constraints, and optional `cl /EP` C header preprocessing are all in place. Separate `safety.cpp` / `ir.cpp` passes remain a future refactor.
