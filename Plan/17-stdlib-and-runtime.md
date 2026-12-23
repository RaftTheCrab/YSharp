# Standard library and C17 runtime contract (v1)

This document defines the C17 runtime header (`runtime/ys_runtime.h`) and the core `std.*` modules required for v1 tools and games.

---

## 1. C17 runtime (`runtime/ys_runtime.h`)
Every generated C17 file includes `ys_runtime.h`, which provides:
- **Trap & panic:** `ys_panic(const char* msg, const char* file, int32_t line)` prints a clean diagnostic to `stderr` and aborts with exit code `1`.
- **Bounds checking:** `ys_bounds_check(size_t idx, size_t len, const char* file, int32_t line)` traps on `idx >= len`.
- **Checked integer arithmetic:** `ys_add_i32`, `ys_sub_i32`, `ys_mul_i32`, `ys_div_i32` (and `i64`/`u32`/`u64` variants) trap on overflow or division by zero.
- **Allocator & `Arena`:**
  - Default heap allocator wraps `malloc`/`realloc`/`free` with OOM trap.
  - `ys_arena_t`: fixed-block or growable bump allocator (`ys_arena_new`, `ys_arena_alloc`, `ys_arena_reset`, `ys_arena_free`).

---

## 2. Core built-in types

### `string` / `str`
- **Representation:** Owned UTF-8 byte buffer `{ uint8_t* data; size_t len; size_t cap; }` (null-terminated internally for zero-copy C interop via `.c_str()` inside `unsafe`).
- **Methods:**
  - `usize len()` (byte length), `bool is_empty()`
  - `string clone()` (explicit heap copy)
  - `string? slice(usize start, usize end)` (validates UTF-8 boundaries; returns `none` if invalid)
  - `bool equals(string other)`, `bool contains(string sub)`
  - `List<string> split(string sep)`

### `List<T>`
- Dynamic contiguous array, move type.
- `List<T>.new()` / `List<T>.in(mut Arena a)`
- `void push(mut self, take T item)`
- `T? pop(mut self)`
- `T? get(usize idx)` / `void set(mut self, usize idx, take T item)` (or `list[idx]` with runtime bounds trap)
- `usize len()`, `void clear(mut self)`

### `Map<K, V>`
- Open-addressed hash map (`K: Eq + Hash`).
- `Map<K, V>.new()` / `Map<K, V>.in(mut Arena a)`
- `void insert(mut self, take K key, take V val)`
- `V? get(K key)` / `V? remove(mut self, K key)`
- `bool contains(K key)`, `usize len()`

### `Pool<T>` and `Handle<T>`
- Generational arena for safe linked data (entities, UI nodes, graph edges):
  - `Handle<T>` is a `copy` struct `{ uint32 index; uint32 generation; }`.
  - `Handle<T> add(mut self, take T item)`
  - `T? get(Handle<T> h)` (returns `none` if removed or generation mismatches; works with `if pool.get(h) |mut item|`)
  - `bool remove(mut self, Handle<T> h)`
  - `usize len()`

---

## 3. Standard library modules (`std.*`)

| Module | Key types & functions (v1) |
| --- | --- |
| `std.io` | `print(T)`, `eprint(T)`, `string ! IoError read_line()`, `IoError` enum |
| `std.fs` | `string ! IoError read_text(string path)`, `void ! IoError write_text(string path, string data)`, `bool exists(string path)` |
| `std.conv` | `int ! ParseError parse_int(string s)`, `float ! ParseError parse_float(string s)`, `string to_string(T)` |
| `std.math` | `abs`, `min`, `max`, `clamp`, `sqrt`, `sin`, `cos`, `atan2`, `floor`, `ceil`, `PI` |
| `std.time` | `Instant`, `Instant.now()`, `float64 elapsed_ms(Instant since)`, `void sleep_ms(uint32 ms)` |
| `std.rand` | `Rng`, `Rng.seeded(uint64 seed)`, `int range(mut self, int min, int max)`, `float next_float(mut self)` |
| `std.process` | `List<string> args()`, `int ! IoError run(string cmd, List<string> args)`, `void exit(int code)` |
