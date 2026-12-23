# v1 Language specification and grammar

This spec defines the concrete syntax and static rules for Y# v1 so the lexer, parser, and type checker can be implemented without ambiguity.

## 1. Lexical structure
- **Encoding:** UTF-8 source files with `.ys` extension.
- **Comments:** `// line comment` and `/* block comment */` (nestable).
- **Identifiers:** `[a-zA-Z_][a-zA-Z0-9_]*`.
- **Keywords:**
  `const`, `mut`, `take`, `copy`, `pub`, `struct`, `enum`, `interface`, `impl`, `access`, `import`, `as`, `if`, `else`, `for`, `in`, `while`, `match`, `return`, `fail`, `break`, `continue`, `try`, `spawn`, `unsafe`, `test`, `true`, `false`, `none`, `void`, `Self`, `self`.
- **Literals:**
  - Integer: `42`, `1_000`, `0xFF`, `0b1010` (defaults to `int` when context-free, or matches target integer type).
  - Float: `3.14`, `1.0e-5` (defaults to `float`).
  - String: `"hello\n"` (UTF-8).
  - Bool: `true`, `false`.
  - Empty optional: `none`.

## 2. Types
- **Primitives:**
  - Signed integers: `int` (32-bit), `int8`, `int16`, `int32`, `int64`.
  - Unsigned integers: `uint8`, `uint16`, `uint32`, `uint64`, `usize` (pointer-sized).
  - Floating-point: `float` (32-bit), `float32`, `float64`.
  - Boolean: `bool`.
  - String: `string` (and `str` as its exact alias).
  - Empty return: `void`.
- **Compound & wrapper types:**
  - Fixed array: `T[N]` (e.g., `int[3]`), where `N` is a compile-time constant `usize`.
  - Optional: `T?` (starts as `none` if declared without initializer: `string? winner;`).
  - Fallible result: `T ! E` (function return type only in v1; `T` is success type, `E` is error type).
  - User types: `struct`, `enum`, `Handle<T>`, `Pool<T>`, `List<T>`, `Map<K, V>`, `Task<T>`.
  - Unsafe pointer: `ptr<T>` (can be declared/passed, dereferenced only inside `unsafe { ... }`).

## 3. Expressions and precedence
No implicit numeric conversions: `int` does not widen to `int64` or `float` automatically; write `float(score)` or `int64(count)`.
Integer overflow (`+`, `-`, `*`) traps at runtime in safe code; wrapping arithmetic uses explicit methods (e.g., `a.wrapping_add(b)`).

Precedence (highest to lowest):
1. Postfix: `expr(...)`, `expr[i]`, `expr.field`, `try expr` (or prefix `try expr`—see below; prefix `try` binds looser than `.` and `()` so `try parse_int(text)` parses as `try (parse_int(text))`).
2. Unary prefix: `!`, `-`, `~`, `try`, `spawn`.
3. Multiplicative: `*`, `/`, `%`.
4. Additive: `+`, `-`.
5. Shifts: `<<`, `>>`.
6. Bitwise: `&`, `^`, `|`.
7. Comparisons: `==`, `!=`, `<`, `<=`, `>`, `>=`.
8. Logical AND: `&&`.
9. Logical OR: `||`.
10. Fallback: `expr else fallback_expr` (unwraps `T?` or `T ! E`, evaluating `fallback_expr` only on `none` or error).
11. Range: `start..end` (half-open `[start, end)`).

## 4. Statements and control flow
- Every statement ends with `;` (except block-terminated `if`, `for`, `while`, `match`, `unsafe`).
- Braces `{ ... }` are always required.
- **Conditionals & unwrap:**
  - `if cond { ... } else { ... }`
  - `if opt_expr |val| { ... }` or `if opt_expr |mut val| { ... }` (binds inner value when present).
- **Loops:**
  - `for i in 0..10 { ... }`
  - `for item in list { ... }` (read-only borrow) or `for mut item in list { ... }` (mutable borrow).
  - `while cond { ... }`
- **Exhaustive `match`:**
  - `match expr { Variant(a, b) => stmt_or_block ... }`
  - Compiler rejects non-exhaustive `match` (`E0401: non-exhaustive match`).

## 5. Error handling (`!` / `try` / `else`)
- Functions that can fail declare `ReturnType ! ErrorType` (e.g., `int ! ParseError read_age(string text)`).
- `try expr` evaluates `expr`: if it succeeds, yields the `T` value; if it fails with `E`, immediately returns the error `E` from the enclosing function (requires compatible error type).
- `expr else default_val` (or `expr else { ... return ...; }`) handles the error or `none` locally and yields `T`.

## 6. `unsafe` blocks and C interop
- `unsafe { ... }` is required for:
  - Dereferencing or offsetting `ptr<T>`.
  - Calling functions imported via `import c "..."`.
  - Casting between raw pointers and integers.
- Safe code invariants (bounds, overflow, `T?` unwrapping, ownership) still apply outside `unsafe`.

## 7. Formal EBNF grammar (v1)
```ebnf
program        = { import_decl } { top_decl } ;
import_decl    = "import" [ "c" string_lit | mod_path ] [ "as" ident ] ";" ;
mod_path       = ident { "." ident } ;

top_decl       = { attribute } [ "pub" ] ( const_decl | struct_decl | enum_decl | iface_decl | impl_decl | fn_decl | test_decl ) ;
attribute      = "@" ident [ "(" attr_args ")" ] ;
test_decl      = "test" string_lit block ;
const_decl     = "const" type ident "=" expr ";" ;

struct_decl    = [ "copy" ] "struct" ident [ generic_params ] "{" { field_decl } "}" ;
field_decl     = type ident ";" ;

enum_decl      = [ "copy" ] "enum" ident [ generic_params ] "{" { enum_variant } "}" ;
enum_variant   = ident [ "(" type_list ")" ] [ "," ] ;

iface_decl     = "interface" ident "{" { ( fn_sig | access_sig ) ";" } "}" ;
impl_decl      = "impl" [ ident "for" ] type "{" { fn_decl | access_decl } "}" ;
access_decl    = access_sig block ;
access_sig     = "access" type ident "(" [ param_list ] ")" ;

fn_decl        = fn_sig block ;
fn_sig         = return_type ident [ generic_params ] "(" [ param_list ] ")" ;
return_type    = type [ "!" type ] ;
param_list     = param { "," param } ;
param          = [ "mut" | "take" ] ( type ident | "self" ) ;

generic_params = "<" generic_param { "," generic_param } ">" ;
generic_param  = ident [ ":" ident ] ;

type           = base_type { "[" const_expr "]" | "?" } ;
base_type      = ident [ "<" type_list ">" ] ;
type_list      = type { "," type } ;

block          = "{" { stmt } "}" ;
stmt           = var_decl
               | assign_stmt
               | if_stmt
               | for_stmt
               | while_stmt
               | match_stmt
               | unsafe_stmt
               | return_stmt
               | fail_stmt
               | "break" ";"
               | "continue" ";"
               | expr ";" ;

var_decl       = [ "const" ] type ident [ "=" expr ] ";" ;
assign_stmt    = lvalue assign_op expr ";" ;
assign_op      = "=" | "+=" | "-=" | "*=" | "/=" ;

if_stmt        = "if" expr [ "|" [ "mut" ] ident "|" ] block [ "else" [ "|" ident "|" ] ( if_stmt | block ) ] ;
for_stmt       = "for" [ "mut" ] ident "in" expr block ;
while_stmt     = "while" expr block ;
match_stmt     = "match" expr "{" { match_arm } "}" ;
match_arm      = pattern "=>" ( block | stmt ) ;
pattern        = pattern_atom { "|" pattern_atom } [ "if" expr ] ;
pattern_atom   = "_" | literal | ident [ "(" pattern { "," pattern } ")" ] ;
unsafe_stmt    = "unsafe" block ;
return_stmt    = "return" [ expr ] ";" ;
fail_stmt      = "fail" expr ";" ;
```
