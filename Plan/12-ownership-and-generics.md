# Ownership, generics, and modules (v1 design)

This document resolves the core Phase 0 semantic questions so `ysc` has unambiguous rules to enforce.

## 1. Copy vs. move semantics
Every value has a single owner. Assigning (`b = a`), returning, or passing with `take` either **copies** or **moves** the value:

- **Copy types** (bitwise-copied, original remains valid):
  - All primitive numbers (`int`, `float`, `int8`..`uint64`, `usize`), `bool`.
  - `Handle<T>` (a generational index, e.g. index + generation).
  - Fixed arrays `T[N]` where `T` is a copy type.
  - User `struct` or `enum` explicitly marked `copy` (allowed only if all fields are copy types).
- **Move types** (default for `struct`, `enum`, `string`, `List<T>`, `Pool<T>`, `Task<T>`):
  - Assigning or passing by `take` transfers ownership and marks the source variable **uninitialized/moved**.
  - Using a moved variable is a compile error (`E0301: use of moved value`).
  - Deep copies are always explicit via `.clone()`, never implicit.

```
copy struct Vec2 { float x; float y; }

Vec2 a = { x: 1.0, y: 2.0 };
Vec2 b = a;              // copied; both a and b are valid

struct Player { string name; int score; }

Player p1 = { name: "Ana", score: 5 };
Player p2 = p1;          // moved; p1 can no longer be used
```

## 2. Temporary references (no lifetime annotations)
Parameters and local bindings follow **second-class references** (inspired by Hylo/Vale): references can be passed *down* into calls or scoped blocks, never stored in structs/enums or returned.

| Passing mode | Function signature | Call site | Caller keeps ownership? | Callee can mutate? |
| --- | --- | --- | --- | --- |
| Read-only borrow (default) | `void show(Player p)` | `show(hero)` | Yes | No |
| Exclusive mutable borrow | `void heal(mut Player p)` | `heal(mut hero)` | Yes | Yes |
| Ownership transfer | `void add_player(take Player p)` | `add_player(take hero)` | No (moved) | Yes (owns it) |

- **Call-site symmetry:** Plain function calls require `mut` and `take` at the call site (`heal(mut hero)`, `add_player(take hero)`). Method calls use dot syntax (`hero.heal(10)`); the receiver must be a `mut`-capable place, and the method signature (`mut self` / `take self`) makes the mutation or move explicit.
- **Closures:** Not in v1 (revisit move-only closures in v2). Plain function pointers `fn(int) -> int` are allowed.

### Law of exclusivity
Within a call or scoped binding (`if opt |mut val| { ... }`):
- A variable may have **any number of simultaneous read-only borrows**, OR **exactly one `mut` borrow**, never both at the same time.
- Because borrows never outlive the statement or block they are created in, the compiler checks exclusivity locally without lifetime annotations.

## 3. Memory, pools, and arenas
- **Scope cleanup (RAII):** When an owned value goes out of scope (and was not moved), the compiler emits its cleanup/free call in reverse declaration order.
- **Pools and handles:** Self-referential or graph-like data (entities, UI nodes) lives in `Pool<T>` and is referenced via `Handle<T>`. `pool.get(h)` returns `T?` (or yields `|mut item|` in an `if` block), checking the generation counter at run time.
- **Arenas:** `Arena` provides fast bump allocation for frame/phase data. Allocations from an arena are explicit (`arena.alloc<T>(...)` or `List<T>.in(mut arena)`), and all memory is freed together when the `Arena` goes out of scope or `.reset()` is called.

## 4. Generic constraints (`interface`)
Generic type parameters can require capabilities using `interface`:

```
interface Ordered {
    bool less_than(Self other);
}

impl Ordered for int {
    bool less_than(int other) { return self < other; }
}

T largest<T: Ordered>(T a, T b) {
    if a.less_than(b) { return b; }
    return a;
}
```
- **Monomorphization:** `ysc` type-checks the generic body against the `interface` methods, then generates one specialized copy per concrete type used.
- **Operator overloading:** Restricted to built-in math/comparison interfaces (`Add`, `Sub`, `Mul`, `Div`, `Eq`, `Ordered`) so operators cannot be abused for unrelated side effects.

## 5. Modules and imports
- **File = Module:** Every `.ys` file is a module. File paths map to module paths relative to `src/` (e.g., `src/game/player.ys` is `game.player`).
- **Visibility:** All top-level declarations (`struct`, `enum`, `interface`, `fn`/functions, `const`) are **private to the module** by default. Prefix with `pub` to export.
- **Imports:**
  - `import std.io;` -> access via `io.print(...)`.
  - `import game.player as player;` -> explicit alias.
  - `import c "SDL3/SDL.h" as sdl;` -> C header import (symbols require `unsafe`).
- **No cycles:** Module imports must form a directed acyclic graph (DAG); circular imports are a compile error.
