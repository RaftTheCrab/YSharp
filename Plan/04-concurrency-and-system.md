# Doing several things at once
```
Task<Image> job = spawn load_image("map.png");
show_loading_screen();
Image map = job.wait();
```
- `spawn` starts a task; `wait` collects its result.
- Tasks send values through channels and share no changeable data, which prevents data races.
- Locks, shared memory and async/await can be considered later.

# System programming
| Feature | Purpose | When |
| --- | --- | --- |
| `unsafe` raw pointers | Direct memory access | v1 |
| Custom allocators and arenas | Memory control | v1 |
| Exact data layout | Hardware and file formats | v1 |
| Building without the standard library | Embedded and operating systems | v2 |
| Inline assembly | Special processor instructions | v2 |
