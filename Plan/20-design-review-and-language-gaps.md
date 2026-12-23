# Design review and language gaps

A cross-check of docs 02, 12, 13, 16, 17 and 18. It lists contradictions and missing features, each with a proposed resolution. Items marked **DECIDE** need the project owner's confirmation before `ysc` implements them.

---

## 1. Contradictions found in the drafts

| # | Problem | Where | Resolution |
| --- | --- | --- | --- |
| 1 | References cannot be returned or stored (03, 12), yet `pool.get(h)`, `list.get(i)` and `map.get(k)` return `T?` (17). Returning `T?` would copy or move the element. | 03 vs 17 | Introduce **scoped accessors** (section 2). `get` is not an ordinary function. It is used only in `if x.get(k) \|v\| {}` or `x.get(k) else ...` forms. |
| 2 | `impl Ordered for int` exists for interfaces, but there is no syntax for ordinary methods on a struct (`p.heal()`, `Pool<T>.new()`, `items.push(1)`). | 13 grammar | Add inherent `impl Type { ... }` blocks (section 3). |
| 3 | `test "name" { }`, `assert`, `@repr(C)` and `Type.new()` static calls are used in examples but missing from the grammar. | 16, 18 vs 13 | Add them to the grammar (section 6). |
| 4 | `pattern` is used in `match_arm` but never defined. | 13 | Define patterns (section 4). |
| 5 | Doc 01 says "no hidden allocations", but `string` concatenation, `List.push` and `Map.insert` allocate. | 01 vs 17 | Reword the principle to "allocation is visible in the type" (see section 7). Allocating types (`string`, `List`, `Map`, `Pool`) are the only way to allocate. Operators never allocate. |
| 6 | `int ! ParseError` in the spec, but `read_age` in doc 16 uses `conv.ParseError` as the error type. Error-type conversion on `try` is undefined. | 13 vs 16 | Rule: `try` requires the callee's error type to be **identical** to the caller's. Mapping is explicit with `else` + `fail` (section 5). |
| 7 | `E0302` is "missing `mut` at call site", but doc 12 does not say whether `take` is also written at the call site. | 12 vs 15 | **Decided:** yes, `take` is written at the call site too (`add_player(take p)`), for symmetry with `mut`. |
| 8 | Doc 14 puts "no cycles in module imports" in the resolver, but `Pool`/`Handle` graphs of types across modules need mutual type references. | 12 | Cycles are forbidden between **modules**. Types inside one module may reference each other freely. |

---

## 2. Scoped accessors (fixing contradiction 1)
Y# has no stored or returned references. Access to an element inside a container is granted **only for the duration of a block** (the "yield" model used by Hylo and Swift).

```
if enemies.get(h) |mut e| { e.hp -= 25; }     // borrow lives inside the block
if scores.get("ana") |s| { io.print(s); }     // read-only borrow
int hp = enemies.get(h) |e| e.hp else 0;       // expression form: copy a field out
```

Rules:
1. An accessor is declared with the `access` keyword in `impl` blocks. It yields one borrow, then runs the caller's block: `access T? get(Handle<T> h)`.
2. Inside the block, the container itself is borrowed. Mutating it (for example `enemies.add(...)`) is rejected with `E0303`. This prevents invalidation while a borrow is alive.
3. `list[i]` is sugar for an accessor and is allowed as an expression only if the element is a copy type. For move types, write `list.get(i) |x| ...` or `.clone()`.
4. The compiler lowers the block to C as a plain pointer used only inside the block. Nothing escapes, so the checker needs no lifetimes.

---

## 3. Methods
```
struct Player { string name; int hp; }

impl Player {
    pub Player new(string name) { return { name: name, hp: 100 }; }   // static: no self
    pub void heal(mut self, int amount) { self.hp += amount; }        // mutable borrow
    pub int hp_percent(self) { return self.hp; }                      // read-only borrow
    pub string into_name(take self) { return self.name; }             // consumes
}

Player p = Player.new("Ana");
p.heal(10);          // mut self at call site: `p.heal(10)` is allowed, see below
```
- **Decided (`mut` at method call sites):** functions use `heal(mut p)` and `add(take p)`, while method calls use the dot form `p.heal(10)` and the receiver must be a `mut`-capable place. The method signature (`mut self`) already shows the mutation. Doc 15's `E0302` applies to function arguments only.
- No inheritance. Interfaces (doc 12) give shared behavior. `impl Interface for Type` is the only way to extend a type from another module, and only if the type or the interface is defined in the current module (orphan rule).

---

## 4. Patterns (for `match`, `if let`-style binding)
```
pattern = "_"                                  // wildcard
        | literal                              // 1, "a", true
        | ident                                // binds the whole value
        | Variant [ "(" pattern { "," pattern } ")" ]
        | pattern "|" pattern                  // alternatives
        | pattern "if" expr ;                  // guard (guarded arms do not count toward exhaustiveness)
```
Nested patterns are allowed for enums and structs (`Some(Circle(r))`). Exhaustiveness uses the standard matrix algorithm; the `_` arm satisfies it.

---

## 5. Errors in more detail
- Error types are plain `enum`s. A function returns one error type.
- `try` needs an identical error type. To translate:
```
int ! AppError load(string path) {
    string text = read_text(path) else |e| fail AppError.Io(e);
    int n = parse_int(text) else |e| fail AppError.Parse(e);
    return n;
}
```
- `fail expr;` returns an error from a fallible function. `else |e| expr` binds the error.
- `main` may be declared `void ! E main()`; on error the runtime prints the error and exits with code 1.
- `assert(cond)` and `assert_eq(a, b)` trap in debug and test builds. In release they stay on (safety is not optional in v1). `panic("msg")` always traps.
- Panics are not catchable. A panic in a task terminates the program in v1.

---

## 6. Grammar additions to doc 13
```ebnf
top_decl     += test_decl | access_decl ;
test_decl     = "test" string_lit block ;
impl_decl     = "impl" type block_of_fns                     // inherent
              | "impl" ident "for" type block_of_fns ;       // interface
attribute     = "@" ident [ "(" attr_args ")" ] ;            // @repr(C), @packed, @inline
decl_prefix   = { attribute } [ "pub" ] ;
fail_stmt     = "fail" expr ";" ;
else_binding  = "else" [ "|" ident "|" ] ( expr | block ) ;
```

---

## 7. Features deliberately left out of v1 (with reasons)

| Feature | Decision | Reason |
| --- | --- | --- |
| Closures / lambdas | Not in v1. Plain function pointers `fn(int) -> int` are allowed. | Captures need lifetime or ownership rules that conflict with "no stored references". Revisit in v2 with move-only closures. |
| Slices (`Slice<T>`) | v1 has scoped slice **views** only (`list.view(a, b) \|s\| { ... }`). Not storable. | Same reason: a stored slice is a reference. |
| String formatting | `io.print(fmt("x={} y={}", x, y))`. `fmt` is a compiler-known function (not a macro) checked at compile time for argument count. | Gives AI and beginners an obvious way. |
| Tuples | Not in v1. Use a `struct`. | One obvious way. |
| `defer` | Not needed. Cleanup is automatic. | Fewer concepts. |
| Operator `+` on strings | Not in v1. Use `fmt` or `string.concat`. | Keeps allocation visible. |
| Variadic functions | Only `fmt` and `print`, built into the compiler. | Simple grammar. |
| Default/named arguments | Not in v1. | Simple grammar; struct literals cover options. |
| Global mutable variables | Not allowed. `const` globals only. | Threads share no mutable data. |
| Integer literal suffixes | None. Literals take their type from context, default `int`. | Fewer rules. |

---

## 8. Soundness plan for the safety model
The central claim ("Rust-level safety without lifetimes") must be tested, not assumed.
1. **Written rules:** doc 12 becomes a numbered rule list (`S1`... `Sn`). Every `fail` test cites the rule it checks.
2. **Escape hatches audit:** list every way a reference could escape (return, struct field, closure, channel, global, `unsafe`). Each needs a rejecting rule or a test.
3. **Fuzzing:** generate random programs from the grammar. Compile with `ysc`. Anything accepted must run under AddressSanitizer + UBSan (clang and MSVC `/fsanitize=address`) without a report.
4. **Differential review:** port 10 Rust borrow-checker error cases and 10 valid Rust programs; record what Y# rejects wrongly (too strict) or accepts wrongly (unsound).
5. **Outside review:** an experienced compiler or Rust developer reviews the rule list before the word "safe" is used publicly.
