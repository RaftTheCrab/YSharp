#pragma once

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Trap helper shared by bounds checks and checked arithmetic.
static inline _Noreturn void ys_panic(const char* msg, const char* file, int32_t line) {
    fprintf(stderr, "panic at %s:%d: %s\n", file, line, msg);
    exit(1);
}

static inline size_t ys_bounds_check(size_t idx, size_t len, const char* file, int32_t line) {
    if (idx >= len) {
        ys_panic("index out of bounds", file, line);
    }
    return idx;
}

static inline int32_t ys_add_i32(int32_t a, int32_t b, const char* file, int32_t line) {
    int64_t r = (int64_t)a + (int64_t)b;
    if (r < INT32_MIN || r > INT32_MAX) ys_panic("integer overflow in '+'", file, line);
    return (int32_t)r;
}

static inline int32_t ys_sub_i32(int32_t a, int32_t b, const char* file, int32_t line) {
    int64_t r = (int64_t)a - (int64_t)b;
    if (r < INT32_MIN || r > INT32_MAX) ys_panic("integer overflow in '-'", file, line);
    return (int32_t)r;
}

static inline int32_t ys_mul_i32(int32_t a, int32_t b, const char* file, int32_t line) {
    int64_t r = (int64_t)a * (int64_t)b;
    if (r < INT32_MIN || r > INT32_MAX) ys_panic("integer overflow in '*'", file, line);
    return (int32_t)r;
}

static inline int32_t ys_div_i32(int32_t a, int32_t b, const char* file, int32_t line) {
    if (b == 0) ys_panic("division by zero", file, line);
    if (a == INT32_MIN && b == -1) ys_panic("integer overflow in '/'", file, line);
    return a / b;
}

static inline int32_t ys_mod_i32(int32_t a, int32_t b, const char* file, int32_t line) {
    if (b == 0) ys_panic("modulo by zero", file, line);
    if (a == INT32_MIN && b == -1) ys_panic("integer overflow in '%'", file, line);
    return a % b;
}

static inline int64_t ys_add_i64(int64_t a, int64_t b, const char* file, int32_t line) {
    if ((b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b)) {
        ys_panic("integer overflow in '+'", file, line);
    }
    return a + b;
}

static inline int64_t ys_sub_i64(int64_t a, int64_t b, const char* file, int32_t line) {
    if ((b < 0 && a > INT64_MAX + b) || (b > 0 && a < INT64_MIN + b)) {
        ys_panic("integer overflow in '-'", file, line);
    }
    return a - b;
}

static inline int64_t ys_mul_i64(int64_t a, int64_t b, const char* file, int32_t line) {
    if (a > 0) {
        if (b > 0 && a > INT64_MAX / b) ys_panic("integer overflow in '*'", file, line);
        if (b < 0 && b < INT64_MIN / a) ys_panic("integer overflow in '*'", file, line);
    } else if (a < 0) {
        if (b > 0 && a < INT64_MIN / b) ys_panic("integer overflow in '*'", file, line);
        if (b < 0 && a < INT64_MAX / b) ys_panic("integer overflow in '*'", file, line);
    }
    return a * b;
}

static inline int64_t ys_div_i64(int64_t a, int64_t b, const char* file, int32_t line) {
    if (b == 0) ys_panic("division by zero", file, line);
    if (a == INT64_MIN && b == -1) ys_panic("integer overflow in '/'", file, line);
    return a / b;
}

static inline int64_t ys_mod_i64(int64_t a, int64_t b, const char* file, int32_t line) {
    if (b == 0) ys_panic("modulo by zero", file, line);
    if (a == INT64_MIN && b == -1) ys_panic("integer overflow in '%'", file, line);
    return a % b;
}

typedef struct ys_string {
    const char* data;
    size_t len;
    size_t cap; // 0 for static literals (non-owning)
} ys_string;

static inline ys_string ys_str_lit(const char* s, size_t len) {
    return (ys_string){ .data = s, .len = len, .cap = 0 };
}

static inline bool ys_str_eq(ys_string a, ys_string b) {
    if (a.len != b.len) return false;
    return a.len == 0 || memcmp(a.data, b.data, a.len) == 0;
}

static inline size_t ys_string_len(ys_string s) { return s.len; }
static inline bool ys_string_is_empty(ys_string s) { return s.len == 0; }
static inline bool ys_string_equals(ys_string a, ys_string b) { return ys_str_eq(a, b); }

static inline bool ys_string_starts_with(ys_string s, ys_string prefix) {
    if (prefix.len > s.len) return false;
    return prefix.len == 0 || memcmp(s.data, prefix.data, prefix.len) == 0;
}

static inline bool ys_string_contains(ys_string s, ys_string needle) {
    if (needle.len == 0) return true;
    if (needle.len > s.len) return false;
    for (size_t i = 0; i <= s.len - needle.len; ++i) {
        if (memcmp(s.data + i, needle.data, needle.len) == 0) return true;
    }
    return false;
}

static inline ys_string ys_string_clone(ys_string s) {
    size_t cap = s.len ? s.len : 1;
    char* buf = (char*)malloc(cap);
    if (!buf) ys_panic("out of memory", NULL, 0);
    if (s.len > 0) memcpy(buf, s.data, s.len);
    ys_string out = { .data = buf, .len = s.len, .cap = cap };
    return out;
}

static inline ys_string ys_string_concat(ys_string a, ys_string b) {
    size_t total = a.len + b.len;
    size_t cap = total ? total : 1;
    char* buf = (char*)malloc(cap);
    if (!buf) ys_panic("out of memory", NULL, 0);
    if (a.len > 0) memcpy(buf, a.data, a.len);
    if (b.len > 0) memcpy(buf + a.len, b.data, b.len);
    ys_string out = { .data = buf, .len = total, .cap = cap };
    return out;
}

static inline void ys_string_free(ys_string* s) {
    if (s->cap > 0 && s->data) free((void*)s->data);
    s->data = NULL;
    s->len = 0;
    s->cap = 0;
}

static inline void ys_print_str(ys_string s) {
    if (s.len > 0) fwrite(s.data, 1, s.len, stdout);
}

static inline void ys_println_str(ys_string s) {
    ys_print_str(s);
    fputc('\n', stdout);
}

static inline void ys_eprint_str(ys_string s) {
    if (s.len > 0) fwrite(s.data, 1, s.len, stderr);
}

static inline void ys_print_i64(int64_t v) { printf("%lld", (long long)v); }
static inline void ys_println_i64(int64_t v) { printf("%lld\n", (long long)v); }
static inline void ys_print_u64(uint64_t v) { printf("%llu", (unsigned long long)v); }
static inline void ys_println_u64(uint64_t v) { printf("%llu\n", (unsigned long long)v); }
static inline void ys_print_f64(double v) { printf("%g", v); }
static inline void ys_println_f64(double v) { printf("%g\n", v); }
static inline void ys_print_bool(bool v) { fputs(v ? "true" : "false", stdout); }
static inline void ys_println_bool(bool v) { fputs(v ? "true\n" : "false\n", stdout); }

// Allocation helpers: trap on failure instead of returning NULL.
static inline void* ys_alloc(size_t size) {
    void* p = malloc(size ? size : 1);
    if (!p) ys_panic("out of memory", NULL, 0);
    return p;
}

// Arena: bump allocator. Everything allocated from it is released by reset() or free().
typedef struct ys_arena {
    uint8_t* data;
    size_t cap;
    size_t used;
} ys_arena_t;

static inline ys_arena_t ys_arena_new(size_t cap) {
    if (cap == 0) cap = 1;
    ys_arena_t a;
    a.data = (uint8_t*)ys_alloc(cap);
    a.cap = cap;
    a.used = 0;
    return a;
}

static inline void* ys_arena_alloc(ys_arena_t* a, size_t size, size_t align) {
    if (align == 0) align = 1;
    size_t off = (a->used + (align - 1)) & ~(align - 1);
    if (off > a->cap || size > a->cap - off) ys_panic("arena out of memory", NULL, 0);
    a->used = off + size;
    return a->data + off;
}

static inline void ys_arena_reset(ys_arena_t* a) { a->used = 0; }

static inline void ys_arena_free(ys_arena_t* a) {
    free(a->data);
    a->data = NULL;
    a->cap = 0;
    a->used = 0;
}

static inline ys_arena_t ys_Arena_new(size_t cap) { return ys_arena_new(cap); }
static inline void ys_Arena_reset(ys_arena_t* a) { ys_arena_reset(a); }
static inline void ys_Arena_free(ys_arena_t* a) { ys_arena_free(a); }

// List<T>: contiguous growable array. Backed either by an Arena (arena != NULL)
// or by the heap (arena == NULL, released by ys_list_free).
typedef struct ys_list {
    uint8_t* data;
    size_t len;
    size_t cap;
    size_t elem_size;
    ys_arena_t* arena;
} ys_list_t;

static inline ys_list_t ys_list_new(size_t elem_size) {
    ys_list_t l = { NULL, 0, 0, elem_size, NULL };
    return l;
}

static inline ys_list_t ys_list_in(ys_arena_t* arena, size_t elem_size) {
    ys_list_t l = { NULL, 0, 0, elem_size, arena };
    return l;
}

static inline void ys_list_reserve(ys_list_t* l, size_t min_cap) {
    if (min_cap <= l->cap) return;
    size_t new_cap = l->cap == 0 ? 8 : l->cap * 2;
    while (new_cap < min_cap) new_cap *= 2;
    size_t bytes = new_cap * l->elem_size;
    uint8_t* nd;
    if (l->arena) {
        nd = (uint8_t*)ys_arena_alloc(l->arena, bytes, 8);
        if (l->len > 0) memcpy(nd, l->data, l->len * l->elem_size);
    } else {
        nd = (uint8_t*)realloc(l->data, bytes);
        if (!nd) ys_panic("out of memory", NULL, 0);
    }
    l->data = nd;
    l->cap = new_cap;
}

static inline void ys_list_push(ys_list_t* l, const void* item) {
    ys_list_reserve(l, l->len + 1);
    memcpy(l->data + l->len * l->elem_size, item, l->elem_size);
    l->len++;
}

static inline bool ys_list_pop(ys_list_t* l, void* out) {
    if (l->len == 0) return false;
    l->len--;
    memcpy(out, l->data + l->len * l->elem_size, l->elem_size);
    return true;
}

static inline bool ys_list_get(const ys_list_t* l, size_t idx, void* out) {
    if (idx >= l->len) return false;
    memcpy(out, l->data + idx * l->elem_size, l->elem_size);
    return true;
}

static inline void ys_list_set(ys_list_t* l, size_t idx, const void* item,
                               const char* file, int32_t line) {
    if (idx >= l->len) ys_panic("index out of bounds", file, line);
    memcpy(l->data + idx * l->elem_size, item, l->elem_size);
}

static inline size_t ys_list_len(const ys_list_t* l) { return l->len; }

static inline void ys_list_clear(ys_list_t* l) { l->len = 0; }

static inline void ys_list_free(ys_list_t* l) {
    if (!l->arena) free(l->data);
    l->data = NULL;
    l->len = 0;
    l->cap = 0;
}

// Task<T> thread helper (Win32 on Windows, pthread on POSIX).
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif
typedef struct ys_task {
    HANDLE handle;
    void* state;
} ys_task_t;
typedef struct ys_win32_pair {
    void (*fn)(void*);
    void* ctx;
} ys_win32_pair_t;
static inline DWORD WINAPI ys_win32_trampoline(LPVOID arg) {
    ys_win32_pair_t* p = (ys_win32_pair_t*)arg;
    void (*fn)(void*) = p->fn;
    void* ctx = p->ctx;
    free(p);
    fn(ctx);
    return 0;
}
static inline ys_task_t ys_task_spawn(void (*fn)(void*), void* ctx) {
    ys_win32_pair_t* p = (ys_win32_pair_t*)ys_alloc(sizeof(ys_win32_pair_t));
    p->fn = fn;
    p->ctx = ctx;
    HANDLE h = CreateThread(NULL, 0, ys_win32_trampoline, p, 0, NULL);
    if (!h) ys_panic("failed to spawn thread", NULL, 0);
    ys_task_t t = { h, ctx };
    return t;
}
static inline void* ys_task_join(ys_task_t* t) {
    if (t->handle) {
        WaitForSingleObject(t->handle, INFINITE);
        CloseHandle(t->handle);
        t->handle = NULL;
    }
    return t->state;
}
#else
#include <pthread.h>
typedef struct ys_task {
    pthread_t handle;
    bool joined;
    void* state;
} ys_task_t;
typedef struct ys_pthread_pair {
    void (*fn)(void*);
    void* ctx;
} ys_pthread_pair_t;
static inline void* ys_pthread_trampoline(void* arg) {
    ys_pthread_pair_t* p = (ys_pthread_pair_t*)arg;
    void (*fn)(void*) = p->fn;
    void* ctx = p->ctx;
    free(p);
    fn(ctx);
    return NULL;
}
static inline ys_task_t ys_task_spawn(void (*fn)(void*), void* ctx) {
    ys_pthread_pair_t* p = (ys_pthread_pair_t*)ys_alloc(sizeof(ys_pthread_pair_t));
    p->fn = fn;
    p->ctx = ctx;
    pthread_t h;
    if (pthread_create(&h, NULL, ys_pthread_trampoline, p) != 0) {
        ys_panic("failed to spawn thread", NULL, 0);
    }
    ys_task_t t = { h, false, ctx };
    return t;
}
static inline void* ys_task_join(ys_task_t* t) {
    if (!t->joined) {
        pthread_join(t->handle, NULL);
        t->joined = true;
    }
    return t->state;
}
#endif

// Channel<T>: thread-safe bounded FIFO queue (Win32 SRWLOCK/CV or pthread mutex/CV).
typedef struct ys_channel {
    uint8_t* buf;
    size_t elem_size;
    size_t cap;
    size_t head;
    size_t len;
    bool closed;
#ifdef _WIN32
    SRWLOCK lock;
    CONDITION_VARIABLE not_empty;
    CONDITION_VARIABLE not_full;
#else
    pthread_mutex_t lock;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
#endif
} ys_channel_t;

static inline ys_channel_t ys_channel_bounded(size_t elem_size, size_t cap) {
    if (cap == 0) cap = 1;
    ys_channel_t ch;
    memset(&ch, 0, sizeof(ch));
    ch.buf = (uint8_t*)ys_alloc(cap * elem_size);
    ch.elem_size = elem_size;
    ch.cap = cap;
#ifdef _WIN32
    InitializeSRWLock(&ch.lock);
    InitializeConditionVariable(&ch.not_empty);
    InitializeConditionVariable(&ch.not_full);
#else
    pthread_mutex_init(&ch.lock, NULL);
    pthread_cond_init(&ch.not_empty, NULL);
    pthread_cond_init(&ch.not_full, NULL);
#endif
    return ch;
}

static inline void ys_ch_lock(ys_channel_t* ch) {
#ifdef _WIN32
    AcquireSRWLockExclusive(&ch->lock);
#else
    pthread_mutex_lock(&ch->lock);
#endif
}

static inline void ys_ch_unlock(ys_channel_t* ch) {
#ifdef _WIN32
    ReleaseSRWLockExclusive(&ch->lock);
#else
    pthread_mutex_unlock(&ch->lock);
#endif
}

static inline void ys_ch_wait_not_empty(ys_channel_t* ch) {
#ifdef _WIN32
    SleepConditionVariableSRW(&ch->not_empty, &ch->lock, INFINITE, 0);
#else
    pthread_cond_wait(&ch->not_empty, &ch->lock);
#endif
}

static inline void ys_ch_wait_not_full(ys_channel_t* ch) {
#ifdef _WIN32
    SleepConditionVariableSRW(&ch->not_full, &ch->lock, INFINITE, 0);
#else
    pthread_cond_wait(&ch->not_full, &ch->lock);
#endif
}

static inline void ys_ch_wake_empty(ys_channel_t* ch, bool all) {
#ifdef _WIN32
    if (all) WakeAllConditionVariable(&ch->not_empty);
    else WakeConditionVariable(&ch->not_empty);
#else
    if (all) pthread_cond_broadcast(&ch->not_empty);
    else pthread_cond_signal(&ch->not_empty);
#endif
}

static inline void ys_ch_wake_full(ys_channel_t* ch, bool all) {
#ifdef _WIN32
    if (all) WakeAllConditionVariable(&ch->not_full);
    else WakeConditionVariable(&ch->not_full);
#else
    if (all) pthread_cond_broadcast(&ch->not_full);
    else pthread_cond_signal(&ch->not_full);
#endif
}

static inline bool ys_channel_send(ys_channel_t* ch, const void* item) {
    ys_ch_lock(ch);
    while (ch->len == ch->cap && !ch->closed) ys_ch_wait_not_full(ch);
    if (ch->closed) {
        ys_ch_unlock(ch);
        return false;
    }
    size_t tail = (ch->head + ch->len) % ch->cap;
    memcpy(ch->buf + tail * ch->elem_size, item, ch->elem_size);
    ch->len++;
    ys_ch_wake_empty(ch, false);
    ys_ch_unlock(ch);
    return true;
}

static inline bool ys_channel_recv(ys_channel_t* ch, void* out) {
    ys_ch_lock(ch);
    while (ch->len == 0 && !ch->closed) ys_ch_wait_not_empty(ch);
    if (ch->len == 0) {
        ys_ch_unlock(ch);
        return false;
    }
    memcpy(out, ch->buf + ch->head * ch->elem_size, ch->elem_size);
    ch->head = (ch->head + 1) % ch->cap;
    ch->len--;
    ys_ch_wake_full(ch, false);
    ys_ch_unlock(ch);
    return true;
}

static inline bool ys_channel_try_recv(ys_channel_t* ch, void* out) {
    ys_ch_lock(ch);
    if (ch->len == 0) {
        ys_ch_unlock(ch);
        return false;
    }
    memcpy(out, ch->buf + ch->head * ch->elem_size, ch->elem_size);
    ch->head = (ch->head + 1) % ch->cap;
    ch->len--;
    ys_ch_wake_full(ch, false);
    ys_ch_unlock(ch);
    return true;
}

static inline void ys_channel_close(ys_channel_t* ch) {
    ys_ch_lock(ch);
    ch->closed = true;
    ys_ch_wake_empty(ch, true);
    ys_ch_wake_full(ch, true);
    ys_ch_unlock(ch);
}

static inline void ys_channel_free(ys_channel_t* ch) {
    if (!ch->buf) return;
    free(ch->buf);
    ch->buf = NULL;
    ch->cap = 0;
    ch->head = 0;
    ch->len = 0;
    ch->closed = true;
#ifndef _WIN32
    pthread_mutex_destroy(&ch->lock);
    pthread_cond_destroy(&ch->not_empty);
    pthread_cond_destroy(&ch->not_full);
#endif
}

// Pool<T> / Handle<T>: generational slot storage preventing stale-handle aliasing.
typedef struct ys_handle {
    uint32_t index;
    uint32_t gen;
} ys_handle_t;

typedef struct ys_pool {
    uint8_t* data;
    uint32_t* gens;
    uint8_t* alive;
    uint32_t* free_list;
    size_t len;
    size_t live;
    size_t cap;
    size_t free_len;
    size_t free_cap;
    size_t elem_size;
} ys_pool_t;

static inline ys_pool_t ys_pool_new(size_t elem_size) {
    ys_pool_t p;
    memset(&p, 0, sizeof(p));
    p.elem_size = elem_size;
    return p;
}

static inline ys_handle_t ys_pool_insert(ys_pool_t* p, const void* item) {
    uint32_t idx;
    if (p->free_len > 0) {
        idx = p->free_list[--p->free_len];
    } else {
        if (p->len == p->cap) {
            size_t new_cap = p->cap == 0 ? 8 : p->cap * 2;
            uint8_t* nd = (uint8_t*)realloc(p->data, new_cap * p->elem_size);
            uint32_t* ng = (uint32_t*)realloc(p->gens, new_cap * sizeof(uint32_t));
            uint8_t* na = (uint8_t*)realloc(p->alive, new_cap * sizeof(uint8_t));
            if (!nd || !ng || !na) ys_panic("out of memory", NULL, 0);
            p->data = nd;
            p->gens = ng;
            p->alive = na;
            p->cap = new_cap;
        }
        idx = (uint32_t)p->len++;
        p->gens[idx] = 1;
    }
    memcpy(p->data + (size_t)idx * p->elem_size, item, p->elem_size);
    p->alive[idx] = 1;
    p->live++;
    ys_handle_t h = { idx, p->gens[idx] };
    return h;
}

static inline bool ys_pool_get(const ys_pool_t* p, ys_handle_t h, void* out) {
    if (h.index >= p->len || !p->alive[h.index] || p->gens[h.index] != h.gen) {
        return false;
    }
    memcpy(out, p->data + (size_t)h.index * p->elem_size, p->elem_size);
    return true;
}

static inline bool ys_pool_remove(ys_pool_t* p, ys_handle_t h) {
    if (h.index >= p->len || !p->alive[h.index] || p->gens[h.index] != h.gen) {
        return false;
    }
    p->alive[h.index] = 0;
    p->gens[h.index]++;
    p->live--;
    if (p->free_len == p->free_cap) {
        size_t new_cap = p->free_cap == 0 ? 8 : p->free_cap * 2;
        uint32_t* nf = (uint32_t*)realloc(p->free_list, new_cap * sizeof(uint32_t));
        if (!nf) ys_panic("out of memory", NULL, 0);
        p->free_list = nf;
        p->free_cap = new_cap;
    }
    p->free_list[p->free_len++] = h.index;
    return true;
}

static inline size_t ys_pool_len(const ys_pool_t* p) {
    return p->live;
}

static inline void ys_pool_free(ys_pool_t* p) {
    free(p->data);
    free(p->gens);
    free(p->alive);
    free(p->free_list);
    memset(p, 0, sizeof(*p));
}

// Map<K, V>: open-addressing linear-probing hash table (0=empty, 1=live, 2=tombstone).
typedef uint64_t (*ys_hash_fn)(const void* key);
typedef bool (*ys_eq_fn)(const void* a, const void* b);

typedef struct ys_map {
    uint8_t* keys;
    uint8_t* vals;
    uint8_t* states;
    size_t key_size;
    size_t val_size;
    size_t len;
    size_t used;
    size_t cap;
    ys_hash_fn hash;
    ys_eq_fn eq;
} ys_map_t;

static inline uint64_t ys_hash_u64_mix(uint64_t x) {
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

static inline uint64_t ys_hash_i32(const void* k) { return ys_hash_u64_mix((uint64_t)(uint32_t)(*(const int32_t*)k)); }
static inline bool ys_eq_i32(const void* a, const void* b) { return *(const int32_t*)a == *(const int32_t*)b; }
static inline uint64_t ys_hash_i64(const void* k) { return ys_hash_u64_mix((uint64_t)(*(const int64_t*)k)); }
static inline bool ys_eq_i64(const void* a, const void* b) { return *(const int64_t*)a == *(const int64_t*)b; }
static inline uint64_t ys_hash_str(const void* k) {
    const ys_string* s = (const ys_string*)k;
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < s->len; ++i) {
        h ^= (uint8_t)s->data[i];
        h *= 1099511628211ULL;
    }
    return h;
}
static inline bool ys_eq_str(const void* a, const void* b) {
    return ys_str_eq(*(const ys_string*)a, *(const ys_string*)b);
}

static inline ys_map_t ys_map_new(size_t key_size, size_t val_size, ys_hash_fn hash, ys_eq_fn eq) {
    ys_map_t m;
    memset(&m, 0, sizeof(m));
    m.key_size = key_size;
    m.val_size = val_size;
    m.hash = hash;
    m.eq = eq;
    return m;
}

static inline void ys_map_grow(ys_map_t* m, size_t new_cap) {
    uint8_t* ok = m->keys;
    uint8_t* ov = m->vals;
    uint8_t* os = m->states;
    size_t ocap = m->cap;
    m->keys = (uint8_t*)ys_alloc(new_cap * m->key_size);
    m->vals = (uint8_t*)ys_alloc(new_cap * m->val_size);
    m->states = (uint8_t*)calloc(new_cap, 1);
    if (!m->states) ys_panic("out of memory", NULL, 0);
    m->cap = new_cap;
    m->len = 0;
    m->used = 0;
    for (size_t i = 0; i < ocap; ++i) {
        if (os[i] != 1) continue;
        size_t idx = (size_t)(m->hash(ok + i * m->key_size) % new_cap);
        while (m->states[idx] == 1) idx = (idx + 1) % new_cap;
        m->states[idx] = 1;
        memcpy(m->keys + idx * m->key_size, ok + i * m->key_size, m->key_size);
        memcpy(m->vals + idx * m->val_size, ov + i * m->val_size, m->val_size);
        m->len++;
        m->used++;
    }
    free(ok);
    free(ov);
    free(os);
}

static inline void ys_map_insert(ys_map_t* m, const void* key, const void* val) {
    if (m->cap == 0 || (m->used + 1) * 10 >= m->cap * 7) {
        ys_map_grow(m, m->cap == 0 ? 16 : m->cap * 2);
    }
    size_t idx = (size_t)(m->hash(key) % m->cap);
    size_t first_tomb = m->cap;
    while (m->states[idx] != 0) {
        if (m->states[idx] == 1 && m->eq(m->keys + idx * m->key_size, key)) {
            memcpy(m->vals + idx * m->val_size, val, m->val_size);
            return;
        }
        if (m->states[idx] == 2 && first_tomb == m->cap) first_tomb = idx;
        idx = (idx + 1) % m->cap;
    }
    size_t dst = (first_tomb != m->cap) ? first_tomb : idx;
    if (m->states[dst] == 0) m->used++;
    m->states[dst] = 1;
    memcpy(m->keys + dst * m->key_size, key, m->key_size);
    memcpy(m->vals + dst * m->val_size, val, m->val_size);
    m->len++;
}

static inline bool ys_map_get(const ys_map_t* m, const void* key, void* out) {
    if (m->cap == 0) return false;
    size_t idx = (size_t)(m->hash(key) % m->cap);
    while (m->states[idx] != 0) {
        if (m->states[idx] == 1 && m->eq(m->keys + idx * m->key_size, key)) {
            if (out) memcpy(out, m->vals + idx * m->val_size, m->val_size);
            return true;
        }
        idx = (idx + 1) % m->cap;
    }
    return false;
}

static inline bool ys_map_remove(ys_map_t* m, const void* key) {
    if (m->cap == 0) return false;
    size_t idx = (size_t)(m->hash(key) % m->cap);
    while (m->states[idx] != 0) {
        if (m->states[idx] == 1 && m->eq(m->keys + idx * m->key_size, key)) {
            m->states[idx] = 2;
            m->len--;
            return true;
        }
        idx = (idx + 1) % m->cap;
    }
    return false;
}

static inline size_t ys_map_len(const ys_map_t* m) { return m->len; }

static inline void ys_map_clear(ys_map_t* m) {
    if (m->states && m->cap > 0) memset(m->states, 0, m->cap);
    m->len = 0;
    m->used = 0;
}

static inline void ys_map_free(ys_map_t* m) {
    free(m->keys);
    free(m->vals);
    free(m->states);
    m->keys = NULL;
    m->vals = NULL;
    m->states = NULL;
    m->len = 0;
    m->used = 0;
    m->cap = 0;
}
