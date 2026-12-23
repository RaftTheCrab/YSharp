#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Trap helper shared by bounds checks and checked arithmetic.
static inline void ys_panic(const char* msg, const char* file, int32_t line) {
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
