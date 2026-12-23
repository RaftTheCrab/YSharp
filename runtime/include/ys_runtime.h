#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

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
