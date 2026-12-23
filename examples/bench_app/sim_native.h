#pragma once

#define YS_SIM_SCALE 2

static inline int ys_sim_clamp(int value, int min_v, int max_v) {
    if (value < min_v) {
        return min_v;
    }
    if (value > max_v) {
        return max_v;
    }
    return value;
}
