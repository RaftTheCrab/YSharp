# C interop, concurrency, and C17 ABI lowering

---

## 1. How `import c "file.h"` works
To keep `ysc` simple and dependency-free while supporting real C libraries (SDL3, Box2D, cimgui, miniaudio):

1. **Preprocessing:** `ysc` invokes the target C compiler's preprocessor (`cl /EP` on Windows, `clang -E -P` on Android/POSIX) on the imported header with the project's include paths.
2. **Subset C Declaration Parser:** `ysc` parses the preprocessed output for:
   - `typedef`, `struct`, `union`, `enum` definitions
   - Function prototypes (`ret_type fn_name(params...);`)
   - Simple `#define` integer/float constants (extracted in a pre-pass or via small probe)
   - Opaque structs (forward-declared `typedef struct SDL_Window SDL_Window;`) map to opaque Y# handles usable via `ptr<SDL_Window>`.
3. **Safety Boundary:**
   - All imported C functions and structs live under the import alias (e.g., `sdl.SDL_CreateWindow(...)`).
   - Calling any imported C function or dereferencing `ptr<T>` requires `unsafe { ... }`.
4. **Exact Data Layout (`@repr(C)`):**
   - Structs shared with C or hardware/file formats use `@repr(C)` (and optional `@packed`), telling `codegen_c` to preserve field order and C ABI alignment instead of reordering fields.

---

## 2. Concurrency (`Task<T>` and `Channel<T>`)

### API
- `Task<T> job = spawn fn_call(args...);` — spawns work onto the runtime thread pool (backed by Win32 threads / pthreads).
- `T result = job.wait();` — blocks until the task completes and moves `T` back to the caller.
- `Channel<T>` — thread-safe MPSC/MPMC queue:
  - `Channel<T>.bounded(usize capacity)` / `Channel<T>.unbounded()`
  - `void ! ChannelClosed send(mut self, take T val)`
  - `T? recv(mut self)` (blocks until value or closed)
  - `T? try_recv(mut self)` (non-blocking)
  - `void close(mut self)`

### `Send` safety rules
No mutable data is shared between tasks. Arguments moved into `spawn` or sent over `Channel<T>` must satisfy `Send`:
- **Send-safe:** Primitives (`int`, `float`, `bool`, etc.), `string`, `List<T>`, `Map<K, V>`, `Pool<T>` (where `T: Send`), `Channel<T>` (cloneable handle), and `struct`/`enum` whose fields are all `Send`.
- **Not `Send` (rejected with `E0305`):**
  - `ptr<T>` (raw pointers).
  - `Handle<T>` (a generational index is meaningless without its owning `Pool<T>`, so sending `Handle<T>` alone across threads is rejected; send the whole `Pool<T>` or send data values instead).
  - `Arena` (single-threaded bump allocator).

---

## 3. C17 lowering and ABI rules

### Tagged `enum`
```c
// enum Shape { Circle(float r), Rect(float w, float h) }
typedef enum {
    ys_Shape_Circle = 0,
    ys_Shape_Rect = 1,
} ys_Shape_Tag;

typedef struct {
    ys_Shape_Tag tag;
    union {
        struct { float _0; } Circle;
        struct { float _0; float _1; } Rect;
    } data;
} ys_Shape;
```

### Optional `T?` and Fallible `T ! E`
- `T?` lowers to `typedef struct { bool has_value; T value; } ys_opt_T;`.
- `T ! E` lowers to `typedef struct { bool is_ok; union { T ok; E err; } data; } ys_res_T_E;`.
- Void-return fallible `void ! E` lowers to `{ bool is_ok; E err; }`.

### Deterministic cleanup on `try` and `return`
The IR builder tracks a scope stack of live owned locals. Before emitting any `return` or `try` early-exit branch in C17, the IR inserts `drop` calls for all live, non-moved locals in reverse declaration order so no memory leaks on error paths.
