#pragma once

#define YS_TEST_BASE 20
#define YS_TEST_SCALE 2.5

typedef int ys_test_int;

static inline ys_test_int ys_test_c_add(ys_test_int a, ys_test_int b) {
    return a + b;
}

static inline int ys_test_c_mul(int a, int b) {
    return a * b;
}
