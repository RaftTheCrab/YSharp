# Numbered safety rules (`S1`–`S12`)

Every `tests/fail/*.ys` case and every entry in `errors/catalog.toml` cites one rule below. Safe Y# guarantees memory safety and data-race freedom in code without `unsafe`, provided the compiler and C runtime obey these rules.

| Rule | Name | Statement | Error code(s) |
| --- | --- | --- | --- |
| **S1** | Definite initialization | Every local variable must be assigned before it is read. Exception: `T?` starts as `none`. | `E0304` |
| **S2** | Single ownership | Every value of a move type has exactly one owner. Copying happens only for `copy` types or explicit `.clone()`. | `E0301` |
| **S3** | Explicit call-site transfer | Plain function arguments passed to `mut` or `take` parameters must write `mut` or `take` at the call site. Method calls (`p.heal(10)`) require a mutable receiver place. | `E0302` |
| **S4** | No use after move | After a value is moved (assignment, `take` argument, `take self`, `return`, or `Channel.send`), the source binding is dead on every path where the move may have happened. | `E0301` |
| **S5** | Law of exclusivity | In a single call or scoped block (`access`, `if opt \|mut v\|`, `for mut x`), a root place may have any number of read-only borrows OR exactly one `mut` borrow, never both. | `E0303` |
| **S6** | No escaping borrows | Borrows and scoped accessor bindings cannot be stored in structs, enums, containers, globals, or returned from functions. | `E0306` |
| **S7** | No global mutable state | Top-level variables must be `const`. | `E0307` |
| **S8** | Bounds and overflow checks | Array/list indexing is checked at compile time when constant, otherwise at runtime (`ys_bounds_check`). Safe integer `+`, `-`, `*`, `/` trap on overflow or division by zero. | `E0402` (static) / runtime trap |
| **S9** | Optionals and errors cannot be ignored | `T?` must be unwrapped (`else` or `if opt \|v\|`) before using `T`. `T ! E` must be handled (`try` or `else`) before using `T`. | `E0202` |
| **S10** | Exhaustive `match` | Every `match` expression/statement must cover every variant of the scrutinee's type (guarded arms do not count). | `E0401` |
| **S11** | Data-race freedom (`Send`) | Only `Send` types may be captured by `spawn` or sent over `Channel<T>`. `ptr<T>`, `Handle<T>`, and `Arena` are not `Send`. | `E0305` |
| **S12** | Explicit `unsafe` boundary | Dereferencing/offsetting `ptr<T>`, casting pointers to/from integers, and calling `import c` functions are allowed only inside `unsafe { ... }`. | `E0501`, `E0502` |

> **Note:** In the current bootstrap compiler (`ysc`), `E0308` is also emitted for mutating or reassigning `const` bindings, `const` lists, and read-only `for x in list` loop variables. `E0502` is emitted for calling `import c` functions outside `unsafe { ... }`. `E0305` and `E0306` are not emitted yet.

---

## Escape-hatch audit (supporting S6)
Every construct that could smuggle a borrow out of its scope is accounted for:

| Potential escape path | How Y# blocks it |
| --- | --- |
| Returning a borrow from a function | Grammar has no borrowed return type (`S6`). |
| Storing a borrow in a `struct` / `enum` field | Struct/enum fields hold owned values only (`S6`). |
| Storing a borrow inside `List<T>` / `Map<K, V>` | Collections own their elements (`S6`). |
| Capturing a borrow in a closure | No closures in v1; v2 closures are move-only (`S6`). |
| Writing a borrow to a global variable | No mutable globals (`S7`). |
| Passing a borrow across `spawn` / `Channel<T>` | `spawn` and `Channel.send` accept `take` + `Send` only (`S11`). |
| Container mutation invalidating an active accessor borrow | Root container is borrowed for the whole `access` block (`S5`). |
| Raw pointer cast or C call | Requires `unsafe { ... }` (`S12`). |

## Conservative branch-merge rule (for S1 and S4)
After an `if`/`else` or `match`:
- If a variable is **moved on any branch** (and not reassigned afterward on that branch), it is treated as **moved** after the join point.
- If a variable is **uninitialized on any branch**, it is treated as **uninitialized** after the join point.
- Inside a loop, moving a variable without reassigning it before the next iteration is rejected (`E0301`).
