#pragma once

static inline int ys_test_c_add(int a, int b);
static inline int ys_test_c_mul(int a, int b);

static inline int ys_test_c_add(int a, int b) {
    return a + b;
}

static inline int ys_test_c_mul(int a, int b) {
    return a * b;
}
